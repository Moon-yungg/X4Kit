#include "x4/map_edit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>

#include "project_text.h"
#include "sky_places.h"
#include "x4/error.h"
#include "x4/map.h"
#include "x4/message.h"
#include "x4/sky.h"

namespace x4 {

namespace {

constexpr const char* kGalaxyFile = "maps/xu_ep2_universe/galaxy.xml";
constexpr const char* kIndexFile = "index/macros.xml";
constexpr const char* kDefaultsFile = "libraries/mapdefaults.xml";
constexpr const char* kGodFile = "libraries/god.xml";
constexpr double kGateDistance = 158'000;  // the median of the game's 304 gates (docs/MAP.md)

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}
bool same(std::string_view a, std::string_view b) { return lower(a) == lower(b); }

pugi::xml_node named(const pugi::xml_node& parent, const char* tag, const char* attribute, std::string_view value) {
    for (auto n : parent.children(tag))
        if (same(n.attribute(attribute).value(), value)) return n;
    return {};
}

std::string number(double v) {
    std::string s = std::to_string(std::llround(v));
    return s;
}

struct Point {
    double x = 0, z = 0;
};
Point position_of(const pugi::xml_node& connection) {
    auto p = connection.child("offset").child("position");
    return {p.attribute("x").as_double(), p.attribute("z").as_double()};
}
void set_offset(pugi::xml_node connection, Point at) {
    auto p = connection.prepend_child("offset").append_child("position");
    p.append_attribute("x").set_value(number(at.x).c_str());
    p.append_attribute("y").set_value("0");
    p.append_attribute("z").set_value(number(at.z).c_str());
}

// "../Cluster_01_connection/Cluster_01_Sector001_connection/Zone.../gate" without the ".."
std::vector<std::string> path_names(std::string_view path) {
    std::vector<std::string> out;
    for (std::size_t p = 0; p <= path.size();) {
        auto end = std::min(path.find('/', p), path.size());
        auto part = path.substr(p, end - p);
        if (!part.empty() && part != "..") out.emplace_back(part);
        p = end + 1;
    }
    return out;
}

// where a sector hangs in the galaxy, as the paths of gates name it
struct SectorPlace {
    std::string cluster, cluster_connection, sector_connection, sector;  // names as the files write them
    Point at;                                                             // the cluster's place
};

class Editor {
public:
    explicit Editor(const EntityStore& store) : store_(store), source_([&store](const std::string& p, bool with) { return store.document(p, with); }) {
        if (store.project().empty()) throw Error("no project is open");
        for (char c : store.project_dir()) {
            const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
            mark_ += ok ? c : c >= 'A' && c <= 'Z' ? char(c + 32) : '_';
        }
    }

    EditedFiles files;
    std::set<std::string> after;  // other mods whose things were taken out: the project has to load after them
    const std::string& mark() const { return mark_; }

    pugi::xml_node root(const std::string& path) { return editable_document(files, source_, path).document_element(); }
    pugi::xml_node galaxy() {
        auto g = root(kGalaxyFile).find_child_by_attribute("macro", "class", "galaxy").child("connections");
        if (!g) throw Error(std::string(kGalaxyFile) + " holds no galaxy");
        return g;
    }

    // the project's own file for one class of macros, made when missing: "extensions/<id>/maps/xu_ep2_universe/<id>_zones.xml"
    std::string own_path(const char* what) const {
        const auto id = normalize_path(store_.project_dir());
        return "extensions/" + id + "/maps/xu_ep2_universe/" + mark_ + "_" + what + ".xml";
    }
    pugi::xml_node own_root(const char* what) {
        const auto path = own_path(what);
        auto& doc = files[path];
        if (!doc) {
            doc = std::make_unique<pugi::xml_document>();
            if (store_.exists(path)) doc->reset(*store_.document(path));
            else doc->append_child("macros");
        }
        return doc->document_element();
    }
    // a macro of the project's own with its index entry
    pugi::xml_node own_macro(const char* what, const std::string& name, const char* cls, const char* component) {
        auto m = own_root(what).append_child("macro");
        m.append_attribute("name").set_value(name.c_str());
        m.append_attribute("class").set_value(cls);
        m.append_child("component").append_attribute("ref").set_value(component);
        m.append_child("connections");
        auto entry = root(kIndexFile).append_child("entry");
        entry.append_attribute("name").set_value(name.c_str());
        auto value = own_path(what);
        value.resize(value.size() - 4);
        std::replace(value.begin(), value.end(), '/', '\\');
        entry.append_attribute("value").set_value(value.c_str());
        return m;
    }
    void drop_own_macro(const char* what, std::string_view name) {
        auto r = own_root(what);
        if (auto m = named(r, "macro", "name", name)) r.remove_child(m);
        if (!r.first_child()) files[own_path(what)] = nullptr;
        auto index = root(kIndexFile);
        if (auto e = named(index, "entry", "name", name)) index.remove_child(e);
    }

    // The file a macro is in, empty: none. The index sends some to a file without them (a "zone*" of a DLC over the game's); the
    // game still has them, as it keeps every macro of a file it loads (index.cpp, find_macro)
    std::string file_of(std::string_view name) {
        const auto key = lower(name);
        if (key.empty()) return {};
        auto holds = [&](const std::string& path) {
            auto [it, fresh] = holds_.try_emplace(path);
            if (fresh)
                for (auto m : store_.document(path)->document_element().children("macro")) it->second.insert(lower(m.attribute("name").value()));
            return it->second.contains(key);
        };
        if (auto m = store_.index().macros.resolve(key); m && m->exists && holds(m->path)) return m->path;
        for (auto& e : store_.index().macros.entries())
            if (e.exists && e.path.find("maps/xu_ep2_universe/") != std::string::npos && holds(e.path)) return e.path;
        return {};
    }

    // a macro in whatever file holds it, to edit
    pugi::xml_node macro(std::string_view name) {
        const auto path = file_of(name);
        // (made in this very edit: not in the index yet)
        for (auto what : {"clusters", "sectors", "zones"})
            if (auto it = files.find(own_path(what)); it != files.end() && it->second)
                if (auto n = named(it->second->document_element(), "macro", "name", name)) return n;
        if (path.empty()) throw Error("the macro " + std::string(name) + " is not in the game");
        auto n = named(root(path), "macro", "name", name);
        if (!n) throw Error("the macro " + std::string(name) + " is not in " + path);
        return n;
    }
    // the same to read, without a copy of its file
    pugi::xml_node look(std::string_view name) {
        for (auto what : {"clusters", "sectors", "zones"})
            if (auto it = files.find(own_path(what)); it != files.end() && it->second)
                if (auto n = named(it->second->document_element(), "macro", "name", name)) return n;
        const auto path = file_of(name);
        if (path.empty()) return {};
        if (auto it = files.find(path); it != files.end() && it->second) return named(it->second->document_element(), "macro", "name", name);
        held_.push_back(store_.document(path));
        return named(held_.back()->document_element(), "macro", "name", name);
    }
    bool own_place(std::string_view name) {
        auto m = store_.index().macros.resolve(std::string(name));
        return m && store_.own_file(m->path);
    }

    SectorPlace find_sector(std::string_view sector) {
        for (auto c : galaxy().children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "clusters") continue;
            const std::string cluster = c.child("macro").attribute("ref").value();
            for (auto s : look(cluster).child("connections").children("connection"))
                if (std::string_view(s.attribute("ref").value()) == "sectors" && same(s.child("macro").attribute("ref").value(), sector))
                    return {cluster, c.attribute("name").value(), s.attribute("name").value(), s.child("macro").attribute("ref").value(), position_of(c)};
        }
        throw Error("the sector " + std::string(sector) + " is not in the galaxy");
    }

    std::string text(const std::string& name, int lang) {
        return write_project_text(files, source_, store_.project(), "", escape_text(name), lang);
    }

    // a number no cluster of the galaxy has: the game's go to 4 digits, the project's start at one derived from its id
    int free_cluster_number() {
        std::uint32_t h = 2166136261u;
        for (unsigned char c : store_.project()) h = (h ^ c) * 16777619u;
        auto g = galaxy();
        for (int n = 10000 + static_cast<int>(h % 80000);; ++n)
            if (!named(g, "connection", "name", "Cluster_" + std::to_string(n) + "_connection")) return n;
    }

    pugi::xml_node dataset(const std::string& macro) {
        auto d = root(kDefaultsFile).append_child("dataset");
        d.append_attribute("macro").set_value(macro.c_str());
        return d.append_child("properties");
    }

    std::string sector(const std::string& cluster_macro, const std::string& base, int number, const std::string& name_ref, Point at,
                       double sunlight, double economy, double security) {
        std::array<char, 16> digits{};
        std::snprintf(digits.data(), digits.size(), "%03d", number);
        const std::string place = base + "_Sector" + digits.data(), macro_name = place + "_macro";
        auto c = macro(cluster_macro).child("connections").append_child("connection");
        c.append_attribute("name").set_value((place + "_connection").c_str());
        c.append_attribute("ref").set_value("sectors");
        if (at.x != 0 || at.z != 0) set_offset(c, at);
        auto m = c.append_child("macro");
        m.append_attribute("ref").set_value(macro_name.c_str());
        m.append_attribute("connection").set_value("cluster");
        auto s = own_macro("sectors", macro_name, "sector", "standardsector");
        // every sector of the game has a zone, and most have empty ones to place things in
        zone(s, "Zone001_" + place, {});
        auto p = dataset(macro_name);
        p.append_child("identification").append_attribute("name").set_value(name_ref.c_str());
        auto area = p.append_child("area");
        auto set = [&](const char* key, double v) { area.append_attribute(key).set_value(v); };
        set("sunlight", sunlight), set("economy", economy), set("security", security);
        return macro_name;
    }

    pugi::xml_node zone(pugi::xml_node sector, const std::string& name, Point at) {
        auto c = sector.child("connections").append_child("connection");
        c.append_attribute("name").set_value((name + "_connection").c_str());
        c.append_attribute("ref").set_value("zones");
        if (at.x != 0 || at.z != 0) set_offset(c, at);
        auto m = c.append_child("macro");
        m.append_attribute("ref").set_value((name + "_macro").c_str());
        m.append_attribute("connection").set_value("sector");
        return own_macro("zones", name + "_macro", "zone", "standardzone");
    }

    // one end of a gate: a zone towards the other cluster with the gate in it, facing the sector's middle
    std::string gate(const SectorPlace& here, const SectorPlace& there, const std::string& gate_name, const std::string& end) {
        auto s = macro(here.sector);
        std::vector<Point> taken;
        for (auto z : s.child("connections").children("connection"))
            if (std::string_view(z.attribute("ref").value()) == "zones" && look(z.child("macro").attribute("ref").value()).child("connections").find_child_by_attribute("connection", "ref", "gates"))
                taken.push_back(position_of(z));
        const double towards = std::atan2(there.at.z - here.at.z, there.at.x - here.at.x);
        Point at;
        // beside gates that already stand there, 40 km apart at least
        for (int step = 0; step < 24; ++step) {
            const double angle = towards + (step % 2 ? 1 : -1) * ((step + 1) / 2) * std::numbers::pi / 12;
            at = {kGateDistance * std::cos(angle), kGateDistance * std::sin(angle)};
            if (std::none_of(taken.begin(), taken.end(), [&](const Point& t) { return std::hypot(t.x - at.x, t.z - at.z) < 40'000; })) break;
        }
        std::string sector_base = here.sector;
        if (lower(sector_base).ends_with("_macro")) sector_base.resize(sector_base.size() - 6);
        const std::string zone_name = "Zone_" + gate_name + end + "_" + sector_base;
        auto z = zone(s, zone_name, at);
        const std::string connection = "connection_" + gate_name + end;
        auto g = z.child("connections").append_child("connection");
        g.append_attribute("name").set_value(connection.c_str());
        g.append_attribute("ref").set_value("gates");
        set_offset(g, {});
        const double yaw = std::atan2(-at.x, -at.z);
        auto q = g.child("offset").append_child("quaternion");
        q.append_attribute("qx").set_value("0");
        q.append_attribute("qy").set_value(std::sin(yaw / 2));
        q.append_attribute("qz").set_value("0");
        q.append_attribute("qw").set_value(std::cos(yaw / 2));
        auto m = g.append_child("macro");
        m.append_attribute("ref").set_value("props_gates_anc_gate_macro");
        m.append_attribute("connection").set_value("space");
        return here.cluster_connection + "/" + here.sector_connection + "/" + zone_name + "_connection/" + connection;
    }

    // which extension's file brings the connection `name` at `path`; empty: the game, and nullopt: nobody says so
    std::optional<std::string> brought_by(const std::string& path, std::string_view name) {
        auto it = brought_.find(path);
        if (it == brought_.end()) {
            it = brought_.emplace(path, std::map<std::string, std::string>()).first;
            if (auto vf = store_.game().find(path)) {
                auto note = [&](const FileRef& file) {
                    const auto bytes = store_.game().read(file);
                    pugi::xml_document doc;
                    if (!doc.load_buffer(bytes.data(), bytes.size())) return;
                    for (auto n : doc.select_nodes("//connection[@name]")) it->second.emplace(lower(n.node().attribute("name").value()), file.owner);
                };
                if (vf->base) note(*vf->base);
                for (auto& f : vf->patches) note(f);
            }
        }
        auto found = it->second.find(lower(name));
        return found == it->second.end() ? std::nullopt : std::optional(found->second);
    }
    static bool of_a_mod(const std::optional<std::string>& owner) { return owner && !owner->empty() && !lower(*owner).starts_with("ego_dlc_"); }

    // Takes out one end of a gate that is to lead nowhere: the gate itself stands in a zone, and without its connection in the
    // galaxy the game would still show it, dead. A zone made here for it goes whole; of another mod's only the gate; the game's
    // own gate stays, unless its own cluster goes. `gone`: a cluster on its way out, whose files need no change
    void drop_gate_end(std::string_view path, std::string_view gone, const pugi::xml_node& connection) {
        auto names = path_names(path);
        if (names.size() < 3) return;
        const std::string zone_base = names[2].substr(0, names[2].rfind("_connection")), own_zone = zone_base + "_macro";
        const bool made_here = own_place(own_zone) && lower(own_zone).starts_with("zone_" + mark_ + "_gate");
        if (!made_here && (names.size() < 4 || (!gone.empty() && same(names[0], gone)))) return;
        std::string sector_macro, zone_macro;
        for (auto c : galaxy().children("connection"))
            if (std::string_view(c.attribute("ref").value()) == "clusters" && same(c.attribute("name").value(), names[0])) {
                auto s = named(look(c.child("macro").attribute("ref").value()).child("connections"), "connection", "name", names[1]);
                sector_macro = s.child("macro").attribute("ref").value();
                break;
            }
        if (!sector_macro.empty()) zone_macro = named(look(sector_macro).child("connections"), "connection", "name", names[2]).child("macro").attribute("ref").value();
        if (made_here) {
            if (!zone_macro.empty()) {
                auto list = macro(sector_macro).child("connections");
                list.remove_child(named(list, "connection", "name", names[2]));
            }
            drop_own_macro("zones", own_zone);
            return;
        }
        if (zone_macro.empty()) return;
        const auto file = file_of(zone_macro);
        if (file.empty() || !named(look(zone_macro).child("connections"), "connection", "name", names[3])) return;
        const auto owner = brought_by(file, names[3]);
        // (with a cluster of the game its own connections go: their gates, too, else each would stand there dead)
        const bool with_its_cluster = !gone.empty() && owner && !of_a_mod(brought_by(kGalaxyFile, connection.attribute("name").value()));
        if (!of_a_mod(owner) && !with_its_cluster) return;
        // another connection may use the same gate
        for (auto c : galaxy().children("connection")) {
            if (c == connection) continue;
            for (auto other : {c.attribute("path").value(), c.child("macro").attribute("path").value()}) {
                const auto o = path_names(other);
                if (o.size() >= 4 && std::equal(names.begin(), names.begin() + 4, o.begin(), [](auto& x, auto& y) { return same(x, y); })) return;
            }
        }
        auto list = macro(zone_macro).child("connections");
        list.remove_child(named(list, "connection", "name", names[3]));
        if (of_a_mod(owner)) after.insert(*owner);
    }

    void drop_gate(pugi::xml_node connection, std::string_view gone = {}) {
        const std::string a = connection.attribute("path").value(), b = connection.child("macro").attribute("path").value();
        drop_gate_end(a, gone, connection), drop_gate_end(b, gone, connection);
        if (const auto owner = brought_by(kGalaxyFile, connection.attribute("name").value()); of_a_mod(owner)) after.insert(*owner);
        galaxy().remove_child(connection);
    }

    // does a gate's path still end at a gate? Of several macros with one name any may have it
    bool leads_somewhere(std::string_view path) {
        const auto names = path_names(path);
        if (names.empty()) return true;  // (not for us to judge)
        std::vector<pugi::xml_node> at = {galaxy()};
        for (auto& name : names) {
            std::vector<pugi::xml_node> next;
            for (auto& list : at)
                for (auto c : list.children("connection")) {
                    if (!same(c.attribute("name").value(), name)) continue;
                    if (&name == &names.back()) return true;
                    const auto m = c.child("macro");
                    const std::string ref = m.attribute("ref").value();
                    if (ref.empty()) {
                        next.push_back(m.child("connections"));
                        continue;
                    }
                    const auto first = look(ref);
                    for (auto one : first.parent().children("macro"))
                        if (same(one.attribute("name").value(), ref)) next.push_back(one.child("connections"));
                }
            at = std::move(next);
        }
        return false;
    }

    // a cluster with its sectors and their zones, lower case
    std::vector<std::string> places_in(const std::string& macro) { return map_places(store_, macro); }

    void drop_sector(const std::string& sector_macro) {
        const auto place = find_sector(sector_macro);
        for (auto c = galaxy().first_child(); c;) {
            auto next = c.next_sibling();
            for (auto path : {c.attribute("path").value(), c.child("macro").attribute("path").value()}) {
                auto names = path_names(path);
                if (names.size() < 2 || !same(names[0], place.cluster_connection) || !same(names[1], place.sector_connection)) continue;
                drop_gate(c);
                break;
            }
            c = next;
        }
        std::vector<std::string> zones;
        for (auto z : look(sector_macro).child("connections").children("connection"))
            if (std::string_view(z.attribute("ref").value()) == "zones") zones.push_back(lower(z.child("macro").attribute("ref").value()));
        drop_stations(sector_macro, zones);
        for (auto& z : zones) drop_own_macro("zones", z);
        drop_own_macro("sectors", sector_macro);
        auto defaults = root(kDefaultsFile);
        if (auto d = named(defaults, "dataset", "macro", sector_macro)) defaults.remove_child(d);
    }

    void drop_stations(const std::string& sector_macro, const std::vector<std::string>& zones) {
        if (!store_.exists(kGodFile)) return;
        auto there = [&](const pugi::xml_node& s) {
            const auto at = lower(s.child("location").attribute("macro").value());
            return at == lower(sector_macro) || std::find(zones.begin(), zones.end(), at) != zones.end();
        };
        std::vector<std::string> ids;
        for (auto s : store_.document(kGodFile)->document_element().child("stations").children("station"))
            if (there(s)) ids.push_back(s.attribute("id").value());
        if (ids.empty()) return;
        auto before = store_.document(kGodFile, false)->document_element().child("stations");
        for (auto& id : ids)
            if (before.find_child_by_attribute("station", "id", id.c_str()))
                throw MessageError({L("The game's station %1 was moved there: take that back first."), {id}});
        auto list = root(kGodFile).child("stations");
        for (auto& id : ids) list.remove_child(list.find_child_by_attribute("station", "id", id.c_str()));
    }

    pugi::xml_node region_connection(std::string_view cluster, std::string_view connection) {
        auto c = named(macro(cluster).child("connections"), "connection", "name", connection);
        if (!c || std::string_view(c.attribute("ref").value()) != "regions")
            throw Error(std::string(cluster) + " has no region " + std::string(connection));
        return c;
    }

private:
    const EntityStore& store_;
    DocumentSource source_;
    std::string mark_;
    std::vector<std::shared_ptr<const pugi::xml_document>> held_;
    std::map<std::string, std::set<std::string>> holds_;  // file -> its macros, lower case
    std::map<std::string, std::map<std::string, std::string>> brought_;  // file -> connection -> extension
};

void check_name(const std::string& name) {
    if (name.find_first_not_of(" \t\r\n") == std::string::npos) throw MessageError({L("A name is missing."), {}});
}
void check_area(double sunlight, double economy, double security) {
    for (double v : {sunlight, economy, security})
        if (!std::isfinite(v) || v < 0 || v > 100) throw MessageError({L("Sunlight, economy and security: numbers from 0 to 100."), {}});
}

std::string base_of(const std::string& macro) {
    return lower(macro).ends_with("_macro") ? macro.substr(0, macro.size() - 6) : macro;
}

}  // namespace

namespace {

pugi::xml_node scenery(const pugi::xml_node& cluster) { return named(cluster.child("connections"), "connection", "ref", "content"); }

// what it shows: <macro><component ref="Cluster_14"/></macro>, or a macro by its name
std::string shows(const pugi::xml_node& cluster) {
    const auto m = scenery(cluster).child("macro");
    return m.attribute("ref") ? m.attribute("ref").value() : m.child("component").attribute("ref").value();
}

std::string as_text(const pugi::xml_node& n) {
    std::ostringstream out;
    if (n) n.print(out, "", pugi::format_raw);
    return out.str();
}

std::string as_text(const pugi::xml_attribute& a) { return a.value(); }

bool is_own_sky(std::string_view s) { return lower(std::string(s)).starts_with(kOwnSky); }

// a cluster as it is without the project; none: the project made it. `held` keeps its document
pugi::xml_node game_cluster(const EntityStore& store, std::string_view cluster, std::shared_ptr<const pugi::xml_document>& held) {
    const auto m = store.index().macros.resolve(std::string(cluster));
    if (!m || !m->exists || store.own_file(m->path)) return {};
    held = store.document(m->path, false);
    return named(held->document_element(), "macro", "name", cluster);
}

// where a cluster's sky comes from: another cluster, or a sky of the project's own, which has the planets' names and people of the
// cluster it was copied from, as far as the planets are still there
struct SkySource {
    std::string cluster;             // whose <properties> go with it; may be empty
    pugi::xml_document content;      // the connection "content"
    std::set<std::string> parts;     // of an own one, lower case
    bool own = false;
};
std::set<std::string> sky_parts(const EntityStore& store, std::string_view sky) {
    std::set<std::string> out;
    const auto at = store.index().components.resolve(std::string(sky));
    if (!at || !at->exists) return out;
    const auto doc = store.document(at->path);
    for (auto p : find_component(*doc, sky).select_nodes("connections/connection/parts/part")) out.insert(lower(p.node().attribute("name").value()));
    return out;
}
void find_source(const EntityStore& store, Editor& e, std::string_view like, SkySource& s) {
    if (is_own_sky(like)) {
        const auto at = store.index().components.resolve(std::string(like));
        if (!at || !at->exists) throw Error("no sky " + std::string(like));
        s.own = true, s.parts = sky_parts(store, like);
        for (auto& note : own_skies(store.project_folder()))
            if (same(note.id, like)) s.cluster = note.like;
        auto c = s.content.append_child("connection");
        c.append_attribute("ref").set_value("content");
        auto component = c.append_child("macro").append_child("component");
        component.append_attribute("connection").set_value("space");
        component.append_attribute("ref").set_value(std::string(like).c_str());
        return;
    }
    // (its sky in the game, whichever the project gave it since)
    std::shared_ptr<const pugi::xml_document> held;
    auto from = game_cluster(store, like, held);
    if (!from) from = e.look(like);
    if (!from || std::string_view(from.attribute("class").value()) != "cluster") throw Error("no cluster " + std::string(like) + " to take the sky from");
    s.cluster = like;
    if (auto c = scenery(from)) s.content.append_copy(c);
}
// planets and moons of a <system> that the sky does not draw; those naming no part are only told of
void drop_planets(pugi::xml_node system, const std::set<std::string>& parts) {
    auto drop = [&](pugi::xml_node list, const char* tag) {
        for (auto p = list.child(tag); p;) {
            const auto next = p.next_sibling(tag);
            if (const auto part = p.attribute("part"); part && !parts.contains(lower(part.value()))) list.remove_child(p);
            p = next;
        }
    };
    auto planets = system.child("planets");
    drop(planets, "planet");
    for (auto p : planets.children("planet")) drop(p.child("moons"), "moon");
}
// what a sector says of planets no longer there
void drop_worlds(Editor& e, std::string_view cluster, const std::set<std::string>& planets) {
    for (auto c : e.look(cluster).child("connections").children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "sectors") continue;
        const std::string sector = c.child("macro").attribute("ref").value();
        const auto have = named(e.root(kDefaultsFile), "dataset", "macro", sector).child("properties").child("worlds").children("world");
        if (std::all_of(have.begin(), have.end(), [&](auto w) { return planets.contains(lower(w.attribute("part").value())); })) continue;
        auto properties = named(e.root(kDefaultsFile), "dataset", "macro", sector).child("properties");
        auto worlds = properties.child("worlds");
        for (auto w = worlds.child("world"); w;) {
            const auto next = w.next_sibling("world");
            if (!planets.contains(lower(w.attribute("part").value()))) worlds.remove_child(w);
            w = next;
        }
        if (!worlds.first_child()) properties.remove_child(worlds);
    }
}

}  // namespace

std::string sky_component(const EntityStore& store, std::string_view cluster) {
    // (for lists: without the copies an Editor makes)
    const auto m = store.index().macros.resolve(std::string(cluster));
    if (m && m->exists) {
        const auto doc = store.document(m->path);
        if (const auto n = named(doc->document_element(), "macro", "name", cluster)) return shows(n);
    }
    if (store.project().empty()) return "";
    Editor e(store);
    return shows(e.look(cluster));
}
std::string game_sky(const EntityStore& store, std::string_view cluster) {
    std::shared_ptr<const pugi::xml_document> held;
    return shows(game_cluster(store, cluster, held));
}
std::string cluster_name(const EntityStore& store, std::string_view cluster) {
    const std::string name = named(store.document(kDefaultsFile)->document_element(), "dataset", "macro", cluster).child("properties").child("identification").attribute("name").value();
    return name.empty() ? std::string(cluster) : name;
}
EditedFiles planets_gone(const EntityStore& store, std::string_view sky, const std::set<std::string>& parts) {
    Editor e(store);
    const auto game = store.document(kDefaultsFile);
    for (auto& s : list_skies(store)) {
        if (!same(s.id, sky)) continue;
        for (auto& cluster : s.clusters) {
            if (!e.own_place(cluster)) continue;
            const auto system = named(game->document_element(), "dataset", "macro", cluster).child("properties").child("system");
            pugi::xml_document after;
            after.append_copy(system);
            drop_planets(after.first_child(), parts);
            if (system && as_text(after.first_child()) != as_text(system)) drop_planets(named(e.root(kDefaultsFile), "dataset", "macro", cluster).child("properties").child("system"), parts);
            drop_worlds(e, cluster, parts);
        }
    }
    return std::move(e.files);
}

MapEdit add_cluster(const EntityStore& store, const NewCluster& what, int lang) {
    check_name(what.name);
    check_area(what.sunlight, what.economy, what.security);
    const double column = what.x / kClusterWidth, row = what.z / kClusterHeight;
    if (std::abs(column - std::round(column)) > 1e-6 || std::abs(row - std::round(row)) > 1e-6 ||
        (std::llround(column) + std::llround(row)) % 2 != 0)
        throw MessageError({L("This is no place on the galaxy's grid."), {}});
    Editor e(store);
    for (auto c : e.galaxy().children("connection"))
        if (auto at = position_of(c); std::string_view(c.attribute("ref").value()) == "clusters" &&
                                      std::abs(at.x - what.x) < kClusterWidth / 2 && std::abs(at.z - what.z) < kClusterHeight / 2)
            throw MessageError({L("There is a cluster already."), {}});
    SkySource like;
    find_source(store, e, what.like, like);

    const std::string base = "Cluster_" + std::to_string(e.free_cluster_number()), macro_name = base + "_macro";
    auto connection = e.galaxy().append_child("connection");
    connection.append_attribute("name").set_value((base + "_connection").c_str());
    connection.append_attribute("ref").set_value("clusters");
    set_offset(connection, {what.x, what.z});
    auto ref = connection.append_child("macro");
    ref.append_attribute("ref").set_value(macro_name.c_str());
    ref.append_attribute("connection").set_value("galaxy");

    e.own_macro("clusters", macro_name, "cluster", "standardcluster");
    // the scenery: planets, suns and nebulae are one component per cluster; the game itself never shares one
    if (auto c = like.content.first_child()) e.macro(macro_name).child("connections").append_copy(c);

    const auto name = e.text(what.name, lang);
    // the defaults of the model without its names: the planets belong to the scenery
    pugi::xml_document copy;
    if (auto d = named(store.document(kDefaultsFile, game_sky(store, like.cluster).empty())->document_element(), "dataset", "macro", like.cluster)) copy.append_copy(d.child("properties"));
    auto properties = e.dataset(macro_name);
    auto id = properties.append_child("identification");
    id.append_attribute("name").set_value(name.c_str());
    if (auto image = copy.child("properties").child("identification").attribute("image")) id.append_copy(image);
    for (auto n : copy.child("properties").children())
        if (std::string_view(n.name()) == "sounds" || std::string_view(n.name()) == "system") properties.append_copy(n);
    if (like.own) drop_planets(properties.child("system"), like.parts);

    e.sector(macro_name, base, 1, name, {}, what.sunlight, what.economy, what.security);
    return {std::move(e.files), macro_name};
}


std::string sky_of(const EntityStore& store, std::string_view cluster) {
    const std::string mine = sky_component(store, cluster);
    if (mine.empty() || is_own_sky(mine)) return mine;
    if (same(game_sky(store, cluster), mine)) return std::string(cluster);
    for (auto c : store.document(kGalaxyFile, false)->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections").children("connection")) {
        const std::string other = c.child("macro").attribute("ref").value();
        if (std::string_view(c.attribute("ref").value()) != "clusters" || same(other, cluster)) continue;
        if (same(game_sky(store, other), mine)) return other;
    }
    return "";
}

bool sky_changed(const EntityStore& store, std::string_view cluster) {
    if (store.project().empty()) return false;
    std::shared_ptr<const pugi::xml_document> held;
    const auto game = game_cluster(store, cluster, held);
    return game && !same(shows(game), sky_component(store, cluster));
}

std::string sky_name(const EntityStore& store, std::string_view like, int lang) {
    if (!is_own_sky(like)) return store.readable(cluster_name(store, like), lang);
    for (auto& note : own_skies(store.project_folder()))
        if (same(note.id, like) && !note.title.empty()) return note.title;
    return std::string(like);
}

EditedFiles set_sky(const EntityStore& store, std::string_view cluster, std::string_view like, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    const bool own = e.own_place(cluster);
    if (own && same(cluster, like)) return std::move(e.files);
    SkySource from;
    find_source(store, e, like, from);
    auto before = sky_of(store, cluster);
    if (is_own_sky(before))
        for (auto& note : own_skies(store.project_folder()))
            if (same(note.id, before)) before = note.like;
    auto connections = e.macro(cluster).child("connections");
    const auto old = scenery(e.macro(cluster));
    const auto fresh = from.content.first_child();
    if (auto here = old.child("macro").child("component").attribute("ref"), there = fresh.child("macro").child("component").attribute("ref"); !own && here && there) {
        here.set_value(there.value());  // (the smallest patch, that others go along with)
    } else if (fresh) {
        if (old) connections.insert_copy_before(fresh, old);
        else if (own) connections.prepend_copy(fresh);
        else connections.append_copy(fresh);  // (where the game has it)
        if (old) connections.remove_child(old);
    } else if (old)
        connections.remove_child(old);

    const auto game = store.document(kDefaultsFile)->document_element(), base = store.document(kDefaultsFile, false)->document_element();
    auto of = [&](std::string_view macro) {
        const auto d = named(base, "dataset", "macro", macro);
        return (d ? d : named(game, "dataset", "macro", macro)).child("properties");
    };
    const auto was = of(before), now = of(from.cluster);
    auto mine = named(e.root(kDefaultsFile), "dataset", "macro", cluster).child("properties");
    if (!mine) mine = e.dataset(std::string(cluster));
    auto id = mine.child("identification");
    const auto image = now.child("identification").attribute("image");
    if (!own) {
        // what the game tells of its own planets stays, and with it terraforming, stories and the workforce: only what one sees is another
        if (id && image && as_text(id.attribute("image")) == as_text(was.child("identification").attribute("image"))) id.attribute("image").set_value(image.value());
        return std::move(e.files);
    }
    mine.remove_child("system");  // (the planets belong to the scenery)
    if (auto n = now.child("system")) mine.append_copy(n);
    if (from.own) drop_planets(mine.child("system"), from.parts);
    // what was chosen since stays
    if (as_text(mine.child("sounds")) == as_text(was.child("sounds"))) {
        mine.remove_child("sounds");
        if (auto n = now.child("sounds")) mine.append_copy(n);
    }
    if (id && as_text(id.attribute("image")) == as_text(was.child("identification").attribute("image"))) {
        id.remove_attribute("image");
        if (image) id.append_copy(image);
    }
    std::set<std::string> planets;
    for (auto p : mine.child("system").child("planets").children("planet")) planets.insert(lower(p.attribute("part").value()));
    drop_worlds(e, cluster, planets);
    return std::move(e.files);
}

MapEdit add_sector(const EntityStore& store, const NewSector& what, int lang) {
    check_name(what.name);
    check_area(what.sunlight, what.economy, what.security);
    Editor e(store);
    auto cluster = e.look(what.cluster);
    if (!cluster || std::string_view(cluster.attribute("class").value()) != "cluster") throw Error("no cluster " + what.cluster);
    std::vector<Point> others;
    int next = 1;
    const std::string base = base_of(cluster.attribute("name").value());
    for (auto c : cluster.child("connections").children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "sectors") others.push_back(position_of(c));
    if (others.size() >= 3) throw MessageError({L("A cluster holds three sectors at most."), {}});
    auto exists = [&](int n) {
        std::array<char, 16> digits{};
        std::snprintf(digits.data(), digits.size(), "%03d", n);
        return static_cast<bool>(e.look(base + "_Sector" + digits.data() + "_macro"));
    };
    while (exists(next)) ++next;
    // 60 000 km out (the game: 20 000 to 176 000), at the angle farthest from the others
    Point best;
    double distance = -1;
    for (int k = 0; k < 6 && !others.empty(); ++k) {
        const double a = (k + 0.5) * std::numbers::pi / 3;
        const Point p{60'000'000 * std::cos(a), 60'000'000 * std::sin(a)};
        double nearest = 1e300;
        for (auto& o : others) nearest = std::min(nearest, std::hypot(o.x - p.x, o.z - p.z));
        if (nearest > distance) best = p, distance = nearest;
    }
    const auto name = e.text(what.name, lang);
    auto made = e.sector(cluster.attribute("name").value(), base, next, name, best, what.sunlight, what.economy, what.security);
    return {std::move(e.files), made};
}

MapEdit add_gate(const EntityStore& store, std::string_view from, std::string_view to) {
    Editor e(store);
    const auto a = e.find_sector(from), b = e.find_sector(to);
    if (same(a.cluster_connection, b.cluster_connection)) throw MessageError({L("Sectors of one cluster are joined by superhighways, not by gates."), {}});
    auto g = e.galaxy();
    for (auto c : g.children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "destination") continue;
        auto p = path_names(c.attribute("path").value()), q = path_names(c.child("macro").attribute("path").value());
        if (p.size() < 2 || q.size() < 2) continue;
        auto is = [](const std::vector<std::string>& n, const SectorPlace& s) { return same(n[0], s.cluster_connection) && same(n[1], s.sector_connection); };
        if ((is(p, a) && is(q, b)) || (is(p, b) && is(q, a))) throw MessageError({L("A gate joins these two already."), {}});
    }
    int k = 1;
    while (named(g, "connection", "name", e.mark() + "_gate" + std::to_string(k))) ++k;
    const std::string name = e.mark() + "_gate" + std::to_string(k);
    const auto path_a = e.gate(a, b, name, "a"), path_b = e.gate(b, a, name, "b");
    auto c = e.galaxy().append_child("connection");
    c.append_attribute("name").set_value(name.c_str());
    c.append_attribute("ref").set_value("destination");
    c.append_attribute("path").set_value(("../" + path_a).c_str());
    auto m = c.append_child("macro");
    m.append_attribute("connection").set_value("destination");
    m.append_attribute("path").set_value(("../../../../../" + path_b).c_str());
    return {std::move(e.files), name};
}

MapEdit add_region(const EntityStore& store, std::string_view sector, std::string_view region) {
    Editor e(store);
    const auto at = e.find_sector(sector);
    auto kind = find_entity_kind("region");
    auto known = kind ? store.read(*kind, region, kEnglish) : std::nullopt;
    if (std::atoi(store.game().game_version().c_str()) >= 900)
        throw Error("since 9.00 a sector holds its resources itself: entity sector " + std::string(sector) + ", field resourceareas");
    if (!known) throw Error("no resource region " + std::string(region));
    auto list = e.macro(at.cluster).child("connections");
    const auto place = position_of(named(list, "connection", "name", at.sector_connection));
    int k = 1;
    while (named(list, "connection", "name", e.mark() + "_region" + std::to_string(k))) ++k;
    const std::string name = e.mark() + "_region" + std::to_string(k);
    auto c = list.append_child("connection");
    c.append_attribute("name").set_value(name.c_str());
    c.append_attribute("ref").set_value("regions");
    set_offset(c, place);
    auto m = c.append_child("macro");
    m.append_attribute("name").set_value((name + "_macro").c_str());
    auto component = m.append_child("component");
    component.append_attribute("connection").set_value("cluster");
    component.append_attribute("ref").set_value("standardregion");
    m.append_child("properties").append_child("region").append_attribute("ref").set_value(std::string(region).c_str());
    return {std::move(e.files), name};
}

MapEdit own_region(const EntityStore& store, std::string_view cluster, std::string_view connection, int lang) {
    Editor e(store);
    auto ref = e.region_connection(cluster, connection).child("macro").child("properties").child("region").attribute("ref");
    const std::string from = ref.value();
    auto kind = find_entity_kind("region");
    std::string id;
    for (int k = 1; id.empty() || store.read(*kind, id, lang); ++k) id = from + "_" + e.mark() + (k > 1 ? std::to_string(k) : "");
    auto copy = store.duplicate(*kind, from, id, "", lang);
    ref.set_value(id.c_str());
    for (auto& [path, doc] : copy) e.files[path] = std::move(doc);
    return {std::move(e.files), id};
}

EditedFiles remove_region(const EntityStore& store, std::string_view cluster, std::string_view connection) {
    Editor e(store);
    auto c = e.region_connection(cluster, connection);
    c.parent().remove_child(c);
    return std::move(e.files);
}

EditedFiles remove_gate(const EntityStore& store, std::string_view connection) {
    Editor e(store);
    auto c = named(e.galaxy(), "connection", "name", connection);
    if (!c || std::string_view(c.attribute("ref").value()) != "destination") throw Error("no gate " + std::string(connection));
    e.drop_gate(c);
    return std::move(e.files);
}

namespace {
// the clusters a connection of the galaxy joins, by their connections' names; empty: none
std::pair<std::string, std::string> joined(const pugi::xml_node& c) {
    if (std::string_view(c.attribute("ref").value()) == "clusters") return {};
    const auto from = path_names(c.attribute("path").value()), to = path_names(c.child("macro").attribute("path").value());
    return {from.empty() ? "" : from[0], to.empty() ? "" : to[0]};
}
// `old` at its old place: behind the nearest one before it that is still there
void put_in_order(pugi::xml_node parent, const pugi::xml_node& old, const char* id) {
    for (auto n = old.previous_sibling(); n; n = n.previous_sibling()) {
        if (n.type() != pugi::node_element) continue;
        // (highway entries of the game's zones have no name)
        auto here = n.attribute(id) ? named(parent, n.name(), id, n.attribute(id).value()) : parent.find_child([&](const pugi::xml_node& x) { return !x.attribute(id) && xml_equal(x, n); });
        if (here) return void(parent.insert_copy_after(old, here));
    }
    parent.prepend_copy(old);
}
}  // namespace

void put_back_gate_ends(const EntityStore& store, const pugi::xml_node& connection, EditedFiles& files) {
    Editor e(store);
    e.files = std::move(files);
    for (std::string_view path : {connection.attribute("path").value(), connection.child("macro").attribute("path").value()}) {
        const auto names = path_names(path);
        if (names.size() < 4) continue;
        std::string zone;
        for (auto c : e.galaxy().children("connection"))
            if (std::string_view(c.attribute("ref").value()) == "clusters" && same(c.attribute("name").value(), names[0])) {
                auto s = named(e.look(c.child("macro").attribute("ref").value()).child("connections"), "connection", "name", names[1]);
                auto z = named(e.look(s.child("macro").attribute("ref").value()).child("connections"), "connection", "name", names[2]);
                zone = z.child("macro").attribute("ref").value();
                break;
            }
        const auto file = e.file_of(zone);
        if (file.empty() || store.own_file(file)) continue;
        const auto before = store.document(file, false);
        const auto was = named(named(before->document_element(), "macro", "name", zone).child("connections"), "connection", "name", names[3]);
        if (!was || named(e.look(zone).child("connections"), "connection", "name", names[3])) continue;
        put_in_order(e.macro(zone).child("connections"), was, "name");
    }
    files = std::move(e.files);
}

void put_back_with_cluster(const EntityStore& store, const pugi::xml_node& connection, EditedFiles& files) {
    Editor e(store);
    e.files = std::move(files);
    const std::string name = connection.attribute("name").value();
    auto g = e.galaxy();
    auto there = [&](const std::string& cluster) {
        return std::any_of(g.begin(), g.end(), [&](const pugi::xml_node& c) { return std::string_view(c.attribute("ref").value()) == "clusters" && same(c.attribute("name").value(), cluster); });
    };
    for (auto c : connection.parent().children("connection")) {
        const auto [from, to] = joined(c);
        if ((!same(from, name) && !same(to, name)) || !there(from) || !there(to) || named(g, "connection", "name", c.attribute("name").value())) continue;
        put_in_order(g, c, "name");
        put_back_gate_ends(store, c, e.files);
        g = e.galaxy();
    }
    if (store.exists(kGodFile)) {
        const auto places = e.places_in(connection.child("macro").attribute("ref").value());
        const auto before = store.document(kGodFile, false), now = store.document(kGodFile);
        for (auto kind : before->document_element().children())
            for (auto s : kind.children()) {
                if (std::count(places.begin(), places.end(), lower(s.child("location").attribute("macro").value())) == 0) continue;
                if (named(now->document_element().child(kind.name()), s.name(), "id", s.attribute("id").value())) continue;
                if (auto list = e.root(kGodFile).child(kind.name())) put_in_order(list, s, "id");
            }
    }
    files = std::move(e.files);
}

std::vector<std::string> map_places(const EntityStore& store, std::string_view macro) {
    // (needs no open project; the index may route a sector to a file without it: file_of)
    std::shared_ptr<const pugi::xml_document> doc;
    auto look = [&](const std::string& name) {
        std::set<std::string> tried;
        if (const auto m = store.index().macros.resolve(name); m && m->exists) {
            doc = store.document(m->path);
            tried.insert(m->path);
            for (auto x : doc->document_element().children("macro"))
                if (same(x.attribute("name").value(), name)) return x;
        }
        for (auto& e : store.index().macros.entries()) {
            if (!e.exists || e.path.find("maps/xu_ep2_universe/") == std::string::npos || !tried.insert(e.path).second) continue;
            doc = store.document(e.path);
            for (auto x : doc->document_element().children("macro"))
                if (same(x.attribute("name").value(), name)) return x;
        }
        return pugi::xml_node();
    };
    std::vector<std::string> out = {lower(macro)};
    const auto place = look(std::string(macro));
    const auto place_doc = doc;  // (held while its nodes are walked)
    const bool cluster = std::string_view(place.attribute("class").value()) != "sector";
    for (auto s : place.child("connections").children("connection")) {
        if (cluster && std::string_view(s.attribute("ref").value()) != "sectors") continue;
        const std::string inner = s.child("macro").attribute("ref").value();
        out.push_back(lower(inner));
        if (cluster)
            for (auto z : look(inner).child("connections").children("connection")) out.push_back(lower(z.child("macro").attribute("ref").value()));
    }
    std::erase(out, "");
    return out;
}

ClusterUses cluster_uses(const EntityStore& store, std::string_view which, int lang) {
    Editor e(store);
    ClusterUses out;
    const auto galaxy = store.document(kGalaxyFile), before = store.document(kGalaxyFile, false);
    const auto of = [](const pugi::xml_document& d) { return named(d.document_element(), "macro", "name", kGalaxyMacro).child("connections"); };
    const auto g = of(*galaxy), g_before = of(*before);
    std::map<std::string, std::string> clusters;  // connection -> macro
    for (auto c : g.children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "clusters") continue;
        const std::string name = c.attribute("name").value(), macro = c.child("macro").attribute("ref").value();
        clusters.emplace(lower(name), macro);
        if (out.connection.empty() && (same(name, which) || same(macro, which))) out.connection = name, out.macro = macro;
    }
    if (out.connection.empty()) throw MessageError({L("This cluster is not on the map of the main game."), {}});
    auto name_of = [&](const char* kind, const std::string& id) {
        const auto d = store.read(*find_entity_kind(kind), id, lang);
        return ClusterUses::Named{id, d && !d->summary.name.empty() ? d->summary.name : id, kind};
    };
    out.name = name_of("cluster", out.macro).name;
    out.owner = e.brought_by(kGalaxyFile, out.connection).value_or("");

    std::map<std::string, int> elsewhere;  // neighbours, and how many ways else they have
    for (auto c : g.children("connection")) {
        const auto [from, to] = joined(c);
        if (same(from, out.connection) == same(to, out.connection)) continue;
        ++out.gates;
        const auto there = lower(same(from, out.connection) ? to : from);
        const auto at = clusters.find(there);
        const auto other = at == clusters.end() ? ClusterUses::Named{there, there, "cluster"} : name_of("cluster", at->second);
        if (elsewhere.emplace(there, 0).second) out.neighbours.push_back(other);
        if (!named(g_before, "connection", "name", c.attribute("name").value())) out.own.push_back(other);
    }
    for (auto c : g.children("connection")) {
        const auto [from, to] = joined(c);
        if (same(from, to) || same(from, out.connection) || same(to, out.connection)) continue;
        for (auto& end : {from, to})
            if (auto n = elsewhere.find(lower(end)); n != elsewhere.end()) ++n->second;
    }
    for (auto& [n, ways] : elsewhere)
        if (auto c = clusters.find(n); !ways && c != clusters.end()) out.cut_off.push_back(name_of("cluster", c->second));

    const auto places = e.places_in(out.macro);
    auto here = [&](std::string_view macro) { return std::count(places.begin(), places.end(), lower(macro)) > 0; };
    for (auto& p : places) {
        out.keys.push_back("macro." + p);
        if (p != places[0] && e.own_place(p) && std::string_view(e.look(p).attribute("class").value()) == "sector") out.own.push_back(name_of("sector", e.look(p).attribute("name").value()));
    }
    if (store.exists(kGodFile)) {
        const auto god = store.document(kGodFile), god_before = store.document(kGodFile, false);
        for (auto s : god->document_element().child("stations").children("station")) {
            if (!here(s.child("location").attribute("macro").value())) continue;
            const std::string id = s.attribute("id").value();
            out.stations.push_back(name_of("startstation", id));
            if (!named(god_before->document_element().child("stations"), "station", "id", id)) out.own.push_back(out.stations.back());
        }
    }
    if (store.exists("libraries/jobs.xml"))
        for (auto j : store.document("libraries/jobs.xml")->document_element().children("job"))
            for (auto l : j.select_nodes(".//location[@macro]"))
                if (here(l.node().attribute("macro").value())) {
                    out.jobs.push_back(name_of("job", j.attribute("id").value()));
                    break;
                }
    if (store.exists("libraries/gamestarts.xml"))
        for (auto s : store.document("libraries/gamestarts.xml")->document_element().children("gamestart")) {
            bool begins = false, named_there = false;
            for (auto a : s.select_nodes(".//@*")) {
                if (!here(a.attribute().value())) continue;
                named_there = true;
                begins |= std::string_view(a.parent().name()) == "location" && a.parent().parent() == s;
            }
            if (named_there) (begins ? out.begin : out.starts).push_back(name_of("gamestart", s.attribute("id").value()));
        }
    return out;
}

EditedFiles remove_place(const EntityStore& store, std::string_view macro) {
    Editor e(store);
    if (!e.own_place(macro)) throw Error(std::string(macro) + " is not of this mod: only what it added can be taken out");
    auto m = e.look(macro);
    if (std::string_view(m.attribute("class").value()) == "sector") {
        const auto at = e.find_sector(macro);
        e.drop_sector(at.sector);
        auto list = e.macro(at.cluster).child("connections");
        list.remove_child(named(list, "connection", "name", at.sector_connection));
        return std::move(e.files);
    }
    std::vector<std::string> sectors;
    for (auto c : m.child("connections").children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "sectors") sectors.push_back(c.child("macro").attribute("ref").value());
    for (auto& s : sectors) e.drop_sector(s);
    auto g = e.galaxy();
    for (auto c : g.children("connection"))
        if (same(c.child("macro").attribute("ref").value(), macro)) {
            g.remove_child(c);
            break;
        }
    e.drop_own_macro("clusters", macro);
    auto defaults = e.root(kDefaultsFile);
    if (auto d = named(defaults, "dataset", "macro", macro)) defaults.remove_child(d);
    return std::move(e.files);
}

TakenOut take_out_cluster(const EntityStore& store, std::string_view connection, int nth) {
    Editor e(store);
    auto g = e.galaxy();
    pugi::xml_node cluster;
    int of_name = 0, at = 0;
    for (auto c : g.children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "clusters" && same(c.attribute("name").value(), connection))
            if (++of_name; at++ == nth) cluster = c;
    if (!cluster) throw MessageError({L("There is no %1 any more."), {std::string(connection)}});
    const std::string macro = cluster.child("macro").attribute("ref").value();
    if (e.own_place(macro)) return {remove_place(store, macro), {}};
    auto done = [&] { return TakenOut{std::move(e.files), std::vector<std::string>(e.after.begin(), e.after.end())}; };
    auto leads_there = [&](const pugi::xml_node& c) {
        const auto [from, to] = joined(c);
        return same(from, connection) || same(to, connection);
    };
    // the project's own sectors there go first, with their files
    if (of_name == 1) {
        std::vector<std::pair<std::string, std::string>> own;
        for (auto c : e.look(macro).child("connections").children("connection"))
            if (const std::string s = c.child("macro").attribute("ref").value(); std::string_view(c.attribute("ref").value()) == "sectors" && e.own_place(s))
                own.emplace_back(s, c.attribute("name").value());
        for (auto& [sector, name] : own) {
            e.drop_sector(sector);
            auto list = e.macro(macro).child("connections");
            list.remove_child(named(list, "connection", "name", name));
        }
    }
    if (const auto owner = e.brought_by(kGalaxyFile, cluster.attribute("name").value()); e.of_a_mod(owner)) e.after.insert(*owner);
    // with a second cluster of that name left, only the gates go that end at nothing there
    const bool last = of_name == 1;
    if (!last) g.remove_child(cluster);
    for (auto c = g.first_child(); c;) {
        auto next = c.next_sibling();
        if (std::string_view(c.attribute("ref").value()) != "clusters" && leads_there(c) &&
            (last || !e.leads_somewhere(c.attribute("path").value()) || !e.leads_somewhere(c.child("macro").attribute("path").value())))
            e.drop_gate(c, connection);
        c = next;
    }
    if (!last) return done();
    g.remove_child(cluster);
    const auto places = e.places_in(macro);
    auto stands_there = [&](const pugi::xml_node& s) { return std::count(places.begin(), places.end(), lower(s.child("location").attribute("macro").value())) > 0; };
    bool any = false;
    if (store.exists(kGodFile))
        for (auto s : store.document(kGodFile)->select_nodes("/god/*/*[location]")) any |= stands_there(s.node());
    if (any)
        for (auto s : e.root(kGodFile).select_nodes("*/*[location]"))
            if (stands_there(s.node())) s.node().parent().remove_child(s.node());
    return done();
}

bool only_map_additions(const EntityStore& store, const std::string& path, std::vector<MapAddition>& regions, std::vector<std::string>& skies) {
    if (path.find("maps/") == std::string::npos || !store.exists(path)) return false;
    const std::string mark = Editor(store).mark();
    pugi::xml_document now;
    now.reset(*store.document(path));
    for (auto m : now.document_element().children("macro")) {
        auto list = m.child("connections");
        for (auto c = list.first_child(); c;) {
            auto next = c.next_sibling();
            const std::string name = lower(c.attribute("name").value()), ref = c.attribute("ref").value();
            const bool ours = (ref == "zones" && name.starts_with("zone_" + mark + "_gate")) || (ref == "regions" && name.starts_with(mark + "_region")) ||
                              (ref == "sectors" && store.own_file([&] {
                                   auto found = store.index().macros.resolve(c.child("macro").attribute("ref").value());
                                   return found ? found->path : std::string();
                               }()));
            if (ours && ref == "regions")
                regions.push_back({c.attribute("name").value(), m.attribute("name").value(),
                                   c.child("macro").child("properties").child("region").attribute("ref").value()});
            if (ours) list.remove_child(c);
            c = next;
        }
    }
    // (a gate that is gone is told by its connection in the galaxy)
    pugi::xml_document before;
    before.reset(*store.document(path, false));
    for (auto m : before.document_element().children("macro")) {
        auto list = m.child("connections"), left = named(now.document_element(), "macro", "name", m.attribute("name").value()).child("connections");
        if (!left) continue;
        if (auto a = scenery(m), b = scenery(left.parent()); !same(shows(m), shows(left.parent()))) {
            skies.push_back(m.attribute("name").value());
            if (a) list.remove_child(a);
            if (b) left.remove_child(b);
        }
        for (auto c = list.first_child(); c;) {
            auto next = c.next_sibling();
            if (std::string_view(c.attribute("ref").value()) == "gates" && !named(left, "connection", "name", c.attribute("name").value())) list.remove_child(c);
            c = next;
        }
    }
    return xml_equal(now.document_element(), before.document_element());
}

}  // namespace x4
