#include "x4/map_edit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>

#include "project_text.h"
#include "sky_places.h"
#include "x4/entity.h"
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
constexpr const char* kJobsFile = "libraries/jobs.xml";
constexpr const char* kRegionsFile = "libraries/region_definitions.xml";
constexpr const char* kGroupsFile = "libraries/regionobjectgroups.xml";
// the project's own files of macros, by what they hold (Editor::own_path)
constexpr const char* kOwnFiles[] = {"clusters", "sectors", "zones", "sechighways", "zonehighways"};
// every gate between clusters of one star system is an accelerator, and none elsewhere (34 pairs against 119, 9.00)
constexpr const char *kGate = "props_gates_anc_gate_macro", *kAccelerator = "props_gates_orb_accelerator_01_macro", *kAccelerators = "props_gates_orb_accelerator_";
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
double height_of(const pugi::xml_node& connection) { return connection.child("offset").child("position").attribute("y").as_double(); }
void put_values(pugi::xml_node position, Point at, double height) {
    for (auto [key, value] : {std::pair{"x", at.x}, {"y", height}, {"z", at.z}})
        (position.attribute(key) ? position.attribute(key) : position.append_attribute(key)).set_value(number(value).c_str());
}
bool apart(Point a, double a_height, Point b, double b_height) { return std::abs(a.x - b.x) >= 1 || std::abs(a.z - b.z) >= 1 || std::abs(a_height - b_height) >= 1; }
// to another place, with the turn it has
void move_to(pugi::xml_node connection, Point at, double height) {
    if (!apart(position_of(connection), height_of(connection), at, height)) return;
    auto offset = connection.child("offset") ? connection.child("offset") : connection.prepend_child("offset");
    put_values(offset.child("position") ? offset.child("position") : offset.prepend_child("position"), at, height);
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
    explicit Editor(const EntityStore& store, bool only_read = false) : store_(store), source_([&store](const std::string& p, bool with) { return store.document(p, with); }) {
        if (store.project().empty() && !only_read) throw Error("no project is open");
        if (store.project().empty()) mark_ = "\n";  // (nothing is named so: nothing is the project's)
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
        enter(what, name);
        return m;
    }
    // a copy of a macro under a name of its own
    pugi::xml_node own_copy(const char* what, const std::string& name, const pugi::xml_node& from) {
        auto m = own_root(what).append_copy(from);
        m.attribute("name").set_value(name.c_str());
        enter(what, name);
        return m;
    }
    void enter(const char* what, const std::string& name) {
        auto entry = root(kIndexFile).append_child("entry");
        entry.append_attribute("name").set_value(name.c_str());
        auto value = own_path(what);
        value.resize(value.size() - 4);
        std::replace(value.begin(), value.end(), '/', '\\');
        entry.append_attribute("value").set_value(value.c_str());
    }
    void drop_own_macro(const char* what, std::string_view name) {
        // (in a mod written by hand it may stand in a file of any name)
        const auto found = file_of(name);
        if (!found.empty() && !store_.own_file(found)) return;
        const auto path = found.empty() ? own_path(what) : found;
        bool empty = false;
        if (const auto it = files.find(path); it == files.end() || it->second) {
            auto r = path == own_path(what) ? own_root(what) : root(path);
            if (auto m = named(r, "macro", "name", name)) r.remove_child(m);
            if ((empty = !r.first_child())) files[path] = nullptr;
        }
        auto index = root(kIndexFile);
        for (auto e = index.child("entry"); e;) {
            const auto next = e.next_sibling("entry");
            // (with its file goes also a pattern that leads there)
            if (same(e.attribute("name").value(), name) || (empty && normalize_path(e.attribute("value").value()) + ".xml" == path)) index.remove_child(e);
            e = next;
        }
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

    // Gates whose model was chosen by hand: a change of the star systems leaves them. The game knows nothing of that, so it stands in a note of
    // the project (.x4kit is not packed): <gates><gate zone="macro" name="connection"/></gates>
    std::string chosen_path() const { return "extensions/" + normalize_path(store_.project_dir()) + "/.x4kit/gates.xml"; }
    pugi::xml_node chosen_gates() {
        const auto path = chosen_path();
        if (const auto it = files.find(path); it != files.end() && it->second) return it->second->document_element();
        if (!chosen_) {
            chosen_ = std::make_unique<pugi::xml_document>();
            if (!store_.project_folder().empty()) chosen_->load_file((store_.project_folder() / ".x4kit" / "gates.xml").c_str());  // (damaged: none was chosen)
        }
        return files.contains(path) ? pugi::xml_node() : chosen_->document_element();
    }
    pugi::xml_node chosen_gate(std::string_view zone, std::string_view name) {
        for (auto g : chosen_gates().children("gate"))
            if (same(g.attribute("zone").value(), zone) && same(g.attribute("name").value(), name)) return g;
        return {};
    }
    void choose_gate(std::string_view zone, std::string_view name, bool yes) {
        if (static_cast<bool>(chosen_gate(zone, name)) == yes) return;
        const auto path = chosen_path();
        auto doc = std::make_unique<pugi::xml_document>();
        auto list = doc->append_child("gates");
        for (auto g : chosen_gates().children("gate"))
            if (!same(g.attribute("zone").value(), zone) || !same(g.attribute("name").value(), name)) list.append_copy(g);
        if (yes) {
            auto g = list.append_child("gate");
            g.append_attribute("zone").set_value(lower(zone).c_str());
            g.append_attribute("name").set_value(std::string(name).c_str());
        }
        files[path] = list.first_child() ? std::move(doc) : nullptr;
    }

    // a macro in whatever file holds it, to edit
    pugi::xml_node macro(std::string_view name) {
        const auto path = file_of(name);
        // (made in this very edit: not in the index yet)
        for (auto what : kOwnFiles)
            if (auto it = files.find(own_path(what)); it != files.end() && it->second)
                if (auto n = named(it->second->document_element(), "macro", "name", name)) return n;
        if (path.empty()) throw Error("the macro " + std::string(name) + " is not in the game");
        auto n = named(root(path), "macro", "name", name);
        if (!n) throw Error("the macro " + std::string(name) + " is not in " + path);
        return n;
    }
    // the same to read, without a copy of its file
    pugi::xml_node look(std::string_view name) {
        for (auto what : kOwnFiles)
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
        return write_project_text(files, source_, store_.project(), "", escape_text(name), lang, &store_.game());
    }

    // a number no cluster of the galaxy has: the game's go to 4 digits, the project's start at one derived from its id
    int free_cluster_number() {
        std::uint32_t h = 2166136261u;
        for (unsigned char c : store_.project()) h = (h ^ c) * 16777619u;
        auto g = galaxy();
        for (int n = 10000 + static_cast<int>(h % 80000);; ++n)
            if (!named(g, "connection", "name", "Cluster_" + std::to_string(n) + "_connection")) return n;
    }

    // the star system a cluster is in; 0: none
    int system_of(std::string_view cluster) {
        const auto it = files.find(kDefaultsFile);
        const auto r = it != files.end() && it->second ? it->second->document_element() : store_.document(kDefaultsFile)->document_element();
        return named(r, "dataset", "macro", cluster).child("properties").child("identification").attribute("system").as_int();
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
        auto c = connections(macro(cluster_macro)).append_child("connection");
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

    // (a mod's sector or cluster may have none yet)
    // a zone leaves its sector; a sector that has no list of connections without the project has none again
    void drop_zone(const std::string& sector, std::string_view connection) {
        auto m = macro(sector);
        auto list = m.child("connections");
        list.remove_child(named(list, "connection", "name", connection));
        if (list.first_child()) return;
        const auto file = file_of(sector);
        if (file.empty() || store_.own_file(file)) return;
        const auto before = store_.document(file, false);
        if (const auto was = named(before->document_element(), "macro", "name", sector); was && !was.child("connections")) m.remove_child(list);
    }
    static pugi::xml_node connections(pugi::xml_node place) { return place.child("connections") ? place.child("connections") : place.append_child("connections"); }

    pugi::xml_node zone(pugi::xml_node sector, const std::string& name, Point at) {
        auto c = connections(sector).append_child("connection");
        c.append_attribute("name").set_value((name + "_connection").c_str());
        c.append_attribute("ref").set_value("zones");
        if (at.x != 0 || at.z != 0) set_offset(c, at);
        auto m = c.append_child("macro");
        m.append_attribute("ref").set_value((name + "_macro").c_str());
        m.append_attribute("connection").set_value("sector");
        return own_macro("zones", name + "_macro", "zone", "standardzone");
    }

    // where the path of a gate ends: the macro of its zone; empty: nowhere
    std::string zone_at(const std::vector<std::string>& names) {
        if (names.size() < 4) return {};
        for (auto c : galaxy_read().children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "clusters" || !same(c.attribute("name").value(), names[0])) continue;
            const std::string sector = named(look(c.child("macro").attribute("ref").value()).child("connections"), "connection", "name", names[1]).child("macro").attribute("ref").value();
            if (const std::string zone = named(look(sector).child("connections"), "connection", "name", names[2]).child("macro").attribute("ref").value(); !zone.empty()) return zone;
        }
        return {};
    }
    // (without a copy of its file)
    pugi::xml_node galaxy_read() {
        const auto it = files.find(kGalaxyFile);
        if (it == files.end() || !it->second) held_.push_back(store_.document(kGalaxyFile));
        const auto root = it == files.end() || !it->second ? held_.back()->document_element() : it->second->document_element();
        return root.find_child_by_attribute("macro", "class", "galaxy").child("connections");
    }
    pugi::xml_node gate_at(const std::string& zone, std::string_view name) { return named(look(zone).child("connections"), "connection", "name", name); }

    // one end of a gate: a zone towards the other cluster with the gate in it, facing the sector's middle
    std::string gate(const SectorPlace& here, const SectorPlace& there, const std::string& gate_name, const std::string& end, const Point* place = nullptr, double height = 0) {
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
        if (place) at = *place;
        std::string sector_base = here.sector;
        if (lower(sector_base).ends_with("_macro")) sector_base.resize(sector_base.size() - 6);
        const std::string zone_name = "Zone_" + gate_name + end + "_" + sector_base;
        auto z = zone(s, zone_name, at);
        if (height != 0) move_to(named(s.child("connections"), "connection", "name", zone_name + "_connection"), at, height);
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
        const int system = system_of(here.cluster);
        m.append_attribute("ref").set_value(system && system == system_of(there.cluster) ? kAccelerator : kGate);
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
            if (!zone_macro.empty()) drop_zone(sector_macro, names[2]);
            drop_own_macro("zones", own_zone);
            if (names.size() > 3) choose_gate(own_zone, names[3], false);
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

    // a gate that stays without a way is again what it is without the project (a star system may have made it an accelerator)
    void object_back(std::string_view path) {
        const auto names = path_names(path);
        if (names.size() < 4) return;
        const std::string cluster = named(galaxy(), "connection", "name", names[0]).child("macro").attribute("ref").value();
        const std::string sector = named(look(cluster).child("connections"), "connection", "name", names[1]).child("macro").attribute("ref").value();
        const std::string zone = named(look(sector).child("connections"), "connection", "name", names[2]).child("macro").attribute("ref").value();
        const auto file = file_of(zone);
        if (file.empty() || store_.own_file(file)) return;
        auto ref = [&](const pugi::xml_node& place) { return named(place.child("connections"), "connection", "name", names[3]).child("macro").attribute("ref"); };
        const auto before = store_.document(file, false);
        const auto was = ref(named(before->document_element(), "macro", "name", zone)), now = ref(look(zone));
        if (was && now && !same(was.value(), now.value())) ref(macro(zone)).set_value(was.value());
        choose_gate(zone, names[3], false);
    }
    void drop_gate(pugi::xml_node connection, std::string_view gone = {}) {
        const std::string a = connection.attribute("path").value(), b = connection.child("macro").attribute("path").value();
        drop_gate_end(a, gone, connection), drop_gate_end(b, gone, connection);
        for (auto& end : {a, b}) object_back(end);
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
        drop_jobs(sector_macro, zones);
        drop_superhighways(place);
        for (auto h : look(sector_macro).child("connections").children("connection"))
            if (std::string_view(h.attribute("ref").value()) == "zonehighways") drop_highway("zonehighways", h);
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

    void drop_highway(const char* what, const pugi::xml_node& connection) {
        if (const std::string name = connection.child("macro").attribute("ref").value(); !name.empty() && own_place(name)) drop_own_macro(what, name);
    }
    // those of a copied cluster that began or ended in a sector, with their ends in the other sectors
    void drop_superhighways(const SectorPlace& gone) {
        std::vector<std::string> names;
        for (auto c : look(gone.cluster).child("connections").children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "sechighways") continue;
            for (auto& end : highway_ends(c))
                if (same(end.first, gone.sector_connection)) {
                    names.push_back(c.attribute("name").value());
                    break;
                }
        }
        for (auto& name : names) {
            auto list = macro(gone.cluster).child("connections");
            auto c = named(list, "connection", "name", name);
            for (auto& [sector, zone] : highway_ends(c)) {
                if (same(sector, gone.sector_connection)) continue;
                const std::string there = named(list, "connection", "name", sector).child("macro").attribute("ref").value();
                const std::string its = named(look(there).child("connections"), "connection", "name", zone).child("macro").attribute("ref").value();
                if (its.empty() || !own_place(its)) continue;
                drop_zone(there, zone);
                drop_own_macro("zones", its);
            }
            drop_highway("sechighways", c);
            list.remove_child(c);
        }
    }
    // a superhighway's: the connections of sector and zone
    static std::vector<std::pair<std::string, std::string>> highway_ends(const pugi::xml_node& connection) {
        std::vector<std::pair<std::string, std::string>> out;
        for (auto e : connection.child("macro").child("connections").children("connection"))
            if (auto p = path_names(e.child("macro").attribute("path").value()); p.size() >= 2) out.emplace_back(p[0], p[1]);
        return out;
    }

    // the project's jobs that send ships only there
    void drop_jobs(const std::string& sector_macro, const std::vector<std::string>& zones) {
        if (!store_.exists(kJobsFile)) return;
        const auto now = store_.document(kJobsFile), before = store_.document(kJobsFile, false);
        std::vector<std::string> ids;
        for (auto j : now->document_element().children("job")) {
            const auto at = lower(j.child("location").attribute("macro").value());
            const std::string id = j.attribute("id").value();
            if (at.empty() || (at != lower(sector_macro) && std::find(zones.begin(), zones.end(), at) == zones.end())) continue;
            if (!before->document_element().find_child_by_attribute("job", "id", id.c_str())) ids.push_back(id);
        }
        if (ids.empty()) return;
        auto list = root(kJobsFile);
        for (auto& id : ids) list.remove_child(list.find_child_by_attribute("job", "id", id.c_str()));
    }

    void place_region(pugi::xml_node list, const std::string& name, Point at, std::string_view region, double height = 0) {
        auto c = list.append_child("connection");
        c.append_attribute("name").set_value(name.c_str());
        c.append_attribute("ref").set_value("regions");
        set_offset(c, at);
        if (height != 0) c.child("offset").child("position").attribute("y").set_value(number(height).c_str());
        auto m = c.append_child("macro");
        m.append_attribute("name").set_value((name + "_macro").c_str());
        auto component = m.append_child("component");
        component.append_attribute("connection").set_value("cluster");
        component.append_attribute("ref").set_value("standardregion");
        m.append_child("properties").append_child("region").append_attribute("ref").set_value(std::string(region).c_str());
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
    std::unique_ptr<pugi::xml_document> chosen_;  // the project's note on gates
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

void check_free_cell(const pugi::xml_node& connections, double x, double z, std::string_view but) {
    for (auto c : connections.children("connection"))
        if (auto at = position_of(c); std::string_view(c.attribute("ref").value()) == "clusters" && !same(c.attribute("name").value(), but) &&
                                      std::abs(at.x - x) < kClusterWidth / 2 && std::abs(at.z - z) < kClusterHeight / 2)
            throw MessageError({L("There is a cluster already."), {}});
}

namespace {

// the cluster itself, without a sector: its number's name ("Cluster_12345"), the macro and its <properties>
struct Begun {
    std::string base, macro;
    pugi::xml_node properties;
};
Begun begin_cluster(const EntityStore& store, Editor& e, const NewCluster& what, int lang) {
    check_name(what.name);
    const double column = what.x / kClusterWidth, row = what.z / kClusterHeight;
    if (std::abs(column - std::round(column)) > 1e-6 || std::abs(row - std::round(row)) > 1e-6 ||
        (std::llround(column) + std::llround(row)) % 2 != 0)
        throw MessageError({L("This is no place on the galaxy's grid."), {}});
    check_free_cell(e.galaxy(), what.x, what.z);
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
    return {base, macro_name, properties};
}

// What a copy takes from a cluster or a sector of the map
struct Template {
    bool whole = false;                      // the cluster with all its sectors
    std::string cluster, sector;             // macros; sector: of a single one
    std::vector<pugi::xml_node> sectors;     // connections in the cluster
};
Template find_template(Editor& e, std::string_view macro) {
    Template out;
    const auto m = e.look(macro);
    const std::string_view cls = m.attribute("class").value();
    if (cls != "cluster" && cls != "sector") throw Error("no cluster or sector " + std::string(macro));
    out.whole = cls == "cluster";
    if (out.whole) out.cluster = m.attribute("name").value();
    else {
        const auto at = e.find_sector(macro);
        out.cluster = at.cluster, out.sector = at.sector;
    }
    for (auto c : e.look(out.cluster).child("connections").children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "sectors" && (out.whole || same(c.child("macro").attribute("ref").value(), out.sector))) out.sectors.push_back(c);
    if (out.sectors.empty()) throw Error(std::string(macro) + " holds no sector");
    return out;
}
// Regions hang on the cluster: each belongs to the nearest sector (as map.cpp tells them)
std::vector<pugi::xml_node> regions_in(const pugi::xml_node& list, const Template& t) {
    std::vector<pugi::xml_node> out;
    for (auto r : list.children("connection")) {
        if (std::string_view(r.attribute("ref").value()) != "regions") continue;
        const auto at = position_of(r);
        std::string near;
        double best = 1e300;
        for (auto s : list.children("connection")) {
            if (std::string_view(s.attribute("ref").value()) != "sectors") continue;
            const auto p = position_of(s);
            if (const double d = std::hypot(p.x - at.x, p.z - at.z); d < best) best = d, near = s.child("macro").attribute("ref").value();
        }
        if (t.whole || same(near, t.sector)) out.push_back(r);
    }
    return out;
}
std::vector<pugi::xml_node> regions_of(Editor& e, const Template& t) { return regions_in(e.look(t.cluster).child("connections"), t); }
// where stations and jobs may stand to come along, lower case
std::set<std::string> places_of(Editor& e, const Template& t) {
    std::set<std::string> out;
    if (t.whole) out.insert(lower(t.cluster));
    for (auto s : t.sectors) {
        const std::string macro = s.child("macro").attribute("ref").value();
        out.insert(lower(macro));
        for (auto z : e.look(macro).child("connections").children("connection"))
            if (std::string_view(z.attribute("ref").value()) == "zones") out.insert(lower(z.child("macro").attribute("ref").value()));
    }
    out.erase("");
    return out;
}
// what a station is built from; a design only one station of the game has is a landmark, a headquarters or part of a story
std::string design_of(const pugi::xml_node& s) {
    const auto b = s.child("station");
    for (auto key : {"constructionplan", "ref", "macro"})
        if (auto a = b.attribute(key)) return std::string(key) + " " + lower(a.value());
    return "tags " + lower(b.child("select").attribute("tags").value());
}
bool of_a_gamestart(const pugi::xml_node& s) {
    for (auto q : s.child("quotas").children("quota"))
        if (q.attribute("gamestart")) return true;
    return static_cast<bool>(s.child("quota").attribute("gamestart"));
}
// (switched on by a script that knows only the game's own)
bool sleeps(const pugi::xml_node& n) { return n.attribute("startactive") && !n.attribute("startactive").as_bool(); }

struct Movable {
    std::vector<std::string> stations, once, jobs;  // ids
};
Movable movable(const EntityStore& store, const std::set<std::string>& places) {
    Movable out;
    if (store.exists(kGodFile)) {
        const auto god = store.document(kGodFile);
        const auto list = god->document_element().child("stations");
        std::map<std::string, int> designs;
        for (auto s : list.children("station")) ++designs[design_of(s)];
        for (auto s : list.children("station")) {
            if (!places.contains(lower(s.child("location").attribute("macro").value()))) continue;
            const bool once = designs[design_of(s)] < 2 || sleeps(s) || of_a_gamestart(s) || same(s.attribute("owner").value(), "player") || same(s.attribute("type").value(), "headquarters");
            (once ? out.once : out.stations).push_back(s.attribute("id").value());
        }
    }
    if (store.exists(kJobsFile))
        for (auto j : store.document(kJobsFile)->document_element().children("job"))
            if (!sleeps(j) && !of_a_gamestart(j) && places.contains(lower(j.child("location").attribute("macro").value()))) out.jobs.push_back(j.attribute("id").value());
    return out;
}

// The names of a copy: "Zone001_Cluster_01_Sector002" becomes "Zone001_Cluster_12345_Sector002". Names of the game all hold their cluster's;
// one of a mod that does not gets the new one in front
class Renamer {
public:
    Renamer(std::string from, std::string to, std::string sector, std::string sector_to)
        : from_(lower(from)), to_(std::move(to)), sector_(lower(sector)), sector_to_(std::move(sector_to)) {}

    std::string operator()(const std::string& name) const {
        if (name.empty()) return name;
        if (!sector_.empty())
            if (auto out = swapped(name, sector_, sector_to_)) return *out;
        if (auto out = swapped(name, from_, to_)) return *out;
        return to_ + "_" + name;
    }
    std::string path(std::string_view path) const {
        std::string out;
        for (std::size_t p = 0; p <= path.size();) {
            const auto end = std::min(path.find('/', p), path.size());
            const auto part = path.substr(p, end - p);
            if (p) out += '/';
            out += part.empty() || part == ".." || part == "." ? std::string(part) : (*this)(std::string(part));
            p = end + 1;
        }
        return out;
    }
    // of macros, which are unique in the game; asked twice it is the same
    std::string macro(const std::string& name) {
        auto& out = macros_[lower(name)];
        if (!out.empty()) return out;
        const auto wanted = (*this)(name);
        out = wanted;
        for (int n = 2; !used_.insert(lower(out)).second; ++n) out = base_of(wanted) + "_" + std::to_string(n) + "_macro";
        return out;
    }
    const std::map<std::string, std::string>& macros() const { return macros_; }

private:
    // each place that stands there whole: "Cluster_1" is not in "Cluster_12"
    static std::optional<std::string> swapped(const std::string& name, const std::string& from, const std::string& to) {
        const auto low = lower(name);
        std::string out;
        bool any = false;
        for (std::size_t p = 0; p < name.size();) {
            if (low.compare(p, from.size(), from) == 0 && (p + from.size() >= low.size() || !(low[p + from.size()] >= '0' && low[p + from.size()] <= '9')))
                out += to, p += from.size(), any = true;
            else out += name[p++];
        }
        return any ? std::optional(out) : std::nullopt;
    }
    std::string from_, to_, sector_, sector_to_;
    std::map<std::string, std::string> macros_;
    std::set<std::string> used_;
};

// names, paths and macros in what was copied; a macro that did not come along (a gate's model, an asteroid) keeps its name
void rename_within(const pugi::xml_node& node, const Renamer& names) {
    for (auto c : node.select_nodes("descendant-or-self::connection[@name]")) c.node().attribute("name").set_value(names(c.node().attribute("name").value()).c_str());
    for (auto p : node.select_nodes("descendant-or-self::*/@path")) p.attribute().set_value(names.path(p.attribute().value()).c_str());
    for (auto m : node.select_nodes("descendant::macro[@ref]"))
        if (auto it = names.macros().find(lower(m.node().attribute("ref").value())); it != names.macros().end()) m.node().attribute("ref").set_value(it->second.c_str());
}
// a macro named in a value, alone or in an expression ("macro.cluster_01_sector001_macro")
void rename_values(const pugi::xml_node& node, const std::map<std::string, std::string>& macros) {
    auto word = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; };
    for (auto x : node.select_nodes("descendant-or-self::*/@*")) {
        const std::string value = x.attribute().value();
        std::string out;
        for (std::size_t p = 0; p < value.size();) {
            auto end = p;
            while (end < value.size() && word(value[end])) ++end;
            if (end == p) {
                out += value[p++];
                continue;
            }
            const auto it = macros.find(lower(value.substr(p, end - p)));
            out += it == macros.end() ? value.substr(p, end - p) : it->second;
            p = end;
        }
        if (out != value) x.attribute().set_value(out.c_str());
    }
}

constexpr const char* kResources[] = {"resources", "resourceareas", "resourcebounds"};

}  // namespace

namespace {

// What can be mined in a region: by the groups its fields are made of, and what gas fields name themselves
class Fields {
public:
    explicit Fields(const EntityStore& store, const EditedFiles* edited = nullptr) {
        auto& groups = groups_;
        if (store.exists(kGroupsFile))
            for (auto g : store.document(kGroupsFile)->document_element().children("group"))
                if (const auto of = g.attribute("resource")) groups.emplace(lower(g.attribute("name").value()), lower(of.value()));
        if (!store.exists(kRegionsFile)) return;
        const auto saved = store.document(kRegionsFile);
        const auto it = edited ? edited->find(kRegionsFile) : EditedFiles::const_iterator();
        const pugi::xml_document& doc = edited && it != edited->end() && it->second ? *it->second : *saved;
        for (auto r : doc.document_element().children("region")) {
            auto& wares = regions_[lower(r.attribute("name").value())];
            for (auto f : r.child("fields").children()) wares.merge(of(f));
        }
    }
    // of one part of a region
    std::set<std::string> of(const pugi::xml_node& part) const {
        std::set<std::string> wares;
        if (auto g = groups_.find(lower(part.attribute("groupref").value())); g != groups_.end()) wares.insert(g->second);
        std::istringstream named(lower(part.attribute("resources").value()));
        for (std::string w; named >> w;) wares.insert(w);
        return wares;
    }
    const std::set<std::string>& in(std::string_view region) const {
        static const std::set<std::string> none;
        const auto it = regions_.find(lower(region));
        return it == regions_.end() ? none : it->second;
    }

private:
    std::map<std::string, std::string> groups_;
    std::map<std::string, std::set<std::string>> regions_;
};
std::string region_of(const pugi::xml_node& connection) { return connection.child("macro").child("properties").child("region").attribute("ref").value(); }

// the wares a sector's resource areas hold, lower case
// with the fields they want: the game gives each area its whole amount in whatever part of it lies in a field (X4.exe scales the yield by the
// overlap), so more fields bring no more, they spread it. The radii: tiny 20 km, small 30, medium 50, large 100, huge 200
constexpr int kMostFields = 4;
std::map<std::string, int> area_wares(const pugi::xml_node& properties) {
    std::map<std::string, int> out;
    for (auto a : properties.child("resourceareas").children("resourcearea"))
        if (auto ware = get_path(a, "@ref#1"); ware && !ware->empty()) {
            const std::string size = get_path(a, "@ref#0").value_or("");
            auto& n = out[lower(*ware)];
            n = std::max(n, size == "sphere_huge" ? kMostFields : size == "sphere_large" ? 3 : size == "sphere_medium" ? 2 : 1);
        }
    return out;
}
// the game's own fields for them, each of which it uses in 11 sectors or more; scrap: the one wreck field that is of no race and no story
const char* field_for(std::string_view ware) {
    if (ware == "ore" || ware == "silicon" || ware == "nividium") return "p1_40km_asteroid_field";
    if (ware == "ice") return "p1_40km_ice_field";
    if (ware == "hydrogen") return "p1_40km_hydrogen_field";
    if (ware == "helium") return "p1_40km_helium_field";
    if (ware == "methane") return "p1_40km_methane_field";
    if (ware == "rawscrap") return "p1_wreckfield_station_10km";
    return "";
}
bool sectors_hold_resources(const EntityStore& store) { return std::atoi(store.game().game_version().c_str()) >= 900; }

std::set<std::string> without_field(Editor& e, const Fields& fields, const Template& t, const pugi::xml_node& properties) {
    std::set<std::string> out;
    for (auto& [ware, size] : area_wares(properties)) out.insert(ware);
    if (out.empty()) return out;
    for (auto r : regions_of(e, t))
        for (auto& w : fields.in(region_of(r))) out.erase(w);
    for (auto& w : fields.in("globalregion_" + t.sector)) out.erase(w);
    return out;
}

}  // namespace

std::map<std::string, std::vector<std::string>> resources_without_field(const EntityStore& store, FieldCheck* check) {
    std::map<std::string, std::vector<std::string>> out;
    if (store.project().empty() || !sectors_hold_resources(store)) return out;
    const auto now = store.document(kDefaultsFile), before = store.document(kDefaultsFile, false);
    std::optional<Editor> e;
    std::optional<Fields> fields;
    for (auto d : now->document_element().children("dataset")) {
        const std::string sector = d.attribute("macro").value();
        const auto wares = area_wares(d.child("properties"));
        if (wares.empty() || wares == area_wares(named(before->document_element(), "dataset", "macro", sector).child("properties"))) continue;
        if (!e) e.emplace(store), fields.emplace(store);
        try {
            const auto lost = without_field(*e, *fields, find_template(*e, sector), d.child("properties"));
            if (!lost.empty()) out.emplace(lower(sector), std::vector<std::string>(lost.begin(), lost.end()));
            if (check) ++check->sectors;
        } catch (const Error& error) {  // (of another galaxy, or a cluster nobody has: nothing is placed there from here)
            if (check) check->skipped.emplace(sector, error.what());
        }
    }
    return out;
}

bool has_ready_field(std::string_view ware) { return *field_for(ware) != 0; }

EditedFiles settle_fields(const EntityStore& store, std::string_view sector, EditedFiles start) {
    if (!sectors_hold_resources(store)) return start;
    Editor e(store);
    e.files = std::move(start);
    Template t;
    try {
        t = find_template(e, sector);
    } catch (const Error&) {
        return std::move(e.files);
    }
    if (t.whole) return std::move(e.files);
    const Fields fields(store, &e.files);
    const auto file = e.files.find(kDefaultsFile);
    const auto game = store.document(kDefaultsFile);
    const auto properties = named(file != e.files.end() && file->second ? file->second->document_element() : game->document_element(), "dataset", "macro", sector).child("properties");

    const Point middle = position_of(t.sectors.front());
    const auto box = properties.child("resourcebounds");
    const Point centre{box.child("center").attribute("x").as_double(), box.child("center").attribute("z").as_double()};
    const double wide = box.child("max").attribute("x").as_double(), deep = box.child("max").attribute("z").as_double();
    auto inside = [&](const Point& p) { return (wide <= 0 || std::abs(p.x - centre.x) <= wide) && (deep <= 0 || std::abs(p.z - centre.z) <= deep); };

    // How many of which field: more for wider areas, none where the sector has another region with the ware (the game's own do as well)
    const std::string mark = e.mark() + "_field";
    auto ours = [&](const pugi::xml_node& r) { return lower(r.attribute("name").value()).starts_with(mark); };
    auto wares = area_wares(properties);
    for (auto r : regions_of(e, t))
        if (!ours(r))
            for (auto& w : fields.in(region_of(r))) wares.erase(w);
    for (auto& w : fields.in("globalregion_" + t.sector)) wares.erase(w);
    std::map<std::string, int> wanted;
    for (auto& [ware, size] : wares)
        if (const std::string field = field_for(ware); fields.in(field).contains(ware)) wanted[field] = std::max(wanted[field], size);

    // Those placed before stay where they are; gone are the ones too many and those outside of where the sector lets its areas lie
    struct Own {
        std::string name, field;
        Point at;
    };
    std::vector<Own> kept;
    std::vector<std::string> gone;
    auto left = wanted;
    for (auto r : regions_of(e, t)) {
        if (!ours(r)) continue;
        Own o{r.attribute("name").value(), region_of(r), {position_of(r).x - middle.x, position_of(r).z - middle.z}};
        if (const auto it = left.find(o.field); inside(o.at) && it != left.end() && it->second > 0) --it->second, kept.push_back(std::move(o));
        else gone.push_back(o.name);
    }

    // Away from the middle, where ships and stations begin, from the zones and from other fields. The game's own lie 18 to 208 km out, half
    // of them beyond 140, and often 30 to 40 km from the next
    std::vector<Point> taken;
    for (auto z : e.look(t.sector).child("connections").children("connection"))
        if (std::string_view(z.attribute("ref").value()) == "zones") taken.push_back(position_of(z));
    for (auto r : regions_of(e, t))
        if (!ours(r) && !fields.in(region_of(r)).empty()) taken.push_back({position_of(r).x - middle.x, position_of(r).z - middle.z});
    auto nearest = [](const std::vector<Point>& all, const Point& p) {
        double d = 1e300;
        for (auto& o : all) d = std::min(d, std::hypot(o.x - p.x, o.z - p.z));
        return d;
    };
    std::vector<double> rings{90'000, 130'000, 170'000, 40'000};
    if (wide > 0 && deep > 0 && std::min(wide, deep) < 90'000) rings.push_back(0.8 * std::min(wide, deep));
    auto place = [&]() -> std::pair<Point, double> {
        Point best = centre;
        double most = nearest(taken, centre) < 1 ? 0 : -1;
        for (const double out : rings)
            for (int k = 0; k < 12 && most < 60'000; ++k) {
                const double a = (k * 5 % 12) * std::numbers::pi / 6;
                const Point p{std::round(centre.x + out * std::cos(a)), std::round(centre.z + out * std::sin(a))};
                if (!inside(p)) continue;
                if (const double d = nearest(taken, p); d > most) best = p, most = d;
            }
        return {best, most};
    };
    // Fields that lie on each other part once there is room: the bounds were small when they were placed
    for (auto& o : kept) {
        if (const double now = nearest(taken, o.at); now < 30'000)
            if (const auto [at, room] = place(); room >= 30'000) {
                gone.push_back(o.name), ++left[o.field];
                continue;  // (placed anew below, with the missing ones)
            }
        taken.push_back(o.at);
    }
    for (auto& name : gone) {
        auto list = e.macro(t.cluster).child("connections");
        list.remove_child(named(list, "connection", "name", name));
    }
    // the first of each before the second of any; what is more than one only with room for it
    for (int round = 0; round < kMostFields; ++round)
        for (auto& [field, missing] : left) {
            if (missing <= 0) continue;
            const bool first = missing == wanted[field];
            const auto [at, room] = place();
            if (!first && room < 30'000) continue;
            --missing;
            taken.push_back(at);
            auto list = e.macro(t.cluster).child("connections");
            int k = 1;
            while (named(list, "connection", "name", mark + std::to_string(k))) ++k;
            e.place_region(list, mark + std::to_string(k), {middle.x + at.x, middle.z + at.z}, field, box.child("center").attribute("y").as_double());
        }
    return std::move(e.files);
}

namespace {

// a pair of gates between two sectors; `place`: of the one in `a`. The name of their connection
std::string join(Editor& e, const SectorPlace& a, const SectorPlace& b, const Point* place = nullptr, double height = 0);
void check_gate(const pugi::xml_node& galaxy, const SectorPlace& a, const SectorPlace& b);  // throws when one joins these two
void connect(Editor& e, const std::string& name, const std::string& path_a, const std::string& path_b);
bool gate_zone_there(Editor& e, const SectorPlace& a, const SectorPlace& b, const std::string& name);  // (of a gate that leads elsewhere now)
bool is_special(std::string_view model);

constexpr double kReach = 500'000;       // of a sector alone in its cluster; the game's own fields lie within 208 km
constexpr std::size_t kMostPlaced = 200;  // of the project's fields in one sector
constexpr const char* kReadyFields[] = {"p1_40km_asteroid_field", "p1_40km_ice_field", "p1_40km_hydrogen_field", "p1_40km_helium_field", "p1_40km_methane_field", "p1_wreckfield_station_10km"};

Template sector_template(Editor& e, std::string_view sector) {
    auto t = find_template(e, sector);
    if (t.whole) throw Error(std::string(sector) + " is a cluster, not a sector");
    return t;
}
// placed by the project: by its own names, and whatever hangs on a cluster of its own
bool own_region_place(Editor& e, const Template& t, const pugi::xml_node& r) {
    const auto name = lower(r.attribute("name").value());
    return e.own_place(t.cluster) || name.starts_with(e.mark() + "_field") || name.starts_with(e.mark() + "_region");
}
// a field one could mine, or whatever the project put there; not fog and gravity
bool placeable(const Fields& fields, const pugi::xml_node& r, bool own) {
    const auto region = region_of(r);
    return !region.empty() && (own || !fields.in(region).empty());
}
// the regions of the sector without the project, by name
struct Before : std::map<std::string, pugi::xml_node> {
    std::shared_ptr<const pugi::xml_document> held;
};
Before regions_before(Editor& e, const EntityStore& store, const Template& t) {
    Before out;
    const auto file = e.file_of(t.cluster);
    if (file.empty() || store.project().empty() || store.own_file(file)) return out;
    out.held = store.document(file, false);
    for (auto r : regions_in(named(out.held->document_element(), "macro", "name", t.cluster).child("connections"), t)) out.emplace(lower(r.attribute("name").value()), r);
    return out;
}
double reach_of(Editor& e, const Template& t) {
    const auto middle = position_of(t.sectors.front());
    double out = kReach;
    for (auto c : e.look(t.cluster).child("connections").children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "sectors" && !same(c.child("macro").attribute("ref").value(), t.sector))
            out = std::min(out, std::hypot(position_of(c).x - middle.x, position_of(c).z - middle.z) / 2 * 0.98);
    return out;
}
// A region has one <boundary>, or <boundaries> with several: the first gives the shape, those with invert="true" cut holes into it
// (the Boron sectors' belts). `shape_of`: whichever of the two it has, as a whole
pugi::xml_node shape_of(const pugi::xml_node& region) { return region.child("boundary") ? region.child("boundary") : region.child("boundaries"); }
pugi::xml_node boundary_of(const pugi::xml_node& region) {
    const auto shape = shape_of(region);
    if (std::string_view(shape.name()) != "boundaries") return shape;
    const auto solid = shape.find_child([](const pugi::xml_node& b) { return std::string_view(b.name()) == "boundary" && !b.attribute("invert").as_bool(); });
    return solid ? solid : shape.child("boundary");
}

double extent(const pugi::xml_node& boundary) {
    const auto s = boundary.child("size");
    return std::max({s.attribute("r").as_double(), s.attribute("x").as_double(), s.attribute("z").as_double()});
}

bool has_radius(const pugi::xml_node& boundary) { return boundary.child("size").attribute("r").as_double() > 0; }

using Vec = std::array<double, 3>;
double length(const Vec& v) { return std::hypot(v[0], v[1], v[2]); }
// how a region's connection is turned; <rotation> wins over <quaternion> (docs/formats/xmf.md)
struct Turn {
    std::array<double, 4> q{0, 0, 0, 1};
    explicit Turn(const pugi::xml_node& connection) {
        const auto offset = connection.child("offset");
        if (const auto r = offset.child("rotation")) {
            const auto f = angles_rotation(std::format("{:.2f} {:.2f} {:.2f}", std::remainder(r.attribute("yaw").as_double(), 360), std::remainder(r.attribute("pitch").as_double(), 360), std::remainder(r.attribute("roll").as_double(), 360)));
            q = {f[0], f[1], f[2], f[3]};
        } else if (const auto n = offset.child("quaternion")) q = {n.attribute("qx").as_double(), n.attribute("qy").as_double(), n.attribute("qz").as_double(), n.attribute("qw").as_double(1)};
        const double size = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (size > 1e-6 && std::isfinite(size)) for (auto& c : q) c /= size;
        else q = {0, 0, 0, 1};
    }
    Vec apply(const Vec& v, bool back = false) const {
        const double s = back ? -1 : 1;
        const Vec u{s * q[0], s * q[1], s * q[2]};
        const auto cross = [](const Vec& a, const Vec& b) { return Vec{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
        const auto t = cross(u, v), w = cross(u, t);
        return {v[0] + 2 * (q[3] * t[0] + w[0]), v[1] + 2 * (q[3] * t[1] + w[1]), v[2] + 2 * (q[3] * t[2] + w[2])};
    }
    WayPoint apply(const WayPoint& p, bool back = false) const {
        const auto at = apply(Vec{p.x, p.y, p.z}, back), to = apply(Vec{p.tx, p.ty, p.tz}, back);
        return {at[0], at[1], at[2], to[0], to[1], to[2], p.before, p.after};
    }
};
// where the front of something looks from above that hangs in `outer` by `connection`; degrees, 0 north, 90 east
double yaw_of(const pugi::xml_node& outer, const pugi::xml_node& connection) {
    const auto v = Turn(outer).apply(Turn(connection).apply(Vec{0, 0, 1}));
    const double yaw = std::atan2(v[0], v[2]) * 180 / std::numbers::pi;
    return std::abs(yaw) < 1e-4 ? 0 : yaw;
}
double turned_by(double from, double to) { return std::remainder(to - from, 360); }
// turned from above, with the tilt it has
void turn_by(pugi::xml_node connection, double degrees) {
    const Turn now(connection);
    const double half = degrees * std::numbers::pi / 360, s = std::sin(half), c = std::cos(half);
    const auto& q = now.q;
    const std::array<std::pair<const char*, double>, 4> next = {{{"qx", c * q[0] + s * q[2]}, {"qy", c * q[1] + s * q[3]}, {"qz", c * q[2] - s * q[0]}, {"qw", c * q[3] - s * q[1]}}};
    auto offset = connection.child("offset") ? connection.child("offset") : connection.prepend_child("offset");
    offset.remove_child("rotation");
    auto n = offset.child("quaternion") ? offset.child("quaternion") : offset.append_child("quaternion");
    for (auto& [key, value] : next) (n.attribute(key) ? n.attribute(key) : n.append_attribute(key)).set_value(value);
}
WayPoint point_of(const pugi::xml_node& s) {
    auto n = [&](const char* key) { return s.attribute(key).as_double(); };
    return {n("x"), n("y"), n("z"), n("tx"), n("ty"), n("tz"), n("inlength"), n("outlength")};
}
std::vector<WayPoint> way_of(const pugi::xml_node& boundary, const Turn& turn) {
    std::vector<WayPoint> out;
    for (auto s : boundary.children("splineposition")) out.push_back(turn.apply(point_of(s)));
    return out;
}
// the same to a metre; a handle without length has no direction
bool alike(const WayPoint& a, const WayPoint& b) {
    auto near = [](const Vec& p, const Vec& q) { return length({p[0] - q[0], p[1] - q[1], p[2] - q[2]}) < 1; };
    auto handle = [](const WayPoint& p, double far) { return Vec{p.tx * far, p.ty * far, p.tz * far}; };
    return near({a.x, a.y, a.z}, {b.x, b.y, b.z}) && near(handle(a, a.before), handle(b, b.before)) && near(handle(a, a.after), handle(b, b.after));
}
bool alike(const std::vector<WayPoint>& a, const std::vector<WayPoint>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const WayPoint& p, const WayPoint& q) { return alike(p, q); });
}
constexpr std::size_t kMostPoints = 64;  // (the game's longest belt has 34)

constexpr double kSmallestField = 2'500, kLargestField = 100'000;

// the regions in use, with how often
std::map<std::string, int> region_uses(Editor& e, const EntityStore& store) {
    std::map<std::string, int> out;
    const auto galaxy = store.document(kGalaxyFile);
    for (auto c : galaxy->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections").children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "clusters")
            for (auto r : e.look(c.child("macro").attribute("ref").value()).child("connections").children("connection"))
                if (std::string_view(r.attribute("ref").value()) == "regions") ++out[lower(region_of(r))];
    return out;
}

// Gives a field the wares and the radius asked for. `first`: its connection without the project
void fill_field(Editor& e, const EntityStore& store, pugi::xml_node connection, const FieldPlace& p, const pugi::xml_node& first) {
    auto ref = connection.child("macro").child("properties").child("region").attribute("ref");
    if (p.wares.empty() && p.radius <= 0 && !p.way) return;
    const Fields now(store, &e.files);
    auto definition = [](const pugi::xml_node& root, std::string_view name) { return named(root, "region", "name", name); };
    std::set<std::string> want;
    for (auto& w : p.wares) want.insert(lower(w));
    if (want.empty()) want = now.in(ref.value());
    const auto edited = e.files.find(kRegionsFile);
    const auto saved = store.document(kRegionsFile), before = store.document(kRegionsFile, false);
    const auto from = definition(edited != e.files.end() && edited->second ? edited->second->document_element() : saved->document_element(), ref.value());
    if (!from) throw Error("no region " + std::string(ref.value()));
    const double old = boundary_of(from).child("size").attribute("r").as_double(), radius = p.radius > 0 ? p.radius : old;
    const bool resized = std::abs(radius - old) >= 1;
    const Turn turn(connection);
    const auto old_way = way_of(boundary_of(from), turn), way = p.way.value_or(old_way);
    const bool bent = !alike(old_way, way);
    if (bent && (way.size() == 1 || way.size() > kMostPoints)) throw Error("a belt has 2 to " + std::to_string(kMostPoints) + " points");
    for (std::size_t i = 0; bent && i < way.size(); ++i) {
        const auto& w = way[i];
        for (double v : {w.x, w.y, w.z, w.tx, w.ty, w.tz, w.before, w.after})
            if (!std::isfinite(v) || std::abs(v) > 8 * kReach) throw Error("a point of the belt lies too far away");
        if (w.before < 0 || w.after < 0 || ((w.before > 0 || w.after > 0) && length({w.tx, w.ty, w.tz}) < 1e-6)) throw Error("a point of the belt has no direction");
        if (i && length({w.x - way[i - 1].x, w.y - way[i - 1].y, w.z - way[i - 1].z}) < 100)
            throw MessageError({L("Two points of the belt lie on each other. Move or delete one."), {}});
    }
    if (resized && !has_radius(boundary_of(from)) && way.empty()) throw Error("this field has no radius");
    if (resized && (!std::isfinite(radius) || radius < kSmallestField || radius > std::max(kLargestField, old)))
        throw MessageError({L("A field can be %1 to %2 km across."), {number(2 * kSmallestField / 1000), number(2 * kLargestField / 1000)}});
    if (want == now.in(ref.value()) && !resized && !bent) return;

    const auto uses = region_uses(e, store);
    const auto used = [&](std::string_view region) {
        const auto it = uses.find(lower(region));
        return it == uses.end() ? 0 : it->second;
    };
    const bool shared = used(ref.value()) > 1 || std::any_of(std::begin(kReadyFields), std::end(kReadyFields), [&](auto r) { return same(r, ref.value()); });
    // as the game has it: its own region again, whole
    const std::string first_ref = first ? region_of(first) : std::string();
    const auto original = first_ref.empty() ? pugi::xml_node() : definition(before->document_element(), first_ref);
    std::set<std::string> held;
    for (auto part : original.child("fields").children()) held.merge(now.of(part));
    const auto first_boundary = boundary_of(original);
    const bool as_it_was = original && alike(way_of(first_boundary, turn), way);
    if (as_it_was && held == want && std::abs(first_boundary.child("size").attribute("r").as_double() - radius) < 1) {
        if (!same(first_ref, ref.value())) return void(ref.set_value(first_ref.c_str()));
        auto def = definition(e.root(kRegionsFile), first_ref);
        def.insert_copy_after(original.child("fields"), def.child("fields"));
        def.remove_child("fields");
        const auto shape = shape_of(def);
        def.insert_copy_after(shape_of(original), shape);
        def.remove_child(shape);
        // (bending gave it a falloff where it had none)
        if (!original.child("falloff")) def.remove_child("falloff");
        else if (!xml_equal(original.child("falloff"), def.child("falloff"))) {
            def.remove_child("falloff");
            def.insert_copy_after(original.child("falloff"), shape_of(def));
        }
        return;
    }

    auto root = e.root(kRegionsFile);
    auto def = definition(root, ref.value());
    const std::string own = e.mark() + "_fieldkind";
    if (shared) {
        int k = 1;
        while (definition(root, own + std::to_string(k))) ++k;
        def = root.append_copy(def);
        def.attribute("name").set_value((own + std::to_string(k)).c_str());
        ref.set_value(def.attribute("name").value());
    }
    auto parts = def.child("fields") ? def.child("fields") : def.append_child("fields");
    auto is = [](const pugi::xml_node& n, const char* name) { return std::string_view(n.name()) == name; };
    // the fog that goes with a gas: "hydrogen"
    auto fog_of = [&](const pugi::xml_node& list, const std::string& ware) {
        return list.find_child([&](const pugi::xml_node& n) { return is(n, "volumetricfog") && lower(n.attribute("medium").value()) == ware; });
    };
    for (auto part = parts.first_child(); part;) {
        const auto next = part.next_sibling();
        std::string left;
        bool gone = false, fog = false;
        for (auto& w : now.of(part)) {
            if (want.contains(w)) left += (left.empty() ? "" : " ") + w;
            else gone = true, fog |= static_cast<bool>(fog_of(parts, w));
        }
        if (gone && is(part, "nebula") && (!left.empty() || !fog)) {  // (a mist of several gases, or one that is there for its looks)
            left.empty() ? part.remove_attribute("resources") : part.attribute("resources").set_value(left.c_str());
        } else if (gone) parts.remove_child(part);
        part = next;
    }
    std::set<std::string> there;
    for (auto part : parts.children()) there.merge(now.of(part));
    for (auto part = parts.child("volumetricfog"); part;) {
        const auto next = part.next_sibling("volumetricfog");
        const auto medium = lower(part.attribute("medium").value());
        if (*field_for(medium) && !want.contains(medium)) parts.remove_child(part);
        part = next;
    }
    for (auto& w : want) {
        if (there.contains(w)) continue;
        const bool again = held.contains(w);
        const auto source = again ? original : definition(root, field_for(w));
        // as dense as in the field it comes from; a wide one stays as thin as it is
        const double density = def.attribute("density").as_double(1), scale = again || radius > kLargestField || density <= 0 ? 1 : source.attribute("density").as_double(1) / density;
        auto take = [&](const pugi::xml_node& part) {
            auto c = parts.append_copy(part);
            if (auto f = c.attribute("densityfactor"); f && scale != 1) f.set_value(std::format("{:.4g}", f.as_double() * scale).c_str());
            return c;
        };
        bool found = false;
        for (auto part : source.child("fields").children()) {
            if (!now.of(part).contains(w)) continue;
            found = true;
            auto c = take(part);
            if (!c.attribute("resources")) continue;
            c.attribute("resources").set_value(w.c_str());
            // the same mist may still be there without its gas
            auto bare = parts.append_copy(c);
            bare.remove_attribute("resources");
            for (auto o : parts.children("nebula"))
                if (o != bare && o != c && xml_equal(o, bare)) {
                    o.append_attribute("resources").set_value(w.c_str());
                    parts.remove_child(c);
                    break;
                }
            parts.remove_child(bare);
        }
        if (!found) throw Error("no field of the game holds " + w);
        if (const auto fog = fog_of(source.child("fields"), w); fog && !parts.child("volumetricfog")) take(fog);
    }
    auto boundary = boundary_of(def);
    if (bent && as_it_was) {
        const auto shape = shape_of(def);
        def.insert_copy_before(shape_of(original), shape);
        def.remove_child(shape);
        boundary = boundary_of(def);
    } else if (bent) {
        std::vector<pugi::xml_node> there_now;
        for (auto s : boundary.children("splineposition")) there_now.push_back(s);
        auto fresh = boundary.parent().insert_child_before("boundary", boundary);
        fresh.append_attribute("class").set_value(way.empty() ? "cylinder" : "splinetube");
        auto size = fresh.append_child("size");
        size.append_attribute("r").set_value(number(radius).c_str());
        if (way.empty()) size.append_attribute("linear").set_value("5000");  // (as thick as the game's ready fields)
        for (auto& w : way) {
            const auto local = turn.apply(w, true);
            // a point that stays keeps its own way of writing: nothing of it is patched
            if (auto s = std::find_if(there_now.begin(), there_now.end(), [&](const pugi::xml_node& n) { return alike(point_of(n), local); }); s != there_now.end()) {
                fresh.append_copy(*s);
                continue;
            }
            auto s = fresh.append_child("splineposition");
            const double far = std::max(1e-9, length({local.tx, local.ty, local.tz}));
            for (auto [key, value, digits] : {std::tuple{"x", local.x, 1}, {"y", local.y, 1}, {"z", local.z, 1}, {"tx", local.tx / far, 6}, {"ty", local.ty / far, 6}, {"tz", local.tz / far, 6}, {"inlength", local.before, 1}, {"outlength", local.after, 1}})
                s.append_attribute(key).set_value(std::format("{:.{}f}", value + 0.0, digits).c_str());
        }
        boundary.parent().remove_child(boundary);
        boundary = fresh;
        // a belt thins out along and across; a ball only has the one
        auto falloff = def.child("falloff") ? def.child("falloff") : def.insert_child_after("falloff", shape_of(def));
        for (auto [name, steps] : {std::pair{"radial", "0 1 0.5 0.9 0.9 0.4 1 0"}, {"lateral", "0 0 0.1 1 0.9 1 1 0"}}) {
            if (falloff.child(name)) continue;
            auto list = falloff.prepend_child(name);
            std::istringstream in(steps);
            for (std::string at, value; in >> at >> value;) {
                auto step = list.append_child("step");
                step.append_attribute("position").set_value(at.c_str());
                step.append_attribute("value").set_value(value.c_str());
            }
        }
    }
    if (auto r = boundary.child("size").attribute("r"); r && std::abs(r.as_double() - radius) >= 1) r.set_value(number(radius).c_str());
    // two alike are one
    if (!lower(ref.value()).starts_with(own) || used(ref.value()) > 1) return;
    for (auto o : root.children("region")) {
        if (o == def || !lower(o.attribute("name").value()).starts_with(own)) continue;
        auto twin = root.append_copy(def);
        twin.attribute("name").set_value(o.attribute("name").value());
        const bool alike = xml_equal(o, twin);
        root.remove_child(twin);
        if (!alike) continue;
        ref.set_value(o.attribute("name").value());
        root.remove_child(def);
        return;
    }
}
// the versions no field uses any more
void drop_field_kinds(Editor& e, const EntityStore& store) {
    if (!store.exists(kRegionsFile)) return;
    const std::string own = e.mark() + "_fieldkind";
    const auto edited = e.files.find(kRegionsFile);
    const auto saved = store.document(kRegionsFile);
    std::vector<std::string> kinds;
    for (auto r : (edited != e.files.end() && edited->second ? edited->second->document_element() : saved->document_element()).children("region"))
        if (const auto name = lower(r.attribute("name").value()); name.starts_with(own)) kinds.push_back(name);
    if (kinds.empty()) return;
    const auto uses = region_uses(e, store);
    for (auto& name : kinds)
        if (!uses.contains(name)) {
            auto root = e.root(kRegionsFile);
            root.remove_child(named(root, "region", "name", name));
        }
}

}  // namespace

namespace {
// what a station's design is chosen by: the first of "[shipyard]"; empty where it is one certain station
std::string kind_of_design(const pugi::xml_node& station) {
    std::string tags = station.child("station").child("select").attribute("tags").value();
    std::erase_if(tags, [](char c) { return c == '[' || c == ']' || c == ' '; });
    const bool plain = !station.child("station").attribute("macro") && !station.child("station").attribute("constructionplan");
    return plain && station.attribute("owner") ? tags.substr(0, tags.find(',')) : std::string();
}
}  // namespace

namespace {
bool is_special(std::string_view model) { return !model.empty() && lower(model) != kGate && !lower(model).starts_with(kAccelerators); }
}  // namespace

const std::vector<GateModel>& gate_models() {
    static const std::vector<GateModel> models = {
        {kGate, L("Jump gate"), false},
        {"props_gates_anc_gate_anim_macro", L("Jump gate, animated"), false},
        {"props_ter_gate_01_macro", L("Terran gate"), false},
        {kAccelerator, L("Accelerator, first design"), true},
        {"props_gates_orb_accelerator_02_macro", L("Accelerator, second design"), true},
        {"props_ter_accelerator_01_macro", L("Terran accelerator"), true},
    };
    return models;
}

const std::vector<HighwayModel>& highway_models() {
    static const std::vector<HighwayModel> models = {
        {"adsign_gen_signholder_02_macro", L("Ring"), "sign"},
        {"adsign_gen_signholder_01_macro", L("Mast"), "sign"},
        {"he_gen_localhighway_entrance_01_macro", L("Highway entrance, first design"), "entry"},
        {"he_gen_localhighway_entrance_02_macro", L("Highway entrance, second design"), "entry"},
        {"he_gen_localhighway_entrance_03_macro", L("Highway entrance, third design"), "entry"},
        {"he_gen_superhighway_entrance_01_macro", L("Superhighway entrance"), "entry"},
        {"he_gen_localhighway_exit_01_macro", L("Highway exit, first design"), "exit"},
        {"he_gen_localhighway_exit_03_macro", L("Highway exit, second design"), "exit"},
        {"he_gen_superhighway_exit_01_macro", L("Superhighway exit"), "exit"},
    };
    return models;
}

namespace {
// those made of 3D models, by the words their ids begin with: `take`(entry's name, the name they were given, macro)
void each_own_model(const EntityStore& store, int lang, std::initializer_list<const char*> words, const std::function<void(const std::string&, const std::string&, pugi::xml_node)>& take) {
    for (auto& e : store.index().macros.entries()) {
        const std::string name = lower(e.name);
        if (e.wildcard || !e.exists || std::none_of(words.begin(), words.end(), [&](auto w) { return name.starts_with(w); })) continue;
        const auto doc = store.document(e.path);
        const auto m = doc->document_element().find_child([&](pugi::xml_node n) { return same(n.attribute("name").value(), name); });
        const std::string label = store.readable(m.child("properties").child("identification").attribute("name").value(), lang);
        take(e.name, label.empty() ? e.name : label, m);
    }
}
}  // namespace

std::vector<GateModel> own_gate_models(const EntityStore& store, int lang) {
    std::vector<GateModel> out;
    each_own_model(store, lang, {"gate_own_", "accelerator_own_"}, [&](auto& name, auto& label, auto m) {
        if (std::string_view(m.attribute("class").value()) == "gate") out.push_back({name, label, m.child("properties").child("gate").attribute("accelerator").as_bool()});
    });
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return std::tie(a.label, a.macro) < std::tie(b.label, b.macro); });
    return out;
}
std::vector<HighwayModel> own_highway_models(const EntityStore& store, int lang) {
    std::vector<HighwayModel> out;
    each_own_model(store, lang, {"highwaysign_own_", "highwayentry_own_", "highwayexit_own_"}, [&](auto& name, auto& label, auto m) {
        const std::string_view cls = m.attribute("class").value();
        const char* part = cls == "adsignobject" ? "sign" : cls == "highwayentrygate" ? "entry" : cls == "highwayexitgate" ? "exit" : "";
        if (*part) out.push_back({name, label, part});
    });
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return std::tie(a.label, a.macro) < std::tie(b.label, b.macro); });
    return out;
}

SectorPlan sector_plan(const EntityStore& store, std::string_view sector, int lang) {
    Editor e(store, true);
    const Fields fields(store);
    const auto t = sector_template(e, sector);
    const auto at = e.find_sector(sector);
    const auto middle = position_of(t.sectors.front());
    SectorPlan out;
    out.reach = reach_of(e, t);
    out.cluster = t.cluster;
    const auto defaults = store.document(kDefaultsFile);
    const auto of_cluster = named(defaults->document_element(), "dataset", "macro", t.cluster).child("properties");
    out.cluster_name = store.readable(of_cluster.child("identification").attribute("name").value(), lang);
    for (auto p : of_cluster.child("system").child("planets").children("planet"))
        if (const std::string part = p.attribute("part").value(); !part.empty()) out.planets.emplace_back(part, store.readable(p.attribute("name").value(), lang));
    std::map<std::string, pugi::xml_node> boundaries;
    std::shared_ptr<const pugi::xml_document> regions;
    if (store.exists(kRegionsFile)) {
        regions = store.document(kRegionsFile);
        for (auto r : regions->document_element().children("region")) boundaries.emplace(lower(r.attribute("name").value()), boundary_of(r));
    }
    auto wares = [&](const std::string& region) {
        auto& w = fields.in(region);
        return std::vector<std::string>(w.begin(), w.end());
    };
    auto field = [&](const pugi::xml_node& r, bool own) {
        const std::string region = region_of(r), name = r.attribute("name").value();
        const auto p = position_of(r);
        SectorPlan::Field f{name, region, wares(region), p.x - middle.x, r.child("offset").child("position").attribute("y").as_double(), p.z - middle.z, 0, {}, own};
        if (auto b = boundaries.find(lower(region)); b != boundaries.end()) {
            f.radius = extent(b->second);
            f.round = has_radius(b->second);
            f.way = way_of(b->second, Turn(r));
        }
        return f;
    };
    const auto first = regions_before(e, store, t);
    const auto regions_first = store.document(kRegionsFile, false);
    std::set<std::string> there;
    for (auto r : regions_of(e, t)) {
        const std::string name = lower(r.attribute("name").value());
        const bool own = own_region_place(e, t, r);
        if (!placeable(fields, r, own)) continue;
        there.insert(name);
        out.automatic |= name.starts_with(e.mark() + "_field");
        out.fields.push_back(field(r, own));
        if (const auto b = first.find(name); !own && b != first.end()) {
            auto& f = out.fields.back();
            const auto p = position_of(b->second);
            f.was_x = p.x - middle.x, f.was_y = height_of(b->second), f.was_z = p.z - middle.z;
            f.moved = apart({f.x, f.z}, f.y, {f.was_x, f.was_z}, f.was_y);
            const auto shape = boundary_of(named(regions_first->document_element(), "region", "name", region_of(b->second)));
            f.was_way = way_of(shape, Turn(b->second)), f.was_radius = extent(shape);
            f.bent = shape && (!alike(f.was_way, f.way) || std::abs(f.was_radius - f.radius) >= 1);
        }
    }
    for (auto& [name, r] : first)
        if (!there.contains(name) && placeable(fields, r, false)) out.gone.push_back(field(r, false));
    out.everywhere = wares("globalregion_" + t.sector);
    for (auto name : kReadyFields)
        if (auto b = boundaries.find(name); b != boundaries.end() && !fields.in(name).empty()) out.ready.push_back({name, wares(name), extent(b->second)});

    // the zones: what stands in them is placed from their middle
    std::map<std::string, Point> zones;
    const auto connections = e.look(t.sector).child("connections");
    // where the gate `name` of this sector leads: the other end of a connection of the galaxy
    const auto galaxy = store.document(kGalaxyFile);
    const auto joined = galaxy->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections");
    auto title = [&](const std::string& macro) {
        const auto d = store.document(kDefaultsFile);
        return store.readable(named(d->document_element(), "dataset", "macro", macro).child("properties").child("identification").attribute("name").value(), lang);
    };
    struct Way { std::string name, link, to; };
    auto leads_to = [&](const std::string& zone, const std::string& gate) -> Way {
        for (auto c : joined.children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "destination") continue;
            const auto a = path_names(c.attribute("path").value()), b = path_names(c.child("macro").attribute("path").value());
            auto here = [&](const std::vector<std::string>& p) { return p.size() >= 4 && same(p[1], at.sector_connection) && same(p[2], zone) && same(p.back(), gate); };
            const auto& there = here(a) ? b : a;
            if ((!here(a) && !here(b)) || there.size() < 2) continue;
            const std::string cluster = named(joined, "connection", "name", there[0]).child("macro").attribute("ref").value();
            const std::string sector_there = named(e.look(cluster).child("connections"), "connection", "name", there[1]).child("macro").attribute("ref").value();
            return {title(sector_there), c.attribute("name").value(), sector_there};
        }
        return {};
    };
    // the same without the project
    std::vector<std::shared_ptr<const pugi::xml_document>> held;
    auto before = [&](const std::string& macro) {
        const auto file = e.file_of(macro);
        if (file.empty() || store.project().empty() || store.own_file(file)) return pugi::xml_node();
        held.push_back(store.document(file, false));
        return named(held.back()->document_element(), "macro", "name", macro).child("connections");
    };
    const auto connections_before = before(t.sector);
    auto was = [](SectorPlan::Spot& s, Point p, double height) {
        s.was_x = p.x, s.was_y = height, s.was_z = p.z, s.moved = apart({s.x, s.z}, s.y, p, height);
    };
    for (auto z : connections.children("connection")) {
        if (std::string_view(z.attribute("ref").value()) != "zones") continue;
        const std::string macro = z.child("macro").attribute("ref").value();
        const auto p = position_of(z);
        zones[lower(macro)] = p;
        for (auto g : e.look(macro).child("connections").children("connection"))
            if (std::string_view(g.attribute("ref").value()) == "gates") {
                const std::string name = g.attribute("name").value(), zone = z.attribute("name").value();
                const auto way = leads_to(zone, name);
                SectorPlan::Spot s{"gate", zone + "/" + name, way.name, {}, p.x + position_of(g).x, height_of(z) + height_of(g), p.z + position_of(g).z, way.link};
                s.to = way.to;
                s.model = g.child("macro").attribute("ref").value();
                s.chosen = is_special(s.model) || e.chosen_gate(macro, name);
                // what stands there, not what should: a mod may have done it otherwise
                if (const std::string object = g.child("macro").attribute("ref").value(); !object.empty()) s.accelerator = e.look(object).child("properties").child("gate").attribute("accelerator").as_bool();
                const auto z_before = named(connections_before, "connection", "name", zone), g_before = named(before(macro), "connection", "name", name);
                s.own = !store.project().empty() && !(z_before && g_before);
                s.yaw = yaw_of(z, g);
                if (z_before && g_before) {
                    was(s, {position_of(z_before).x + position_of(g_before).x, position_of(z_before).z + position_of(g_before).z}, height_of(z_before) + height_of(g_before));
                    if (const double then = yaw_of(z_before, g_before); std::abs(turned_by(then, s.yaw)) >= 0.05) s.was_yaw = then;
                }
                out.spots.push_back(std::move(s));
            }
    }
    const auto cluster = e.look(t.cluster).child("connections");
    for (auto& m : gate_models())
        if (const auto known = store.index().macros.resolve(m.macro); known && known->exists) out.models.push_back(m);
    for (auto& m : own_gate_models(store, lang)) out.models.push_back(std::move(m));
    // where a new gate can lead, and where it is an accelerator
    const int system = e.system_of(t.cluster);
    for (auto c : joined.children("connection")) {
        const std::string macro = c.child("macro").attribute("ref").value();
        const bool here = same(macro, t.cluster);
        if (std::string_view(c.attribute("ref").value()) != "clusters" || (!here && (!system || e.system_of(macro) != system))) continue;
        for (auto s : e.look(macro).child("connections").children("connection"))
            if (std::string_view(s.attribute("ref").value()) == "sectors") {
                (here ? out.beside : out.in_system).push_back(s.child("macro").attribute("ref").value());
                if (here) out.beside_at.emplace_back(position_of(s).x, position_of(s).z);
            }
    }
    for (auto h : cluster.children("connection")) {
        if (std::string_view(h.attribute("ref").value()) != "sechighways") continue;
        const auto ends = Editor::highway_ends(h);
        for (auto end : h.child("macro").child("connections").children("connection")) {
            const auto names = path_names(end.child("macro").attribute("path").value());
            if (names.size() < 2 || !same(names[0], at.sector_connection)) continue;
            const std::string zone = names[1];
            // (Turquoise Sea has each direction twice, at the same ends)
            if (std::any_of(out.spots.begin(), out.spots.end(), [&](auto& s) { return s.kind == "highway" && same(s.id, zone); })) continue;
            const auto z = named(connections, "connection", "name", zone);
            const auto p = position_of(z);
            SectorPlan::Spot s{"highway", zone, {}, {}, p.x, height_of(z), p.z, h.attribute("name").value()};
            for (auto& [there, other] : ends)
                if (!same(there, names[0])) s.to = named(cluster, "connection", "name", there).child("macro").attribute("ref").value();
            s.name = title(s.to);
            s.away = std::string_view(end.attribute("ref").value()) == "entrypoint";
            const auto z_before = named(connections_before, "connection", "name", zone);
            s.own = !store.project().empty() && !z_before;
            if (z_before) was(s, position_of(z_before), height_of(z_before));
            out.spots.push_back(std::move(s));
        }
    }
    zones[lower(t.sector)] = {};
    std::set<std::pair<std::string, std::string>> known;
    if (store.exists(kGodFile)) {
        const auto god_before = store.document(kGodFile, false);
        for (auto list : store.document(kGodFile)->document_element().children("stations"))
            for (auto s : list.children("station")) {
                const auto zone = zones.find(lower(s.child("location").attribute("macro").value()));
                const auto p = s.child("position");
                // (a game start's own is not there in every game)
                if (s.child("quotas").find_child([](auto q) { return !q.attribute("gamestart").empty(); })) continue;
                const std::string id = s.attribute("id").value(), owner = s.attribute("owner").value(), type = kind_of_design(s);
                if (!type.empty() && known.emplace(owner, type).second) out.designs.push_back({id, owner, type});
                if (zone == zones.end()) continue;
                if (!p) {
                    ++out.loose;
                    continue;
                }
                SectorPlan::Spot spot{"station", id, s.attribute("type").value(), owner, zone->second.x + p.attribute("x").as_double(), p.attribute("y").as_double(), zone->second.z + p.attribute("z").as_double()};
                const auto first = named(god_before->document_element().child(list.name()), "station", "id", id);
                spot.own = !store.project().empty() && !first;
                if (const auto q = first.child("position"); q && same(first.child("location").attribute("macro").value(), s.child("location").attribute("macro").value()))
                    was(spot, {zone->second.x + q.attribute("x").as_double(), zone->second.z + q.attribute("z").as_double()}, q.attribute("y").as_double());
                out.spots.push_back(std::move(spot));
            }
    }
    const auto box = named(store.document(kDefaultsFile)->document_element(), "dataset", "macro", sector).child("properties").child("resourcebounds");
    out.x = box.child("center").attribute("x").as_double(), out.z = box.child("center").attribute("z").as_double();
    out.wide = box.child("max").attribute("x").as_double(), out.deep = box.child("max").attribute("z").as_double();
    return out;
}

void smooth_way(std::vector<WayPoint>& way) {
    const auto n = way.size();
    auto aim = [](WayPoint& p, const Vec& to) {
        const double far = length(to);
        if (far > 0) p.tx = to[0] / far, p.ty = to[1] / far, p.tz = to[2] / far;
        return far;
    };
    for (std::size_t i = 1; i + 1 < n; ++i) {
        const auto &a = way[i - 1], &b = way[i + 1];
        way[i].before = way[i].after = aim(way[i], {b.x - a.x, b.y - a.y, b.z - a.z}) / 6;
    }
    if (n < 2) return;
    // the ends look at their neighbour's handle
    auto end = [&](WayPoint& p, const WayPoint& next, double handle, double sign) {
        const double far = aim(p, {sign * (next.x + next.tx * handle - p.x), sign * (next.y + next.ty * handle - p.y), sign * (next.z + next.tz * handle - p.z)});
        return far / (n == 2 ? 3 : 2);
    };
    const auto first = way.front(), last = way.back();
    way.front().after = end(way.front(), n == 2 ? last : way[1], n == 2 ? 0 : -way[1].before, 1);
    way.back().before = end(way.back(), n == 2 ? first : way[n - 2], n == 2 ? 0 : way[n - 2].after, -1);
    way.front().before = way.back().after = 0;
}

EditedFiles arrange_fields(const EntityStore& store, std::string_view sector, const std::vector<FieldPlace>& places, EditedFiles start) {
    Editor e(store);
    const auto t = sector_template(e, sector);
    const auto middle = position_of(t.sectors.front());
    const double reach = reach_of(e, t);
    if (std::count_if(places.begin(), places.end(), [](auto& p) { return p.id.empty(); }) > static_cast<long>(kMostPlaced)) throw Error("more than " + std::to_string(kMostPlaced) + " fields in a sector");
    const Fields fields(store);
    const auto first = regions_before(e, store, t);
    std::map<std::string, Point> there;
    std::set<std::string> wanted;
    std::map<std::string, double> heights;
    for (auto r : regions_of(e, t))
        if (placeable(fields, r, own_region_place(e, t, r))) {
            const auto name = lower(r.attribute("name").value());
            there[name] = {position_of(r).x - middle.x, position_of(r).z - middle.z}, heights[name] = height_of(r);
        }
    auto back = [&](const std::string& name) { return !there.contains(name) && first.contains(name) && placeable(fields, first.at(name), false); };
    const auto kind = find_entity_kind("region");
    for (auto& p : places) {
        const auto name = lower(p.id);
        // (the game's own may lie farther out, and stay there)
        const auto old = there.find(name);
        const bool stays = (old != there.end() && !apart({p.x, p.z}, p.y, old->second, heights[name])) || (!p.id.empty() && back(name));
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || (!stays && (std::abs(p.y) > kReach || std::hypot(p.x, p.z) > reach)))
            throw MessageError({L("A field lies too far from the middle: at most %1 km."), {std::to_string(static_cast<int>(reach / 1000))}});
        if (p.id.empty() ? !store.read(*kind, p.region, kEnglish) : ((old == there.end() && !back(name)) || !wanted.insert(name).second))
            throw Error("no field in this sector: " + (p.id.empty() ? p.region : p.id));
    }
    e.files = std::move(start);
    auto list = e.macro(t.cluster).child("connections");
    for (auto& [name, at] : there)
        if (!wanted.contains(name)) list.remove_child(named(list, "connection", "name", name));
    auto free_name = [&] {
        int k = 1;
        while (named(list, "connection", "name", e.mark() + "_region" + std::to_string(k))) ++k;
        return e.mark() + "_region" + std::to_string(k);
    };
    for (auto& p : places) {
        const Point at{middle.x + p.x, middle.z + p.z};
        if (p.id.empty()) {
            e.place_region(list, free_name(), at, p.region, p.y);
            fill_field(e, store, list.last_child(), p, {});
            continue;
        }
        auto c = named(list, "connection", "name", p.id);
        if (!c && back(lower(p.id))) {  // where it stood among the others, so that nothing is left to patch
            const auto from = first.at(lower(p.id));
            pugi::xml_node before;
            for (auto s = from.previous_sibling("connection"); s && !before; s = s.previous_sibling("connection")) before = named(list, "connection", "name", s.attribute("name").value());
            c = before ? list.insert_copy_after(from, before) : list.prepend_copy(from);
            fill_field(e, store, c, p, from);
            continue;
        }
        if (!c) continue;  // (`start` took it out with its ware)
        if (const auto old = there.find(lower(p.id)); old == there.end() || apart({p.x, p.z}, p.y, old->second, heights[lower(p.id)])) {
            const auto from = first.find(lower(p.id));
            if (from != first.end() && !apart(at, p.y, position_of(from->second), height_of(from->second))) {  // back: also without an offset, if it had none
                c.remove_child("offset");
                if (auto o = from->second.child("offset")) c.prepend_copy(o);
            } else move_to(c, at, p.y);
        }
        const auto from = first.find(lower(p.id));
        fill_field(e, store, c, p, from == first.end() ? pugi::xml_node() : from->second);
        if (lower(p.id).starts_with(e.mark() + "_field")) {  // by hand from now on
            const auto name = free_name();
            c.attribute("name").set_value(name.c_str());
            if (auto m = c.child("macro").attribute("name")) m.set_value((name + "_macro").c_str());
        }
    }
    drop_field_kinds(e, store);
    return std::move(e.files);
}

namespace {
void lead_gate(const EntityStore& store, Editor& e, const SectorPlace& here, const SectorPlan::Spot& gate, const SectorPlace& to);
// the object of the gate at the end of a path; empty: automatic, what the star systems ask for comes from fit_gate then
void look_gate(Editor& e, const std::vector<std::string>& path, const std::string& to) {
    const auto zone = e.zone_at(path);
    if (!e.gate_at(zone, path[3])) throw Error("no gate at the end of its path: " + path[3]);
    const auto now = lower(e.gate_at(zone, path[3]).child("macro").attribute("ref").value());
    e.choose_gate(zone, path[3], !to.empty());
    if (const std::string next = !to.empty() ? to : is_special(now) ? kGate : now; !same(next, now)) named(e.macro(zone).child("connections"), "connection", "name", path[3]).child("macro").attribute("ref").set_value(next.c_str());
}
void fit_gate(const EntityStore& store, Editor& e, const std::vector<std::string>& path);
}  // namespace

// --- superhighways ---------------------------------------------------------------------------------------------------------
// Between the sectors of a cluster (docs/MAP.md "Superhighways"): each direction is a macro of its own with a curve, and ends in a zone of the
// sector at each side. Here both directions are one way
namespace {
void put_in_order(pugi::xml_node parent, const pugi::xml_node& old, const char* id);
constexpr double kWayDistance = 200'000, kLane = 5'000;  // of the ends from the sector's middle; of each direction from the middle of both (the game: 10 km apart)
constexpr double kFarthest = 2e9;                        // metres from the cluster's middle (the game's longest: 268 000 km)

struct Lane {
    struct End {
        std::string sector, zone, sector_macro, zone_macro;  // sector, zone: their connections
        Vec at{};                                            // in the cluster
    };
    std::string connection, macro;
    End from, to;
    std::vector<WayPoint> way;  // in the cluster
};
Vec place_of(const pugi::xml_node& connection) { return {position_of(connection).x, height_of(connection), position_of(connection).z}; }
Vec plus(const Vec& a, const Vec& b, double times = 1) { return {a[0] + times * b[0], a[1] + times * b[1], a[2] + times * b[2]}; }
double between(const Vec& a, const Vec& b) { return length(plus(a, b, -1)); }
Vec at_of(const WayPoint& p) { return {p.x, p.y, p.z}; }

std::vector<WayPoint> straight_way(const Vec& a, const Vec& b) {  // five points, as the game's have
    std::vector<WayPoint> way(5);
    for (int i = 0; i < 5; ++i) {
        const auto p = plus(a, plus(b, a, -1), i / 4.0);
        way[i].x = p[0], way[i].y = p[1], way[i].z = p[2];
    }
    smooth_way(way);
    return way;
}
bool is_straight(const std::vector<WayPoint>& way) {
    if (way.size() < 3) return true;
    const auto a = at_of(way.front()), d = plus(at_of(way.back()), a, -1);
    const double far = length(d);
    if (far < 1) return false;
    return std::all_of(way.begin(), way.end(), [&](const WayPoint& p) {
        const auto v = plus(at_of(p), a, -1);
        const double along = (v[0] * d[0] + v[1] * d[1] + v[2] * d[2]) / (far * far);
        // (the game's bend by 0.08 % of their length at most)
        return length(plus(v, d, -along)) < 0.002 * far;
    });
}
std::vector<WayPoint> turned_round(std::vector<WayPoint> way) {
    std::reverse(way.begin(), way.end());
    for (auto& p : way) p.tx = -p.tx, p.ty = -p.ty, p.tz = -p.tz, std::swap(p.before, p.after);
    return way;
}

// all directions of a cluster; `look`: a macro by its name
template <class Look>
std::vector<Lane> lanes_of(Look look, const std::string& cluster) {
    std::vector<Lane> out;
    const auto list = look(cluster).child("connections");
    for (auto c : list.children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "sechighways") continue;
        Lane l;
        l.connection = c.attribute("name").value(), l.macro = c.child("macro").attribute("ref").value();
        for (auto e : c.child("macro").child("connections").children("connection")) {
            const auto names = path_names(e.child("macro").attribute("path").value());
            if (names.size() < 2) continue;
            auto& end = std::string_view(e.attribute("ref").value()) == "entrypoint" ? l.from : l.to;
            const auto sector = named(list, "connection", "name", names[0]);
            end.sector = names[0], end.zone = names[1], end.sector_macro = sector.child("macro").attribute("ref").value();
            const auto zone = named(look(end.sector_macro).child("connections"), "connection", "name", names[1]);
            end.zone_macro = zone.child("macro").attribute("ref").value();
            end.at = plus(place_of(sector), place_of(zone));
        }
        if (l.from.sector_macro.empty() || l.to.sector_macro.empty()) continue;
        const auto off = place_of(c);
        for (auto s : look(l.macro).child("properties").child("boundaries").child("boundary").children("splineposition")) {
            auto n = [&](const char* key) { return s.attribute(key).as_double(); };
            l.way.push_back({n("x") + off[0], n("y") + off[1], n("z") + off[2], n("tx"), n("ty"), n("tz"), n("inlength"), n("outlength")});
        }
        if (l.way.size() < 2) l.way = straight_way(l.from.at, l.to.at);
        out.push_back(std::move(l));
    }
    return out;
}

// both directions between two sectors: the first in the file gives its name; a mod may have several of each
struct WholeWay {
    std::vector<Lane> lanes;
    const Lane& first() const { return lanes.front(); }
    const Lane* back() const {
        for (auto& l : lanes)
            if (same(l.from.sector, first().to.sector)) return &l;
        return nullptr;
    }
    Vec middle(bool end) const {  // of both ends in the first sector, or in the second
        const auto& a = end ? first().to.at : first().from.at;
        const auto b = back();
        return b ? plus(a, plus(end ? b->from.at : b->to.at, a, -1), 0.5) : a;
    }
    std::vector<WayPoint> way() const {
        auto out = first().way;
        const auto b = back() ? turned_round(back()->way) : out;
        if (b.size() == out.size())
            for (std::size_t i = 0; i < out.size(); ++i) out[i].x = (out[i].x + b[i].x) / 2, out[i].y = (out[i].y + b[i].y) / 2, out[i].z = (out[i].z + b[i].z) / 2;
        for (bool end : {false, true}) {
            auto& p = end ? out.back() : out.front();
            const auto m = middle(end);
            p.x = m[0], p.y = m[1], p.z = m[2];
        }
        return out;
    }
};
std::vector<WholeWay> pairs_of(std::vector<Lane> lanes) {
    std::vector<WholeWay> out;
    for (auto& l : lanes) {
        const auto it = std::find_if(out.begin(), out.end(), [&](const WholeWay& w) {
            const auto& f = w.first();
            return (same(f.from.sector, l.from.sector) && same(f.to.sector, l.to.sector)) || (same(f.from.sector, l.to.sector) && same(f.to.sector, l.from.sector));
        });
        if (it == out.end()) out.push_back({{std::move(l)}});
        else it->lanes.push_back(std::move(l));
    }
    return out;
}

class Highways {
public:
    Highways(Editor& e, std::string cluster) : e_(e), cluster_(std::move(cluster)) {}

    std::vector<WholeWay> all() { return pairs_of(lanes_of([&](const std::string& m) { return e_.look(m); }, cluster_)); }
    WholeWay joining(const std::string& a, const std::string& b) {  // by the sectors' connections; none: no lanes
        for (auto& w : all())
            if ((same(w.first().from.sector, a) && same(w.first().to.sector, b)) || (same(w.first().from.sector, b) && same(w.first().to.sector, a))) return w;
        return {};
    }

    // `at`: the middle between both ends in `a`, from that sector's middle
    std::string add(const SectorPlace& a, const SectorPlace& b, const Vec* at = nullptr) {
        check(a, b);
        const auto name = free_name();
        const auto [leave, arrive] = ends(a, b, name + "a", at);
        const auto [back, reach] = ends(b, a, name + "b", nullptr);
        lane(name + "a", leave, reach);
        lane(name + "b", back, arrive);
        return name + "a";
    }

    void remove(const WholeWay& w) {
        for (auto& l : w.lanes) {
            for (auto end : {&l.from, &l.to}) drop_zone(*end);
            auto list = e_.macro(cluster_).child("connections");
            const auto c = named(list, "connection", "name", l.connection);
            e_.drop_highway("sechighways", c);
            list.remove_child(c);
        }
    }

    // the end in `stays` as it is, the other one in another sector
    void lead_to(const WholeWay& w, const SectorPlace& stays, const SectorPlace& to) {
        check(stays, to);
        const auto [back, reach] = ends(to, stays, free_name() + "b", nullptr);
        bool used_back = false, used_reach = false;  // (a direction there twice leads there twice)
        for (auto& l : w.lanes) {
            const bool leaves = same(l.from.sector, stays.sector_connection);
            (leaves ? used_reach : used_back) = true;
            const auto& end = leaves ? reach : back;
            auto c = named(e_.macro(cluster_).child("connections"), "connection", "name", l.connection);
            auto m = c.child("macro").child("connections").find_child_by_attribute("connection", "ref", leaves ? "exitpoint" : "entrypoint").child("macro");
            m.attribute("ref").set_value(end.zone_macro.c_str());
            m.attribute("path").set_value(("../../" + end.sector + "/" + end.zone).c_str());
            drop_zone(leaves ? l.to : l.from);
            course(l, leaves ? straight_way(l.from.at, reach.at) : straight_way(back.at, l.to.at));
        }
        if (!used_back) drop_zone(back);
        if (!used_reach) drop_zone(reach);
    }

    // after an end was moved: a straight one stays straight, a bent one follows, the less the farther
    void follow(const Lane& l, const Vec& from, const Vec& to) {
        if (between(from, l.from.at) < 1 && between(to, l.to.at) < 1) return;
        if (is_straight(l.way)) return course(l, straight_way(from, to));
        auto way = l.way;
        const auto a = plus(from, l.from.at, -1), b = plus(to, l.to.at, -1);
        for (std::size_t i = 0; i < way.size(); ++i) {
            const double t = static_cast<double>(i) / static_cast<double>(way.size() - 1);
            for (auto& [by, part] : {std::pair{a, 1 - t}, {b, t}}) way[i].x += by[0] * part, way[i].y += by[1] * part, way[i].z += by[2] * part;
        }
        course(l, way);
    }

    // The course of both directions, given by the middle between them; empty: straight. The ends stay where they are
    void bend(const WholeWay& w, const std::vector<WayPoint>& middle) {
        if (middle.size() == 1 || middle.size() > kMostPoints) throw Error("a superhighway has 2 to " + std::to_string(kMostPoints) + " points");
        for (auto& p : middle)
            for (double v : {p.x, p.y, p.z, p.tx, p.ty, p.tz, p.before, p.after})
                if (!std::isfinite(v) || std::abs(v) > kFarthest) throw Error("a point of the superhighway lies too far away");
        for (auto& l : w.lanes) {
            if (middle.empty()) {
                course(l, straight_way(l.from.at, l.to.at));
                continue;
            }
            const bool along = same(l.from.sector, w.first().from.sector);
            auto way = along ? middle : turned_round(middle);
            // beside the middle, as far as its ends are
            auto right = [](const WayPoint& p) {
                const double flat = std::hypot(p.tx, p.tz);
                return flat < 1e-6 ? Vec{} : Vec{p.tz / flat, 0, -p.tx / flat};
            };
            auto aside = [&](const Vec& end, const Vec& mid, const WayPoint& p) {
                const auto o = plus(end, mid, -1), n = right(p);
                return o[0] * n[0] + o[2] * n[2];
            };
            const double first = aside(l.from.at, w.middle(!along), way.front()), last = aside(l.to.at, w.middle(along), way.back());
            for (std::size_t i = 1; i + 1 < way.size(); ++i) {
                const double by = first + (last - first) * static_cast<double>(i) / static_cast<double>(way.size() - 1);
                const auto n = right(way[i]);
                way[i].x += by * n[0], way[i].z += by * n[2];
            }
            for (auto [p, at] : {std::pair{&way.front(), &l.from.at}, {&way.back(), &l.to.at}}) p->x = (*at)[0], p->y = (*at)[1], p->z = (*at)[2];
            course(l, way);
        }
    }

    // an end without a way goes, where the project made it
    void drop_zone(const Lane::End& end) {
        if (end.zone_macro.empty() || !mine(end.zone_macro)) return;
        e_.drop_zone(end.sector_macro, end.zone);
        e_.drop_own_macro("zones", end.zone_macro);
    }

private:
    // (also one made in this very edit)
    bool mine(const std::string& zone) {
        if (e_.own_place(zone)) return true;
        const auto it = e_.files.find(e_.own_path("zones"));
        return it != e_.files.end() && it->second && named(it->second->document_element(), "macro", "name", zone);
    }
    void check(const SectorPlace& a, const SectorPlace& b) {
        if (!same(a.cluster_connection, b.cluster_connection) || same(a.sector_connection, b.sector_connection)) throw MessageError({L("A superhighway joins two sectors of the same cluster."), {}});
        if (!joining(a.sector_connection, b.sector_connection).lanes.empty()) throw MessageError({L("A superhighway joins these two already."), {}});
    }
    std::string free_name() {
        for (int k = 1;; ++k) {
            const auto name = e_.mark() + "_way" + std::to_string(k);
            bool taken = false;
            for (auto end : {"a", "b"}) taken |= !e_.file_of(name + end + "_macro").empty() || named(e_.look(cluster_).child("connections"), "connection", "name", name + end + "_connection") || made_.contains(name);
            if (!taken) return made_.insert(name), name;
        }
    }
    // where ships leave `here` and where they arrive, towards `there`. In the game they mostly leave on the right, seen from the sector's middle
    std::pair<Lane::End, Lane::End> ends(const SectorPlace& here, const SectorPlace& there, const std::string& name, const Vec* at) {
        const auto list = e_.look(cluster_).child("connections");
        const auto mid = place_of(named(list, "connection", "name", here.sector_connection)), other = place_of(named(list, "connection", "name", there.sector_connection));
        const double towards = std::atan2(other[2] - mid[2], other[0] - mid[0]);
        std::vector<Point> taken;
        for (auto z : e_.look(here.sector).child("connections").children("connection"))
            if (std::string_view(z.attribute("ref").value()) == "zones" && e_.look(z.child("macro").attribute("ref").value()).child("connections").first_child()) taken.push_back(position_of(z));
        Vec p{};
        if (at) p = *at;
        else
            for (int step = 0; step < 24; ++step) {
                const double angle = towards + (step % 2 ? 1 : -1) * ((step + 1) / 2) * std::numbers::pi / 12;
                p = {kWayDistance * std::cos(angle), 0, kWayDistance * std::sin(angle)};
                if (std::none_of(taken.begin(), taken.end(), [&](const Point& t) { return std::hypot(t.x - p[0], t.z - p[2]) < 30'000; })) break;
            }
        const Vec right{std::sin(towards), 0, -std::cos(towards)};
        return {zone(here, name + "l", plus(p, right, kLane), mid, p), zone(here, name + "r", plus(p, right, -kLane), mid, p)};
    }
    Lane::End zone(const SectorPlace& here, const std::string& name, const Vec& at, const Vec& sector_at, const Vec& middle) {
        std::string base = here.sector;
        if (lower(base).ends_with("_macro")) base.resize(base.size() - 6);
        std::string zone_name = "Zone_" + name + "_" + base;
        while (e_.look(zone_name + "_macro")) zone_name.insert(zone_name.size() - base.size() - 1, "x");  // (one led elsewhere before)
        auto s = e_.macro(here.sector);
        auto z = e_.zone(s, zone_name, {at[0], at[2]});
        if (at[1] != 0) move_to(named(s.child("connections"), "connection", "name", zone_name + "_connection"), {at[0], at[2]}, at[1]);
        // the zones of the game name a place for it, two on each side of the sector (libraries/component.xml, standardzone)
        const bool east_west = std::abs(middle[0]) > std::abs(middle[2]);
        const int slot = east_west ? (middle[0] > 0 ? (at[2] > middle[2] ? 11 : 12) : (at[2] > middle[2] ? 7 : 8)) : (middle[2] > 0 ? (at[0] < middle[0] ? 5 : 9) : (at[0] < middle[0] ? 6 : 10));
        z.child("connections").append_child("connection").append_attribute("ref").set_value(("SHCon" + std::to_string(slot) + "_gate").c_str());
        return {here.sector_connection, zone_name + "_connection", here.sector, zone_name + "_macro", plus(sector_at, {std::round(at[0]), std::round(at[1]), std::round(at[2])})};
    }
    void lane(const std::string& name, const Lane::End& from, const Lane::End& to) {
        auto c = e_.macro(cluster_).child("connections").append_child("connection");
        c.append_attribute("name").set_value((name + "_connection").c_str());
        c.append_attribute("ref").set_value("sechighways");
        const auto mid = plus(from.at, plus(to.at, from.at, -1), 0.5);
        put_values(c.append_child("offset").append_child("position"), {mid[0], mid[2]}, mid[1]);
        auto m = c.append_child("macro");
        m.append_attribute("ref").set_value((name + "_macro").c_str());
        m.append_attribute("connection").set_value("cluster");
        auto list = m.append_child("connections");
        auto h = e_.own_macro("sechighways", name + "_macro", "highway", "standardsechighway");
        for (auto [ref, end, there] : {std::tuple{"entrypoint", &from, "exitpoint1"}, {"exitpoint", &to, "entrypoint1"}}) {
            auto e = list.append_child("connection");
            e.append_attribute("ref").set_value(ref);
            auto z = e.append_child("macro");
            z.append_attribute("ref").set_value(end->zone_macro.c_str());
            z.append_attribute("path").set_value(("../../" + end->sector + "/" + end->zone).c_str());
            z.append_attribute("connection").set_value(there);
            h.child("connections").append_child("connection").append_attribute("ref").set_value(ref);
        }
        auto p = h.append_child("properties");
        auto b = p.append_child("boundaries").append_child("boundary");
        b.append_attribute("class").set_value("splinetube");
        b.append_child("size").append_attribute("r").set_value("1000");
        auto controls = p.append_child("controls");
        controls.append_child("linear").append_child("time");
        controls.append_child("angular").append_child("roll");
        course({name + "_connection", name + "_macro", from, to, {}}, straight_way(from.at, to.at));
    }
    // writes a direction's curve, from where its connection stands in the cluster
    void course(const Lane& l, const std::vector<WayPoint>& way) {
        const auto off = place_of(named(e_.look(cluster_).child("connections"), "connection", "name", l.connection));
        auto h = e_.macro(l.macro);
        for (auto [ref, at] : {std::pair{"entrypoint", at_of(way.front())}, {"exitpoint", at_of(way.back())}})
            if (auto c = h.child("connections").find_child_by_attribute("connection", "ref", ref)) move_to(c, {at[0] - off[0], at[2] - off[2]}, at[1] - off[1]);
        auto b = h.child("properties").child("boundaries").child("boundary");
        if (!b) throw Error("the superhighway " + l.macro + " has no course");
        std::vector<pugi::xml_node> there;
        for (auto s : b.children("splineposition")) there.push_back(s);
        while (there.size() > way.size()) b.remove_child(there.back()), there.pop_back();
        while (there.size() < way.size()) there.push_back(there.empty() ? b.prepend_child("splineposition") : b.insert_child_after("splineposition", there.back()));
        for (std::size_t i = 0; i < way.size(); ++i) {
            const auto& p = way[i];
            const bool end = !i || i + 1 == way.size();
            // (what is as good as the same stays as it is written)
            auto put = [&](const char* key, double v, bool whole, double fine) {
                auto a = there[i].attribute(key);
                if (a && std::abs(a.as_double() - v) < fine) return;
                if (!a) a = there[i].append_attribute(key);
                a.set_value(whole ? number(v).c_str() : std::format("{:.9g}", v).c_str());
            };
            put("x", p.x - off[0], true, 0.6), put("y", p.y - off[1], true, 0.6), put("z", p.z - off[2], true, 0.6);
            put("tx", p.tx, false, 1e-6), put("ty", p.ty, false, 1e-6), put("tz", p.tz, false, 1e-6);
            put("weight", end ? 0 : 1, true, 0.5);
            put("inlength", p.before, true, 0.6), put("outlength", p.after, true, 0.6);
        }
    }

    Editor& e_;
    std::string cluster_;
    std::set<std::string> made_;
};

// the ways of a cluster without the project; none for one the project made
std::vector<WholeWay> ways_before(const EntityStore& store, Editor& e, const std::string& cluster) {
    std::vector<std::shared_ptr<const pugi::xml_document>> held;
    return pairs_of(lanes_of([&](const std::string& macro) {
        const auto file = e.file_of(macro);
        if (file.empty() || (!store.project().empty() && store.own_file(file))) return pugi::xml_node();
        held.push_back(store.document(file, false));
        return named(held.back()->document_element(), "macro", "name", macro);
    }, cluster));
}
bool same_way(const WholeWay& a, const WholeWay& b) {
    return a.lanes.size() == b.lanes.size() && std::equal(a.lanes.begin(), a.lanes.end(), b.lanes.begin(), [](const Lane& x, const Lane& y) {
        auto end = [](const Lane::End& p, const Lane::End& q) { return same(p.sector, q.sector) && same(p.zone, q.zone) && between(p.at, q.at) < 1; };
        return same(x.connection, y.connection) && end(x.from, y.from) && end(x.to, y.to) && alike(x.way, y.way);
    });
}
// those of `a` that are not the same in `b`
std::vector<WholeWay> other_ways(const std::vector<WholeWay>& a, const std::vector<WholeWay>& b) {
    std::vector<WholeWay> out;
    std::copy_if(a.begin(), a.end(), std::back_inserter(out), [&](const WholeWay& w) { return std::none_of(b.begin(), b.end(), [&](const WholeWay& o) { return same_way(w, o); }); });
    return out;
}
SectorPlace place_in(Editor& e, const std::string& cluster, std::string_view sector) {
    const auto p = e.find_sector(sector);
    if (!same(p.cluster, cluster)) throw MessageError({L("A superhighway joins two sectors of the same cluster."), {}});
    return p;
}
}  // namespace

ClusterPlan cluster_plan(const EntityStore& store, std::string_view cluster, int lang) {
    Editor e(store, true);
    ClusterPlan out;
    const auto m = e.look(cluster);
    if (!m || std::string_view(m.attribute("class").value()) != "cluster") throw Error("no cluster " + std::string(cluster));
    out.cluster = m.attribute("name").value();
    const auto defaults = store.document(kDefaultsFile);
    std::map<std::string, std::string> names;
    for (auto c : m.child("connections").children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "sectors") continue;
        const std::string sector = c.child("macro").attribute("ref").value();
        const auto name = store.readable(named(defaults->document_element(), "dataset", "macro", sector).child("properties").child("identification").attribute("name").value(), lang);
        const auto at = place_of(c);
        out.sectors.push_back({sector, name.empty() ? sector : name, at[0], at[1], at[2]});
    }
    const auto first = ways_before(store, e, out.cluster);
    for (auto& w : Highways(e, out.cluster).all()) {
        ClusterPlan::Way way{w.first().connection, w.first().from.sector_macro, w.first().to.sector_macro, w.way()};
        way.straight = std::all_of(w.lanes.begin(), w.lanes.end(), [](const Lane& l) { return is_straight(l.way); });
        const auto was = std::find_if(first.begin(), first.end(), [&](const WholeWay& o) { return same(o.first().connection, w.first().connection); });
        way.own = !store.project().empty() && was == first.end();
        way.changed = was != first.end() && !same_way(*was, w);
        if (way.changed) way.was = was->way(), way.was_straight = is_straight(was->first().way);
        out.ways.push_back(std::move(way));
    }
    return out;
}

MapEdit add_way(const EntityStore& store, std::string_view from, std::string_view to) {
    Editor e(store);
    const auto a = e.find_sector(from), b = e.find_sector(to);
    if (!same(a.cluster, b.cluster)) throw MessageError({L("A superhighway joins two sectors of the same cluster."), {}});
    const auto name = Highways(e, a.cluster).add(a, b);
    return {std::move(e.files), name, {}};
}

EditedFiles arrange_ways(const EntityStore& store, std::string_view cluster, const std::vector<WayChange>& changes, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    const std::string macro = e.look(cluster).attribute("name").value();
    if (macro.empty()) throw Error("no cluster " + std::string(cluster));
    Highways ways(e, macro);
    auto find = [&](const std::string& id) {
        for (auto& w : ways.all())
            if (std::any_of(w.lanes.begin(), w.lanes.end(), [&](const Lane& l) { return same(l.connection, id); })) return w;
        throw Error("no superhighway " + id + " in this cluster");
    };
    // (first those that go: their sectors may get another one)
    for (auto& c : changes)
        if (c.gone) ways.remove(find(c.id));
    for (auto& c : changes) {
        if (c.gone) continue;
        const auto id = c.id.empty() ? ways.add(place_in(e, macro, c.from), place_in(e, macro, c.to)) + "_connection" : c.id;
        if (!c.way) continue;
        ways.bend(find(id), *c.way);
    }
    return std::move(e.files);
}

std::vector<std::string> clusters_with_other_ways(const EntityStore& store) {
    std::vector<std::string> out;
    if (store.project().empty() || !store.game().opens(kGalaxyFile)) return out;
    Editor e(store, true);
    // (only where the project has a file of the map)
    const auto galaxy = store.document(kGalaxyFile);
    for (auto c : galaxy->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections").children("connection")) {
        const std::string macro = c.child("macro").attribute("ref").value();
        if (std::string_view(c.attribute("ref").value()) != "clusters" || e.own_place(macro)) continue;
        const auto now = Highways(e, macro).all(), before = ways_before(store, e, macro);
        if (!other_ways(now, before).empty() || !other_ways(before, now).empty()) out.push_back(macro);
    }
    return out;
}

std::string ways_text(const EntityStore& store, std::string_view cluster, int lang, bool with_project) {
    Editor e(store, true);
    const std::string macro(cluster);
    const auto now = Highways(e, macro).all(), before = ways_before(store, e, macro);
    const auto defaults = store.document(kDefaultsFile);
    auto name = [&](const std::string& sector) {
        const auto n = store.readable(named(defaults->document_element(), "dataset", "macro", sector).child("properties").child("identification").attribute("name").value(), lang);
        return n.empty() ? sector : n;
    };
    std::string out;
    for (auto& w : with_project ? other_ways(now, before) : other_ways(before, now)) out += (out.empty() ? "" : ", ") + name(w.first().from.sector_macro) + " - " + name(w.first().to.sector_macro);
    return out;
}

// --- how highways look -----------------------------------------------------------------------------------------------------
namespace {
constexpr const char* kHighwayLooks = "libraries/highwayconfigurations.xml";

pugi::xml_node looks_list(const pugi::xml_node& root, const char* what) { return root.child((std::string(what) + "s").c_str()); }
pugi::xml_node look_of(const pugi::xml_node& root, const char* what, std::string_view id) { return named(looks_list(root, what), what, "id", id); }

HighwayLook::Parts parts_of(const pugi::xml_node& root, std::string_view id, bool super) {
    const auto c = look_of(root, "configuration", id);
    const auto gates = look_of(root, "entryandexitgateconfiguration", c.child("entryandexitgateconfiguration").attribute("ref").value());
    return {super ? "" : look_of(root, "tubeconfiguration", c.child("tubeconfiguration").attribute("ref").value()).attribute("adsignmacroname").value(),
            gates.attribute("entrygate").value(), gates.attribute("exitgate").value()};
}
bool alike(const HighwayLook::Parts& a, const HighwayLook::Parts& b) { return same(a.sign, b.sign) && same(a.entry, b.entry) && same(a.exit, b.exit); }

// Reads and gives highways their configuration. An own one is "<project>_highway<n>_<the one it was made of>": so the look without a choice is known
class Looks {
public:
    Looks(const EntityStore& store, Editor& e) : store_(store), e_(e) {}

    struct One {
        HighwayLook look;
        std::vector<std::string> macros;  // both directions
    };
    std::vector<One> all(std::string_view place, int lang) {
        std::vector<One> out;
        const auto defaults = store_.document(kDefaultsFile);
        auto name = [&](const std::string& sector) {
            const auto n = store_.readable(named(defaults->document_element(), "dataset", "macro", sector).child("properties").child("identification").attribute("name").value(), lang);
            return n.empty() ? sector : n;
        };
        for (auto c : e_.galaxy_read().children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "clusters") continue;
            const std::string cluster = c.child("macro").attribute("ref").value();
            const bool whole = place.empty() || same(cluster, place);
            const auto list = e_.look(cluster).child("connections");
            bool supers = whole;
            for (auto s : list.children("connection")) {
                if (std::string_view(s.attribute("ref").value()) != "sectors") continue;
                const std::string sector = s.child("macro").attribute("ref").value();
                if (!whole && !same(sector, place)) continue;
                supers = true;
                const auto first = out.size();
                for (auto h : e_.look(sector).child("connections").children("connection")) {
                    if (std::string_view(h.attribute("ref").value()) != "zonehighways") continue;
                    One one;
                    const std::string macro = h.child("macro").attribute("ref").value();
                    if (!read(one.look, macro)) continue;
                    one.macros = {macro};
                    one.look.sector = sector, one.look.name = name(sector), one.look.number = static_cast<int>(out.size() - first) + 1;
                    one.look.way = way_of(e_.look(macro).child("properties").child("boundaries").child("boundary"), Turn(h));
                    for (auto& p : one.look.way) p.x += position_of(h).x, p.y += height_of(h), p.z += position_of(h).z;
                    out.push_back(std::move(one));
                }
                for (auto i = first; i < out.size(); ++i) out[i].look.of = static_cast<int>(out.size() - first);
            }
            if (!supers) continue;
            for (auto& w : Highways(e_, cluster).all()) {
                const auto &from = w.first().from.sector_macro, &to = w.first().to.sector_macro;
                if (!whole && !same(from, place) && !same(to, place)) continue;
                One one;
                one.look.super = true;
                if (!read(one.look, w.first().macro)) continue;
                for (auto& l : w.lanes) one.macros.push_back(l.macro);
                one.look.sector = from, one.look.to = to, one.look.name = name(from), one.look.to_name = name(to);
                out.push_back(std::move(one));
            }
        }
        return out;
    }

    void give(const One& one, const HighwayLook::Parts& want) {
        for (auto& macro : one.macros) {
            const auto file = e_.file_of(macro);
            const auto before = file.empty() || store_.own_file(file) ? pugi::xml_node() : named(held(file), "macro", "name", macro);
            const auto base = base_of_look(macro, one.look.super);
            const auto now = parts_of(root(), base, one.look.super);
            if (same(now.sign, want.sign) && same(now.entry, want.entry) && same(now.exit, want.exit)) {
                auto properties = e_.macro(macro).child("properties");
                auto c = properties.child("configuration");
                if (const auto was = before.child("properties").child("configuration"); before) {
                    if (was.attribute("ref")) write(e_.macro(macro), base);
                    else if (c) c.remove_attribute("ref");
                    if (!was && c && !c.first_attribute()) properties.remove_child(c);
                } else if (base == plain(one.look.super)) {
                    if (c) c.remove_attribute("ref");
                    if (c && !c.first_attribute()) properties.remove_child(c);
                } else write(e_.macro(macro), base);
                continue;
            }
            write(e_.macro(macro), configuration(base, want, one.look.super));
        }
    }

    void tidy() {
        const auto prefix = e_.mark() + "_highway";
        auto ours = [&](pugi::xml_node n) { return lower(n.attribute("id").value()).starts_with(prefix); };
        if (!store_.exists(kHighwayLooks) || !looks_list(root(), "configuration").find_child(ours)) return;
        std::set<std::string> used, parts;
        for (auto& one : all({}, kEnglish))
            for (auto& m : one.macros) used.insert(lower(named_look(e_.look(m), one.look.super)));
        auto r = e_.root(kHighwayLooks);
        for (const char* what : {"configuration", "tubeconfiguration", "entryandexitgateconfiguration"}) {
            auto list = looks_list(r, what);
            for (auto c = list.child(what); c;) {
                const auto next = c.next_sibling(what);
                const auto id = lower(c.attribute("id").value());
                if (ours(c) && !(std::string_view(what) == "configuration" ? used : parts).contains(id)) list.remove_child(c);
                else for (auto p : c.children()) parts.insert(lower(p.attribute("ref").value()));
                c = next;
            }
        }
    }

private:
    static std::string plain(bool super) { return super ? "defaultsuperhighwayconfiguration" : "defaultlocalhighwayconfiguration"; }
    static std::string named_look(const pugi::xml_node& macro, bool super) {
        const std::string ref = macro.child("properties").child("configuration").attribute("ref").value();
        return ref.empty() ? plain(super) : ref;
    }
    pugi::xml_node root() {
        if (const auto it = e_.files.find(kHighwayLooks); it != e_.files.end() && it->second) return it->second->document_element();
        if (!looks_) looks_ = store_.document(kHighwayLooks);
        return looks_->document_element();
    }
    pugi::xml_node held(const std::string& file) {
        auto& doc = held_[file];
        if (!doc) doc = store_.document(file, false);
        return doc->document_element();
    }
    // the configuration it has without a choice
    std::string base_of_look(const std::string& macro, bool super) {
        if (const auto file = e_.file_of(macro); !file.empty() && !store_.own_file(file) && !store_.project().empty())
            if (const auto before = named(held(file), "macro", "name", macro)) return named_look(before, super);
        const auto now = named_look(e_.look(macro), super), prefix = e_.mark() + "_highway";
        if (!lower(now).starts_with(prefix)) return now;
        const auto rest = now.find('_', prefix.size());
        return rest == now.npos ? plain(super) : now.substr(rest + 1);
    }
    bool read(HighwayLook& look, const std::string& macro) {
        const auto m = e_.look(macro);
        if (!m || !store_.exists(kHighwayLooks)) return false;
        look.id = macro;
        look.now = parts_of(root(), named_look(m, look.super), look.super), look.was = parts_of(root(), base_of_look(macro, look.super), look.super);
        look.own = !store_.project().empty() && e_.own_place(macro);
        return true;
    }
    static void write(pugi::xml_node macro, const std::string& id) {
        auto properties = macro.child("properties") ? macro.child("properties") : macro.append_child("properties");
        auto c = properties.child("configuration") ? properties.child("configuration") : properties.append_child("configuration");
        (c.attribute("ref") ? c.attribute("ref") : c.prepend_attribute("ref")).set_value(id.c_str());
    }
    // one of the project's own that looks like that, made when there is none
    std::string configuration(const std::string& base, const HighwayLook::Parts& want, bool super) {
        const auto prefix = e_.mark() + "_highway";
        for (auto c : looks_list(root(), "configuration").children("configuration")) {
            const std::string id = c.attribute("id").value();
            const auto rest = lower(id).starts_with(prefix) ? id.find('_', prefix.size()) : id.npos;
            if (rest != id.npos && same(id.substr(rest + 1), base) && alike(parts_of(root(), id, super), want)) return id;
        }
        auto r = e_.root(kHighwayLooks);
        const auto from = look_of(r, "configuration", base);
        if (!from) throw Error("the game has no highway configuration " + base);
        const auto has = parts_of(r, base, super);
        int n = 1;
        auto taken = [&](int k) {
            const auto id = prefix + std::to_string(k);
            for (const char* what : {"configuration", "tubeconfiguration", "entryandexitgateconfiguration"})
                for (auto c : looks_list(r, what).children(what))
                    if (const auto other = lower(c.attribute("id").value()); other == id || other.starts_with(id + "_")) return true;
            return false;
        };
        while (taken(n)) ++n;
        const auto id = prefix + std::to_string(n);
        auto copy = [&](const char* what, const std::string& name, pugi::xml_node of) {
            auto c = looks_list(r, what).append_copy(of);
            c.attribute("id").set_value(name.c_str());
            return c;
        };
        auto c = copy("configuration", id + "_" + base, from);
        auto part = [&](const char* what, const char* ending, const std::vector<std::pair<const char*, std::string>>& values) {
            auto ref = c.child(what).attribute("ref");
            const auto old = look_of(r, what, ref.value());
            if (!old) throw Error("the highway configuration " + base + " has no " + what);
            auto p = copy(what, id + ending, old);
            for (auto& [key, value] : values) (p.attribute(key) ? p.attribute(key) : p.append_attribute(key)).set_value(value.c_str());
            ref.set_value((id + ending).c_str());
        };
        if (!same(has.sign, want.sign)) part("tubeconfiguration", "_tube", {{"adsignmacroname", want.sign}});
        if (!same(has.entry, want.entry) || !same(has.exit, want.exit)) part("entryandexitgateconfiguration", "_gates", {{"entrygate", want.entry}, {"exitgate", want.exit}});
        return id + "_" + base;
    }

    const EntityStore& store_;
    Editor& e_;
    std::shared_ptr<const pugi::xml_document> looks_;
    std::map<std::string, std::shared_ptr<const pugi::xml_document>> held_;
};
}  // namespace

std::vector<HighwayLook> highway_looks(const EntityStore& store, std::string_view place, int lang) {
    std::vector<HighwayLook> out;
    if (!store.game().opens(kGalaxyFile)) return out;
    Editor e(store, true);
    for (auto& one : Looks(store, e).all(place, lang)) out.push_back(std::move(one.look));
    return out;
}

EditedFiles choose_highway_looks(const EntityStore& store, const std::vector<HighwayChoice>& choices, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    Looks looks(store, e);
    std::map<std::string, const HighwayChoice*> by;
    const auto own = own_highway_models(store, kEnglish);
    auto known = [&](const std::optional<std::string>& macro, const char* part) {
        if (!macro || macro->empty()) return;
        for (auto* list : {&highway_models(), &own})
            for (auto& m : *list)
                if (same(m.macro, *macro) && m.part == part) return;
        throw Error("no model for the " + std::string(part) + " of a highway: " + *macro);
    };
    for (auto& c : choices) {
        known(c.sign, "sign"), known(c.entry, "entry"), known(c.exit, "exit");
        by[lower(c.id)] = &c;
    }
    for (auto& one : looks.all({}, kEnglish)) {
        const auto it = by.find(lower(one.look.id));
        if (it == by.end()) continue;
        const auto& c = *it->second;
        if (one.look.super && c.sign && !c.sign->empty()) throw Error("a superhighway has no signs: " + c.id);
        auto want = one.look.now;
        for (auto [to, chosen, was] : {std::tuple{&want.sign, &c.sign, &one.look.was.sign}, {&want.entry, &c.entry, &one.look.was.entry}, {&want.exit, &c.exit, &one.look.was.exit}})
            if (*chosen) *to = (*chosen)->empty() ? *was : **chosen;
        if (!alike(want, one.look.now)) looks.give(one, want);
    }
    looks.tidy();
    return std::move(e.files);
}

std::string highway_name(const HighwayLook& h) {
    return h.super ? h.name + " - " + h.to_name : h.of > 1 ? h.name + " (" + std::to_string(h.number) + ")" : h.name;
}

std::vector<std::string> highways_that_look_like(const EntityStore& store, std::string_view model, int lang) {
    std::vector<std::string> out;
    for (auto& h : highway_looks(store, {}, lang))
        if (same(h.now.sign, model) || same(h.now.entry, model) || same(h.now.exit, model)) out.push_back(highway_name(h));
    return out;
}

void drop_highway_looks(const EntityStore& store, EditedFiles& files) {
    if (!store.game().opens(kGalaxyFile)) return;
    Editor e(store);
    e.files = std::move(files);
    Looks(store, e).tidy();
    files = std::move(e.files);
}

std::vector<GateEnd> gate_ends(const EntityStore& store, int lang) {
    std::vector<GateEnd> out;
    if (!store.game().opens(kGalaxyFile)) return out;
    Editor e(store, true);
    const auto defaults = store.document(kDefaultsFile);
    auto name = [&](const std::string& sector) {
        const auto n = store.readable(named(defaults->document_element(), "dataset", "macro", sector).child("properties").child("identification").attribute("name").value(), lang);
        return n.empty() ? sector : n;
    };
    const auto galaxy = e.galaxy_read();
    auto place = [&](const std::vector<std::string>& path) {  // cluster, sector: macros
        const std::string cluster = named(galaxy, "connection", "name", path[0]).child("macro").attribute("ref").value();
        return std::pair(cluster, std::string(named(e.look(cluster).child("connections"), "connection", "name", path[1]).child("macro").attribute("ref").value()));
    };
    for (auto c : galaxy.children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "destination") continue;
        const auto a = path_names(c.attribute("path").value()), b = path_names(c.child("macro").attribute("path").value());
        if (a.size() < 4 || b.size() < 4) continue;
        const auto from = place(a), to = place(b);
        const int system = e.system_of(from.first);
        for (bool other : {false, true}) {
            const auto& path = other ? b : a;
            const auto zone = e.zone_at(path);
            const auto gate = e.gate_at(zone, path[3]);
            if (!gate) continue;
            const auto &here = other ? to : from, &there = other ? from : to;
            GateEnd g{lower(zone) + "/" + lower(path[3]), here.second, name(here.second), there.second, name(there.second), gate.child("macro").attribute("ref").value()};
            g.chosen = is_special(g.model) || e.chosen_gate(zone, path[3]);
            g.accelerator = system && system == e.system_of(to.first);
            out.push_back(std::move(g));
        }
    }
    return out;
}

EditedFiles choose_gate_models(const EntityStore& store, const std::map<std::string, std::string>& models, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    const auto own = own_gate_models(store, kEnglish);
    for (auto& [id, model] : models)
        if (!model.empty() && std::none_of(gate_models().begin(), gate_models().end(), [&](auto& m) { return same(m.macro, model); }) && std::none_of(own.begin(), own.end(), [&](auto& m) { return same(m.macro, model); }))
            throw Error("no model of a gate: " + model);
    std::vector<std::pair<std::string, std::string>> todo;  // (the galaxy may change under a reading loop)
    for (auto c : e.galaxy_read().children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "destination") continue;
        for (auto end : {c.attribute("path").value(), c.child("macro").attribute("path").value()})
            if (const auto path = path_names(end); path.size() >= 4)
                if (const auto it = models.find(lower(e.zone_at(path)) + "/" + lower(path[3])); it != models.end()) todo.emplace_back(end, it->second);
    }
    for (auto& [end, model] : todo) {
        const auto path = path_names(end);
        if (model.empty()) e.object_back(end);  // (one of the game's rare ones is that again)
        else look_gate(e, path, model);
        if (model.empty()) fit_gate(store, e, path);
    }
    return std::move(e.files);
}

EditedFiles reset_ways(const EntityStore& store, std::string_view cluster, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    const std::string macro = e.look(cluster).attribute("name").value();
    Highways ways(e, macro);
    const auto now = ways.all(), before = ways_before(store, e, macro);
    auto was = [&](const std::string& name) {
        const auto file = e.file_of(name);
        return file.empty() || store.own_file(file) ? nullptr : store.document(file, false);
    };
    auto of_game = [&](const Lane& l) {
        return std::any_of(before.begin(), before.end(), [&](auto& w) { return std::any_of(w.lanes.begin(), w.lanes.end(), [&](const Lane& o) { return same(o.connection, l.connection); }); });
    };
    for (auto& w : other_ways(now, before))
        for (auto& l : w.lanes) {
            if (of_game(l)) ways.drop_zone(l.from), ways.drop_zone(l.to);
            else ways.remove({{l}});
        }
    for (auto& w : other_ways(before, now))
        for (auto& l : w.lanes) {
            // its connection, its curve and the places of its ends, each as the game writes it
            const auto cluster_doc = was(macro), highway_doc = was(l.macro);
            const auto old = named(named(cluster_doc->document_element(), "macro", "name", macro).child("connections"), "connection", "name", l.connection);
            auto list = e.macro(macro).child("connections");
            if (auto c = named(list, "connection", "name", l.connection)) list.insert_copy_before(old, c), list.remove_child(c);
            else put_in_order(list, old, "name");
            if (highway_doc) {
                const auto h = e.macro(l.macro);
                auto parent = h.parent();
                parent.insert_copy_before(named(highway_doc->document_element(), "macro", "name", l.macro), h), parent.remove_child(h);
            }
            for (auto end : {&l.from, &l.to})
                if (const auto doc = was(end->sector_macro)) {
                    const auto from = named(named(doc->document_element(), "macro", "name", end->sector_macro).child("connections"), "connection", "name", end->zone);
                    auto zones = e.macro(end->sector_macro).child("connections");
                    if (auto z = named(zones, "connection", "name", end->zone); z && from) zones.insert_copy_before(from, z), zones.remove_child(z);
                }
        }
    return std::move(e.files);
}

EditedFiles arrange_spots(const EntityStore& store, std::string_view sector, const std::vector<SpotPlace>& places, EditedFiles start) {
    const auto plan = sector_plan(store, sector, kEnglish);
    Editor e(store);
    const auto t = sector_template(e, sector);
    const auto here = e.find_sector(sector);
    std::map<std::string, const SectorPlan::Spot*> there;
    for (auto& s : plan.spots) there.emplace(s.kind + " " + lower(s.id), &s);
    if (places.size() > there.size() + kMostPlaced) throw Error("more than " + std::to_string(kMostPlaced) + " new things in a sector");
    std::set<std::string> wanted;
    for (auto& p : places) {
        if (p.kind != "gate" && p.kind != "station" && p.kind != "highway") throw Error("neither a gate nor a superhighway or station: " + p.kind);
        if (p.yaw && (p.kind != "gate" || !std::isfinite(*p.yaw))) throw Error("only a gate is turned, by degrees");
        if (p.model && p.kind != "gate") throw Error("only a gate has a model to choose");
        if (p.model && !p.model->empty() && std::none_of(plan.models.begin(), plan.models.end(), [&](auto& m) { return same(m.macro, *p.model); })) throw Error("no model of a gate: " + *p.model);
        if (!p.lead.empty() && (p.kind == "station" || p.id.empty())) throw Error("only a gate or superhighway that is there can lead elsewhere");
        const auto key = p.kind + " " + lower(p.id);
        const auto it = there.find(key);
        if (!p.id.empty() && (it == there.end() || !wanted.insert(key).second)) throw Error("no " + p.kind + " " + p.id + " in this sector");
        const bool stays = it != there.end() && !apart({p.x, p.z}, p.y, {it->second->x, it->second->z}, it->second->y);
        if (!stays && (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) || std::abs(p.y) > kReach || std::hypot(p.x, p.z) > plan.reach))
            throw MessageError({L("It lies too far from the middle: at most %1 km."), {std::to_string(static_cast<int>(plan.reach / 1000))}});
    }
    e.files = std::move(start);
    Highways highways(e, here.cluster);
    auto model = [&](const std::vector<std::string>& path, const std::string& to) { look_gate(e, path, to); };
    auto turn = [&](const std::string& zone, const std::string& gate, double yaw, std::optional<double> was) {
        const auto z = named(e.look(here.sector).child("connections"), "connection", "name", zone);
        const std::string macro = z.child("macro").attribute("ref").value();
        auto g = named(e.macro(macro).child("connections"), "connection", "name", gate);
        const auto file = e.file_of(macro);
        if (was && std::abs(turned_by(*was, yaw)) < 0.05 && !file.empty()) {  // as it was: to the last digit, so that nothing is left to patch
            const auto before = store.document(file, false);
            const auto old = named(named(before->document_element(), "macro", "name", macro).child("connections"), "connection", "name", gate).child("offset");
            auto offset = g.child("offset");
            for (auto name : {"rotation", "quaternion"}) {
                offset.remove_child(name);
                if (old.child(name)) offset.append_copy(old.child(name));
            }
            if (!old && !offset.first_child()) g.remove_child(offset);
        } else turn_by(g, turned_by(yaw_of(z, g), yaw));
    };
    auto station = [&](const std::string& id) {
        for (auto list : e.root(kGodFile).children("stations"))
            if (auto s = named(list, "station", "id", id)) return s;
        return pugi::xml_node();
    };
    // (one end gone: the whole way between the two sectors)
    for (auto& [key, s] : there)
        if (!wanted.contains(key) && s->kind == "highway")
            if (const auto w = highways.joining(here.sector_connection, e.find_sector(s->to).sector_connection); !w.lanes.empty()) highways.remove(w);
    for (auto& [key, s] : there) {
        if (wanted.contains(key) || s->kind == "highway") continue;
        if (s->kind == "station") {
            auto n = station(s->id);
            n.parent().remove_child(n);
        } else if (auto c = s->link.empty() ? pugi::xml_node() : named(e.galaxy(), "connection", "name", s->link)) {
            e.drop_gate(c);
        } else throw Error("the gate " + s->id + " leads nowhere: there is nothing to take out");
    }
    const auto god = store.exists(kGodFile) ? store.document(kGodFile) : nullptr;
    // superhighways: their ends in this sector to their places, then their curves after them
    if (const auto before = highways.all(); std::any_of(places.begin(), places.end(), [](auto& p) { return p.kind == "highway"; })) {
        const auto middle = place_of(named(e.look(here.cluster).child("connections"), "connection", "name", here.sector_connection));
        std::map<std::string, Vec> to;
        for (auto& p : places) {
            const auto it = there.find("highway " + lower(p.id));
            if (p.kind != "highway" || p.id.empty() || !apart({p.x, p.z}, p.y, {it->second->x, it->second->z}, it->second->y)) continue;
            move_to(named(e.macro(here.sector).child("connections"), "connection", "name", p.id), {p.x, p.z}, p.y);
            to[lower(p.id)] = plus(middle, {std::round(p.x), std::round(p.y), std::round(p.z)});
        }
        for (auto& w : before)
            for (auto& l : w.lanes) {
                auto now = [&](const Lane::End& end) {
                    const auto it = same(end.sector, here.sector_connection) ? to.find(lower(end.zone)) : to.end();
                    return it == to.end() ? end.at : it->second;
                };
                if (now(l.from) != l.from.at || now(l.to) != l.to.at) highways.follow(l, now(l.from), now(l.to));
            }
        std::set<std::string> led;  // (each direction has an end here, and asks for the same)
        for (auto& p : places) {
            if (p.kind != "highway" || p.lead.empty()) continue;
            const auto& from = *there.at("highway " + lower(p.id));
            if (same(from.to, p.lead) || !led.insert(lower(from.to)).second) continue;
            const auto w = highways.joining(here.sector_connection, e.find_sector(from.to).sector_connection);
            highways.lead_to(w, here, place_in(e, here.cluster, p.lead));
        }
        for (auto& p : places)
            if (p.kind == "highway" && p.id.empty()) {
                const Vec at{p.x, p.y, p.z};
                highways.add(here, place_in(e, here.cluster, p.what), &at);
            }
    }
    for (auto& p : places) {
        const Point at{p.x, p.z};
        if (p.kind == "highway") continue;
        if (p.id.empty() && p.kind == "gate") {
            const auto name = join(e, here, e.find_sector(p.what), &at, p.y);
            const auto path = path_names(named(e.galaxy(), "connection", "name", name).attribute("path").value());
            if (p.model) model(path, *p.model);
            if (p.yaw) turn(path[2], path[3], *p.yaw, {});
            continue;
        }
        if (p.id.empty()) {
            const auto like = station(p.what);
            if (!like || kind_of_design(like).empty()) throw Error("no station to make another like it: " + p.what);
            auto s = like.parent().append_copy(like);
            int k = 1;
            while (station(e.mark() + "_station" + std::to_string(k))) ++k;
            s.attribute("id").set_value((e.mark() + "_station" + std::to_string(k)).c_str());
            for (auto name : {"quotas", "location", "position"})
                while (s.remove_child(name)) {}
            auto place = s.prepend_child("position");
            put_values(place, at, p.y);
            auto location = s.prepend_child("location");
            location.append_attribute("class").set_value("sector");
            location.append_attribute("macro").set_value(here.sector.c_str());
            // (otherwise only a sector of this very mod would do)
            if (!e.own_place(here.sector)) location.append_attribute("matchextension").set_value("false");
            s.prepend_child("quotas").append_child("quota").append_attribute("galaxy").set_value("1");
            continue;
        }
        const auto& now = *there.at(p.kind + " " + lower(p.id));
        if (p.kind == "gate" && !p.lead.empty() && !same(p.lead, now.to)) lead_gate(store, e, here, now, e.find_sector(p.lead));
        if (p.model && (now.chosen ? !same(*p.model, now.model) : !p.model->empty())) {
            const auto slash = now.id.find('/');
            const std::vector<std::string> path = {here.cluster_connection, here.sector_connection, now.id.substr(0, slash), now.id.substr(slash + 1)};
            model(path, *p.model);
            if (p.model->empty()) fit_gate(store, e, path);
        }
        if (p.kind == "gate" && p.yaw && std::abs(turned_by(now.yaw, *p.yaw)) >= 0.05) {
            const auto slash = now.id.find('/');
            turn(now.id.substr(0, slash), now.id.substr(slash + 1), *p.yaw, now.was_yaw);
        }
        const Point by{p.x - now.x, p.z - now.z};
        const double up = p.y - now.y;
        if (!apart(by, up, {}, 0)) continue;
        if (p.kind == "station") {
            auto place = station(now.id).child("position");
            put_values(place, {place.attribute("x").as_double() + by.x, place.attribute("z").as_double() + by.z}, place.attribute("y").as_double() + up);
            continue;
        }
        const auto slash = now.id.find('/');
        const auto z = named(e.look(here.sector).child("connections"), "connection", "name", now.id.substr(0, slash));
        const std::string zone = z.child("macro").attribute("ref").value();
        const auto inside = e.look(zone).child("connections");
        // the zone goes along where it holds nothing but the gate; a station placed in it would go, too
        bool alone = inside.first_child() && inside.first_child() == inside.last_child();
        if (god)
            for (auto n : god->select_nodes("//location[@macro]")) alone &= !same(n.node().attribute("macro").value(), zone);
        auto c = alone ? named(e.macro(here.sector).child("connections"), "connection", "name", now.id.substr(0, slash))
                       : named(e.macro(zone).child("connections"), "connection", "name", now.id.substr(slash + 1));
        move_to(c, {position_of(c).x + by.x, position_of(c).z + by.z}, height_of(c) + up);
    }
    return std::move(e.files);
}

EditedFiles arrange_fields_anew(const EntityStore& store, std::string_view sector) {
    if (!sectors_hold_resources(store)) throw Error("until 8.00 the fields are the resources themselves: there is nothing to place them by");
    std::vector<FieldPlace> game;
    for (auto& f : sector_plan(store, sector, kEnglish).fields)
        if (!f.own) game.push_back({f.id, {}, f.x, f.y, f.z});
    return settle_fields(store, sector, arrange_fields(store, sector, game));
}

MapEdit add_cluster(const EntityStore& store, const NewCluster& what, int lang) {
    check_area(what.sunlight, what.economy, what.security);
    Editor e(store);
    const auto made = begin_cluster(store, e, what, lang);
    // (a text of its own: a new name for one of the two leaves the other)
    const auto sector = e.sector(made.macro, made.base, 1, e.text(what.name, lang), {}, what.sunlight, what.economy, what.security);
    return {std::move(e.files), made.macro, sector};
}

PlaceTemplate place_template(const EntityStore& store, std::string_view macro, int lang) {
    Editor e(store);
    const auto t = find_template(e, macro);
    PlaceTemplate out;
    out.cluster = t.cluster, out.sectors = static_cast<int>(t.sectors.size());
    auto named_as = [&](const char* kind, const std::string& id) {
        const auto d = store.read(*find_entity_kind(kind), id, lang);
        return PlaceTemplate::Named{id, d && !d->summary.name.empty() ? d->summary.name : id};
    };
    out.name = named_as(t.whole ? "cluster" : "sector", t.whole ? t.cluster : t.sector).name;
    out.sky = sky_of(store, t.cluster);
    if (out.sky.empty()) out.sky = t.cluster;
    out.sky_name = sky_name(store, out.sky, lang);
    out.regions = static_cast<int>(regions_of(e, t).size());
    const auto defaults = store.document(kDefaultsFile);
    for (auto s : t.sectors)
        for (auto r : named(defaults->document_element(), "dataset", "macro", s.child("macro").attribute("ref").value()).child("properties").child("resourceareas").children("resourcearea"))
            out.areas += std::max(1, r.attribute("amount").as_int(1));
    const auto found = movable(store, places_of(e, t));
    for (auto& id : found.stations) out.stations.push_back(named_as("startstation", id));
    for (auto& id : found.once) out.once.push_back(named_as("startstation", id));
    for (auto& id : found.jobs) out.jobs.push_back(named_as("job", id));
    return out;
}

MapEdit copy_place(const EntityStore& store, std::string_view macro, const CopyPlace& what, int lang) {
    Editor e(store);
    const auto t = find_template(e, macro);
    auto like = what.like;
    if (like.empty()) like = sky_of(store, t.cluster);
    if (like.empty()) like = t.cluster;
    // (read before anything is added: what is taken along stands in documents this edit changes)
    pugi::xml_document old_doc;
    auto old = old_doc.append_child("old");
    for (auto s : t.sectors) old.append_copy(s);
    if (what.resources)
        for (auto r : regions_of(e, t)) old.append_copy(r);
    if (t.whole)
        for (auto h : e.look(t.cluster).child("connections").children("connection"))
            if (std::string_view(h.attribute("ref").value()) == "sechighways") old.append_copy(h);
    const auto found = movable(store, places_of(e, t));

    auto made = begin_cluster(store, e, {what.name, what.x, what.z, like}, lang);
    Renamer names(base_of(t.cluster), made.base, t.whole ? "" : base_of(t.sector), made.base + "_Sector001");
    if (t.whole) names.macro(t.cluster);
    const Point middle = t.whole ? Point{} : position_of(old.first_child());

    // sectors with their zones and highways: first the names of all, as paths and highways lead from one to the other
    struct Part {
        const char* file;
        std::string from, to;
    };
    std::vector<Part> parts;
    auto take = [&](const char* file, const std::string& from) {
        if (from.empty() || !e.look(from) || names.macros().contains(lower(from))) return;
        parts.push_back({file, from, ""});
        parts.back().to = names.macro(from);
    };
    // the ends of superhighways lead nowhere from a sector alone
    std::set<std::string> ends;
    if (!t.whole)
        for (auto h : e.look(t.cluster).child("connections").children("connection"))
            if (std::string_view(h.attribute("ref").value()) == "sechighways")
                for (auto& [sector, zone] : Editor::highway_ends(h))
                    if (same(sector, old.first_child().attribute("name").value())) ends.insert(lower(zone));
    for (auto c : old.children("connection")) {
        const std::string_view ref = c.attribute("ref").value();
        const std::string inner = c.child("macro").attribute("ref").value();
        if (ref == "sechighways") take("sechighways", inner);
        if (ref != "sectors") continue;
        take("sectors", inner);
        for (auto z : e.look(inner).child("connections").children("connection")) {
            const std::string_view kind = z.attribute("ref").value();
            if (kind == "zones" && !ends.contains(lower(z.attribute("name").value()))) take("zones", z.child("macro").attribute("ref").value());
            if (kind == "zonehighways") take("zonehighways", z.child("macro").attribute("ref").value());
        }
    }
    for (auto& p : parts) {
        pugi::xml_document held;  // (its file may be the one that is added to)
        held.append_copy(e.look(p.from));
        auto m = e.own_copy(p.file, p.to, held.first_child());
        auto list = m.child("connections");
        for (auto c = list.child("connection"); c;) {
            const auto next = c.next_sibling("connection");
            // a gate is one of two: the other end still leads to the original
            if (std::string_view ref = c.attribute("ref").value(); (std::string_view(p.file) == "zones" && ref == "gates") || (ref == "zones" && ends.contains(lower(c.attribute("name").value())))) list.remove_child(c);
            c = next;
        }
        rename_within(m, names);
    }
    int region = 0;
    for (auto c : old.children("connection")) {
        const std::string_view ref = c.attribute("ref").value();
        auto n = e.macro(made.macro).child("connections").append_copy(c);
        rename_within(n, names);
        if (ref == "regions") {
            std::array<char, 16> digits{};
            std::snprintf(digits.data(), digits.size(), "%03d", ++region);
            const std::string name = made.base + "_Region" + digits.data();
            n.attribute("name").set_value((name + "_connection").c_str());
            if (auto a = n.child("macro").attribute("name")) a.set_value((name + "_macro").c_str());
        }
        if (t.whole) continue;
        auto at = n.child("offset").child("position");
        if (ref == "sectors") n.remove_child("offset");
        else if (at || middle.x != 0 || middle.z != 0) {
            const auto p = position_of(c);
            if (!at) set_offset(n, {p.x - middle.x, p.z - middle.z});
            else at.attribute("x").set_value(number(p.x - middle.x).c_str()), at.attribute("z").set_value(number(p.z - middle.z).c_str());
        }
    }

    // what the defaults say of them: names of their own, and no more of the original's description
    const auto defaults = store.document(kDefaultsFile);
    auto told = [&](std::string_view of) { return named(defaults->document_element(), "dataset", "macro", of).child("properties"); };
    if (t.whole && what.conditions)
        if (auto area = told(t.cluster).child("area")) made.properties.append_copy(area);
    std::set<std::string> planets;
    for (auto p : made.properties.child("system").child("planets").children("planet")) planets.insert(lower(p.attribute("part").value()));
    static constexpr const char* kNumbers[] = {" I", " II", " III", " IV", " V", " VI", " VII", " VIII", " IX", " X"};
    std::string first;
    std::size_t nth = 0;
    for (auto s : old.children("connection")) {
        if (std::string_view(s.attribute("ref").value()) != "sectors") continue;
        const std::string from = s.child("macro").attribute("ref").value(), to = names.macro(from);
        if (first.empty()) first = to;
        auto p = e.dataset(to);
        const auto was = told(from);
        std::string name = what.name;
        if (t.sectors.size() > 1) name += nth < std::size(kNumbers) ? kNumbers[nth] : " " + std::to_string(nth + 1);
        ++nth;
        auto id = p.append_child("identification");
        id.append_attribute("name").set_value(e.text(name, lang).c_str());
        if (auto image = was.child("identification").attribute("image")) id.append_copy(image);
        for (auto n : was.children()) {
            const std::string_view tag = n.name();
            if (n.type() != pugi::node_element || tag == "identification") continue;
            if (!what.resources && std::find(std::begin(kResources), std::end(kResources), tag) != std::end(kResources)) continue;
            if (!what.conditions && (tag == "area" || tag == "access")) continue;
            p.append_copy(n);
        }
        // (a cluster of one sector often says it in the sector's place: a sector alone takes that along)
        if (what.conditions && !t.whole)
            for (auto a : told(t.cluster).child("area").attributes()) {
                auto area = p.child("area") ? p.child("area") : p.append_child("area");
                if (!area.attribute(a.name())) area.append_copy(a);
            }
        if (!what.conditions) {
            auto area = p.append_child("area");
            area.append_attribute("sunlight").set_value(1), area.append_attribute("economy").set_value(0.25), area.append_attribute("security").set_value(0.5);
        }
        auto worlds = p.child("worlds");
        for (auto w = worlds.child("world"); w;) {
            const auto next = w.next_sibling("world");
            if (!planets.contains(lower(w.attribute("part").value()))) worlds.remove_child(w);
            w = next;
        }
        if (worlds && !worlds.child("world")) p.remove_child(worlds);
    }

    const std::string tail = "_" + lower(made.base);
    auto bring = [&](const char* file, const char* tag, const std::vector<std::string>& ids, auto list_of) {
        if (ids.empty()) return;
        auto list = list_of(e.root(file));
        for (auto& id : ids) {
            auto n = list.append_copy(list.find_child_by_attribute(tag, "id", id.c_str()));
            n.attribute("id").set_value((id + tail).c_str());
            rename_values(n.child("location"), names.macros());
            rename_values(n.child("orders"), names.macros());
            // (the condition of a mod's own place would shut out what comes from the game)
            if (auto a = n.child("location").attribute("matchextension")) n.child("location").remove_attribute(a);
        }
    };
    if (what.stations) bring(kGodFile, "station", found.stations, [](pugi::xml_node r) { return r.child("stations"); });
    if (what.jobs) bring(kJobsFile, "job", found.jobs, [](pugi::xml_node r) { return r; });
    return {std::move(e.files), made.macro, first};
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
        // (15 clusters of the game have no picture: with their sky it is the cluster's own)
        const auto own_image = of(cluster).child("identification").attribute("image"), old_image = was.child("identification").attribute("image");
        if (auto shown = id.attribute("image"); shown && as_text(shown) == as_text(old_image ? old_image : own_image)) shown.set_value((image ? image : own_image).value());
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
    const std::string cluster_name = cluster.attribute("name").value();
    auto made = e.sector(cluster_name, base, next, name, best, what.sunlight, what.economy, what.security);
    if (what.highway && !others.empty()) {
        std::string nearest;
        double least = 1e300;
        for (auto c : e.look(cluster_name).child("connections").children("connection")) {
            const std::string s = c.child("macro").attribute("ref").value();
            if (std::string_view(c.attribute("ref").value()) != "sectors" || same(s, made)) continue;
            if (const double far = std::hypot(position_of(c).x - best.x, position_of(c).z - best.z); far < least) least = far, nearest = s;
        }
        Highways(e, cluster_name).add(e.find_sector(made), e.find_sector(nearest));
    }
    return {std::move(e.files), made, made};
}

MapEdit add_gate(const EntityStore& store, std::string_view from, std::string_view to) {
    Editor e(store);
    const auto name = join(e, e.find_sector(from), e.find_sector(to));
    return {std::move(e.files), name, {}};
}

namespace {
std::string join(Editor& e, const SectorPlace& a, const SectorPlace& b, const Point* place, double height) {
    if (same(a.cluster_connection, b.cluster_connection)) throw MessageError({L("Sectors of one cluster are joined by superhighways, not by gates."), {}});
    auto g = e.galaxy();
    check_gate(g, a, b);
    int k = 1;
    while (named(g, "connection", "name", e.mark() + "_gate" + std::to_string(k)) || gate_zone_there(e, a, b, e.mark() + "_gate" + std::to_string(k))) ++k;
    const std::string name = e.mark() + "_gate" + std::to_string(k);
    const auto path_a = e.gate(a, b, name, "a", place, height), path_b = e.gate(b, a, name, "b");
    connect(e, name, path_a, path_b);
    return name;
}
bool gate_zone_there(Editor& e, const SectorPlace& a, const SectorPlace& b, const std::string& name) {
    for (auto& [place, end] : {std::pair{&a, "a"}, {&b, "b"}}) {
        std::string base = place->sector;
        if (lower(base).ends_with("_macro")) base.resize(base.size() - 6);
        if (e.look("Zone_" + name + end + "_" + base + "_macro")) return true;
    }
    return false;
}
void check_gate(const pugi::xml_node& g, const SectorPlace& a, const SectorPlace& b) {
    for (auto c : g.children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "destination") continue;
        auto p = path_names(c.attribute("path").value()), q = path_names(c.child("macro").attribute("path").value());
        if (p.size() < 2 || q.size() < 2) continue;
        auto is = [](const std::vector<std::string>& n, const SectorPlace& s) { return same(n[0], s.cluster_connection) && same(n[1], s.sector_connection); };
        if ((is(p, a) && is(q, b)) || (is(p, b) && is(q, a))) throw MessageError({L("A gate joins these two already."), {}});
    }
}
void connect(Editor& e, const std::string& name, const std::string& path_a, const std::string& path_b) {
    auto c = e.galaxy().append_child("connection");
    c.append_attribute("name").set_value(name.c_str());
    c.append_attribute("ref").set_value("destination");
    c.append_attribute("path").set_value(("../" + path_a).c_str());
    auto m = c.append_child("macro");
    m.append_attribute("connection").set_value("destination");
    m.append_attribute("path").set_value(("../../../../../" + path_b).c_str());
}
}  // namespace

namespace {
pugi::xml_node identification_of(const pugi::xml_node& defaults, std::string_view macro) { return named(defaults, "dataset", "macro", macro).child("properties").child("identification"); }

// The star systems of the map: clusters with one number, one name and accelerators between them
class Systems {
public:
    Systems(const EntityStore& store, Editor& e) : e_(e), game_(store.document(kDefaultsFile, false)), store_(store) {
        const auto it = e.files.find(kGalaxyFile);
        if (it == e.files.end() || !it->second) held_ = store.document(kGalaxyFile);
        const auto root = held_ ? held_->document_element() : it->second->document_element();
        galaxy_ = root.find_child_by_attribute("macro", "class", "galaxy").child("connections");
        for (auto c : galaxy_.children("connection"))
            if (std::string_view(c.attribute("ref").value()) == "clusters") macros_[lower(c.attribute("name").value())] = c.child("macro").attribute("ref").value();
    }
    bool has(std::string_view cluster) const { return std::any_of(macros_.begin(), macros_.end(), [&](auto& m) { return same(m.second, cluster); }); }
    int first(std::string_view cluster) const { return identification_of(game_->document_element(), cluster).attribute("system").as_int(); }  // without the project
    std::vector<std::string> members(int system) {
        std::vector<std::string> out;
        for (auto& [connection, macro] : macros_)
            if (system && e_.system_of(macro) == system) out.push_back(macro);
        return out;
    }
    std::string name(std::string_view cluster) { return identification_of(e_.root(kDefaultsFile), cluster).attribute("name").value(); }

    // into the system `number` (0: none), with its name (empty: the one it has), and out of the one it was in
    void put(std::string_view cluster, int number, const std::string& with_name = {}) {
        const int was = e_.system_of(cluster);
        const auto before = members(was);
        std::set<std::string> names;  // of its old system
        for (auto& m : before)
            if (!same(m, cluster)) names.insert(name(m));
        const auto mine = name(cluster);
        write(cluster, number, names, with_name);
        fit(cluster);
        // one left alone in a system the mod started: that ends too
        if (const auto left = members(was); was != number && left.size() == 1 && first(left[0]) != was) write(left[0], first(left[0]), {mine}, {});
    }

    // The gates of these clusters: an accelerator where the other end is in the same system, a gate where it is not. Others, like the Terran
    // gate, are there for a reason
    void fit(std::string_view cluster) {
        for (auto c : galaxy_.children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "destination") continue;
            const auto from = cluster_at(c.attribute("path").value()), to = cluster_at(c.child("macro").attribute("path").value());
            if (same(from, cluster) || same(to, cluster)) fit(c);
        }
    }
    void fit(const pugi::xml_node& c) {
        const auto a = path_names(c.attribute("path").value()), b = path_names(c.child("macro").attribute("path").value());
        if (a.size() < 4 || b.size() < 4) return;
        const auto from = macros_.find(lower(a[0])), to = macros_.find(lower(b[0]));
        if (from == macros_.end() || to == macros_.end()) return;
        const int system = e_.system_of(from->second);
        const bool one = system && system == e_.system_of(to->second);
        for (auto& [macro, names] : {std::pair{from->second, a}, {to->second, b}}) {
            const std::string sector = named(e_.look(macro).child("connections"), "connection", "name", names[1]).child("macro").attribute("ref").value();
            const std::string zone = named(e_.look(sector).child("connections"), "connection", "name", names[2]).child("macro").attribute("ref").value();
            const auto now = lower(named(e_.look(zone).child("connections"), "connection", "name", names[3]).child("macro").attribute("ref").value());
            if ((one ? now != kGate : !now.starts_with(kAccelerators)) || e_.chosen_gate(zone, names[3])) continue;
            named(e_.macro(zone).child("connections"), "connection", "name", names[3]).child("macro").attribute("ref").set_value(one ? kAccelerator : kGate);
        }
    }
    std::string cluster_at(std::string_view path) const {
        const auto names = path_names(path);
        const auto it = names.empty() ? macros_.end() : macros_.find(lower(names[0]));
        return it == macros_.end() ? std::string() : it->second;
    }
    void fit_changed() {
        for (auto& [connection, macro] : macros_)
            if (e_.system_of(macro) != first(macro)) fit(macro);
    }

private:
    void write(std::string_view cluster, int number, const std::set<std::string>& names, const std::string& with_name) {
        auto p = named(e_.root(kDefaultsFile), "dataset", "macro", cluster).child("properties");
        if (!p) p = e_.dataset(std::string(cluster));
        auto id = p.child("identification") ? p.child("identification") : p.prepend_child("identification");
        auto set = [&](const char* key, const char* value) { (id.attribute(key) ? id.attribute(key) : id.append_attribute(key)).set_value(value); };
        const std::string shown = id.attribute("name").value();
        // the name that came with the old system goes with it: the game's own back
        if (const auto own = identification_of(game_->document_element(), cluster).attribute("name"); names.contains(shown) && !e_.own_place(cluster)) {
            if (own) set("name", own.value());
            else id.remove_attribute("name");
        }
        // (the game gives each of them the same name under a text of its own: that stays)
        if (!with_name.empty() && store_.readable(with_name, kEnglish) != store_.readable(id.attribute("name").value(), kEnglish)) set("name", with_name.c_str());
        if (number) set("system", std::to_string(number).c_str());
        else id.remove_attribute("system");
        if (!id.first_attribute() && !id.first_child()) p.remove_child(id);
    }

    Editor& e_;
    std::shared_ptr<const pugi::xml_document> game_, held_;
    const EntityStore& store_;
    pugi::xml_node galaxy_;
    std::map<std::string, std::string> macros_;  // of the clusters on the map, by their connections
};
}  // namespace

namespace {
void fit_gate(const EntityStore& store, Editor& e, const std::vector<std::string>& path) {
    Systems systems(store, e);
    for (auto c : e.galaxy_read().children("connection"))
        for (auto end : {c.attribute("path").value(), c.child("macro").attribute("path").value()})
            if (const auto p = path_names(end); p.size() >= 4 && std::equal(path.begin(), path.end(), p.begin(), [](auto& x, auto& y) { return same(x, y); })) return systems.fit(c);
}

// A gate of `here` leads to another sector: the gate stays, its other end goes as when it is taken out, and gets one there
void lead_gate(const EntityStore& store, Editor& e, const SectorPlace& here, const SectorPlan::Spot& gate, const SectorPlace& to) {
    if (same(here.cluster_connection, to.cluster_connection)) throw MessageError({L("Sectors of one cluster are joined by superhighways, not by gates."), {}});
    const std::string mine = here.cluster_connection + "/" + here.sector_connection + "/" + gate.id;
    auto g = e.galaxy();
    check_gate(g, here, to);
    auto c = gate.link.empty() ? pugi::xml_node() : named(g, "connection", "name", gate.link);
    const auto first = path_names(c.attribute("path").value());
    const bool begins = !c || (first.size() >= 4 && same(first[0], here.cluster_connection) && same(first[1], here.sector_connection) && same(first[2] + "/" + first[3], gate.id));
    if (c) {
        const std::string other = begins ? c.child("macro").attribute("path").value() : c.attribute("path").value();
        e.drop_gate_end(other, {}, c);
        e.object_back(other);
    }
    std::string sector_base = to.sector;
    if (lower(sector_base).ends_with("_macro")) sector_base.resize(sector_base.size() - 6);
    std::string name;
    for (int k = 1;; ++k)
        if (name = e.mark() + "_gate" + std::to_string(k); !named(g, "connection", "name", name) && !e.look("Zone_" + name + "b_" + sector_base + "_macro")) break;
    const auto there = e.gate(to, here, name, "b");
    if (!c) return void(connect(e, name, mine, there));
    auto path = begins ? c.child("macro").attribute("path") : c.attribute("path");
    path.set_value(((begins ? "../../../../../" : "../") + there).c_str());
    Systems(store, e).fit(c);
}
}  // namespace

EditedFiles reset_gate(const EntityStore& store, std::string_view connection, std::string_view field, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    const auto galaxy_before = store.document(kGalaxyFile, false);
    const auto was = named(galaxy_before->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections"), "connection", "name", connection);
    auto now = named(e.galaxy(), "connection", "name", connection);
    if (!was || !now) throw Error("no gate of the game: " + std::string(connection));
    const bool leads = field.empty() || field == "path" || field == "to";
    if (leads && !xml_equal(was, now)) {
        for (auto [a, b] : {std::pair{now.attribute("path"), was.attribute("path")}, {now.child("macro").attribute("path"), was.child("macro").attribute("path")}})
            if (!same(a.value(), b.value())) {
                const std::string gone = a.value();
                a.set_value(b.value());  // (first: else the end would still be in use)
                e.drop_gate_end(gone, {}, now);
            }
        put_back_gate_ends(store, was, e.files);
    }
    for (auto end : {was.attribute("path").value(), was.child("macro").attribute("path").value()})
        if (leads || field == "model") e.object_back(end);
    Systems(store, e).fit(named(e.galaxy(), "connection", "name", connection));
    return std::move(e.files);
}

std::vector<GateChange> gates_with_other_model(const EntityStore& store) {
    std::vector<GateChange> out;
    if (store.project().empty() || !store.game().opens(kGalaxyFile)) return out;
    Editor e(store, true);
    const auto g = e.galaxy_read();
    for (auto c : g.children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "destination") continue;
        for (auto end : {c.attribute("path").value(), c.child("macro").attribute("path").value()}) {
            const auto names = path_names(end);
            if (names.size() < 4) continue;
            const auto zone = e.zone_at(names), file = e.file_of(zone);
            if (file.empty() || store.own_file(file)) continue;
            const auto before = store.document(file, false);
            const std::string was = named(named(before->document_element(), "macro", "name", zone).child("connections"), "connection", "name", names[3]).child("macro").attribute("ref").value();
            const std::string now = e.gate_at(zone, names[3]).child("macro").attribute("ref").value();
            if (was.empty() || now.empty() || same(was, now) || (!is_special(was) && !e.chosen_gate(zone, names[3]))) continue;
            out.push_back({c.attribute("name").value(), zone, names[3], was, now});
        }
    }
    return out;
}

std::vector<std::string> gates_that_look_like(const EntityStore& store, std::string_view model, int lang) {
    std::vector<std::string> out;
    if (!store.game().opens(kGalaxyFile)) return out;
    Editor e(store, true);
    std::set<std::string> found;
    for (auto c : e.galaxy_read().children("connection")) {
        if (std::string_view(c.attribute("ref").value()) != "destination") continue;
        for (auto end : {c.attribute("path").value(), c.child("macro").attribute("path").value()}) {
            const auto names = path_names(end);
            if (names.size() >= 4 && same(e.gate_at(e.zone_at(names), names[3]).child("macro").attribute("ref").value(), model)) found.insert(c.attribute("name").value());
        }
    }
    if (const auto* kind = found.empty() ? nullptr : find_entity_kind("gate"))
        for (auto& g : store.list(*kind, lang))
            if (found.erase(g.id)) out.push_back(g.name.empty() ? g.id : g.name);
    out.insert(out.end(), found.begin(), found.end());
    return out;
}

EditedFiles set_system(const EntityStore& store, std::string_view cluster, std::string_view with) {
    Editor e(store);
    Systems systems(store, e);
    for (auto name : {cluster, with})
        if (!name.empty() && !systems.has(name)) throw Error("no cluster " + std::string(name) + " on the map");
    if (same(cluster, with)) throw Error("a cluster cannot join itself");
    const int was = e.system_of(cluster);
    int number = with.empty() ? 0 : e.system_of(with);
    if (with.empty() && !was) return {};
    if (number && number == was) throw MessageError({L("These two are one system already."), {}});
    if (!with.empty() && !number) {
        std::set<int> taken;
        for (auto d : e.root(kDefaultsFile).children("dataset")) taken.insert(d.child("properties").child("identification").attribute("system").as_int());
        // from the name, so that two mods hardly take the same one (the game's go up to 730)
        std::uint32_t h = 2166136261u;
        for (char c : e.mark() + "/" + lower(with)) h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
        for (number = 100'000 + static_cast<int>(h % 800'000); taken.contains(number);) ++number;
        systems.put(with, number);
    }
    systems.put(cluster, number, with.empty() ? std::string() : systems.name(with));
    return std::move(e.files);
}

bool system_changed(const EntityStore& store, std::string_view cluster) {
    if (store.project().empty()) return false;
    auto number = [&](bool with) { return identification_of(store.document(kDefaultsFile, with)->document_element(), cluster).attribute("system").as_int(); };
    return number(true) != number(false);
}

EditedFiles reset_system(const EntityStore& store, std::string_view cluster, EditedFiles start) {
    Editor e(store);
    e.files = std::move(start);
    Systems systems(store, e);
    systems.put(cluster, systems.first(cluster));
    return std::move(e.files);
}

void fit_gates(const EntityStore& store, EditedFiles& files) {
    Editor e(store);
    e.files = std::move(files);
    Systems(store, e).fit_changed();
    files = std::move(e.files);
}

std::string system_text(const EntityStore& store, std::string_view cluster, int lang, bool with_project) {
    const auto defaults = store.document(kDefaultsFile, with_project), galaxy = store.document(kGalaxyFile, with_project);
    auto number = [&](std::string_view macro) { return identification_of(defaults->document_element(), macro).attribute("system").as_int(); };
    const int system = number(cluster);
    std::string out;
    if (!system) return out;
    Editor e(store, true);
    for (auto c : galaxy->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections").children("connection")) {
        const std::string macro = c.child("macro").attribute("ref").value();
        if (std::string_view(c.attribute("ref").value()) != "clusters" || same(macro, cluster) || number(macro) != system) continue;
        // (the clusters of a system share their name: the first sector tells them apart)
        const std::string sector = e.look(macro).child("connections").find_child_by_attribute("connection", "ref", "sectors").child("macro").attribute("ref").value();
        const auto name = store.readable(identification_of(defaults->document_element(), sector).attribute("name").value(), lang);
        out += (out.empty() ? "" : ", ") + (name.empty() ? macro : name);
    }
    return out;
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
    e.place_region(list, name, place, region);
    return {std::move(e.files), name, {}};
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
    return {std::move(e.files), id, {}};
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
    if (store.exists(kJobsFile))
        for (auto j : store.document(kJobsFile)->document_element().children("job"))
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
    if (!e.own_place(macro)) {
        // defaults the project added for a place that is nowhere, as copies of a cluster or sector once were: they go alone
        const auto game = store.document(kDefaultsFile, false);
        if (e.file_of(macro).empty() && !named(game->document_element(), "dataset", "macro", macro))
            if (auto list = e.root(kDefaultsFile); auto d = named(list, "dataset", "macro", macro)) {
                list.remove_child(d);
                return std::move(e.files);
            }
        throw Error(std::string(macro) + " is not of this mod: only what it added can be taken out");
    }
    auto m = e.look(macro);
    if (std::string_view(m.attribute("class").value()) == "sector") {
        const auto at = e.find_sector(macro);
        // what the project placed around it, else it would belong to the next sector from now on
        const auto all = regions_of(e, find_template(e, macro));
        std::vector<std::string> around;
        for (auto r : all)
            if (const auto name = lower(r.attribute("name").value()); e.own_place(at.cluster) || name.starts_with(e.mark() + "_field") || name.starts_with(e.mark() + "_region")) around.push_back(name);
        e.drop_sector(at.sector);
        for (auto& name : around) {
            auto regions = e.macro(at.cluster).child("connections");
            regions.remove_child(named(regions, "connection", "name", name));
        }
        auto list = e.macro(at.cluster).child("connections");
        list.remove_child(named(list, "connection", "name", at.sector_connection));
        return std::move(e.files);
    }
    std::vector<std::string> sectors;
    for (auto c : m.child("connections").children("connection"))
        if (std::string_view(c.attribute("ref").value()) == "sectors") sectors.push_back(c.child("macro").attribute("ref").value());
    for (auto& s : sectors) e.drop_sector(s);
    // (some are sent to the cluster as a whole)
    e.drop_stations(std::string(macro), {});
    e.drop_jobs(std::string(macro), {});
    auto g = e.galaxy();
    for (auto c : g.children("connection"))
        if (same(c.child("macro").attribute("ref").value(), macro)) {
            g.remove_child(c);
            break;
        }
    if (e.system_of(macro)) Systems(store, e).put(macro, 0);  // (another one of the system may be left alone)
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
    if (any) {
        const auto before = store.document(kGodFile, false);
        for (auto s : e.root(kGodFile).select_nodes("*/*[location]")) {
            if (!stands_there(s.node())) continue;
            // (one the project moved here is not of this cluster: put_back_with_cluster would not bring it back)
            const std::string id = s.node().attribute("id").value();
            if (const auto was = named(before->document_element().child(s.node().parent().name()), s.node().name(), "id", id); was && !stands_there(was))
                throw MessageError({L("The game's station %1 was moved there: take that back first."), {id}});
            s.node().parent().remove_child(s.node());
        }
    }
    return done();
}

bool only_map_additions(const EntityStore& store, const std::string& path, std::vector<MapAddition>& regions, std::vector<std::string>& skies) {
    if (path == kHighwayLooks) {  // (an own look is told by the highways that have it)
        auto doc = std::make_unique<pugi::xml_document>();
        doc->reset(*store.document(path));
        const auto prefix = Editor(store).mark() + "_highway";
        for (auto list : doc->document_element().children())
            for (auto c = list.first_child(); c;) {
                const auto next = c.next_sibling();
                if (lower(c.attribute("id").value()).starts_with(prefix)) list.remove_child(c);
                c = next;
            }
        return xml_equal(doc->document_element(), store.document(path, false)->document_element());
    }
    if (path.find("maps/") == std::string::npos || !store.exists(path)) return false;
    const std::string mark = Editor(store).mark();
    pugi::xml_document now;
    now.reset(*store.document(path));
    for (auto m : now.document_element().children("macro")) {
        auto list = m.child("connections");
        for (auto c = list.first_child(); c;) {
            auto next = c.next_sibling();
            const std::string name = lower(c.attribute("name").value()), ref = c.attribute("ref").value();
            const bool ours = (ref == "zones" && (name.starts_with("zone_" + mark + "_gate") || name.starts_with("zone_" + mark + "_way"))) || (ref == "sechighways" && name.starts_with(mark + "_way")) || (ref == "regions" && (name.starts_with(mark + "_region") || name.starts_with(mark + "_field"))) ||
                              (ref == "sectors" && store.own_file([&] {
                                   auto found = store.index().macros.resolve(c.child("macro").attribute("ref").value());
                                   return found ? found->path : std::string();
                               }()));
            if (ours && ref == "regions" && !name.starts_with(mark + "_field"))  // (a field is told by the sector's resources)
                regions.push_back({c.attribute("name").value(), m.attribute("name").value(),
                                   c.child("macro").child("properties").child("region").attribute("ref").value()});
            if (ours) list.remove_child(c);
            c = next;
        }
    }
    // (a gate that is gone is told by its connection in the galaxy)
    pugi::xml_document before;
    before.reset(*store.document(path, false));
    // (what a change of the star systems made of the gates is told by the clusters)
    bool systems = false;
    for (auto d : store.document(kDefaultsFile)->document_element().children("dataset"))
        if (d.child("properties").child("identification").attribute("system") && system_changed(store, d.attribute("macro").value())) systems = true;
    for (auto d : store.document(kDefaultsFile, false)->document_element().children("dataset"))
        if (d.child("properties").child("identification").attribute("system") && system_changed(store, d.attribute("macro").value())) systems = true;
    // (what became of superhighways is told by their clusters, of the models of gates by the gates)
    std::set<std::string> ways;
    Editor reader(store, true);
    for (auto& cluster : clusters_with_other_ways(store)) {
        const auto then = ways_before(store, reader, cluster);
        for (auto& w : other_ways(then, Highways(reader, cluster).all()))
            for (auto& l : w.lanes) ways.insert({lower(l.connection), lower(l.macro), lower(l.from.zone), lower(l.to.zone)});
    }
    std::set<std::string> looked;
    if (path.find("highways") != path.npos)
        for (auto& one : Looks(store, reader).all({}, kEnglish))
            if (!alike(one.look.now, one.look.was))
                for (auto& m : one.macros) looked.insert(lower(m));
    const auto models = gates_with_other_model(store);
    // (a gate that leads elsewhere is told by its connection, too)
    std::set<std::string> led;
    if (path != kGalaxyFile) {
        const auto galaxy = store.document(kGalaxyFile, false);
        const auto list = galaxy->document_element().find_child_by_attribute("macro", "class", "galaxy").child("connections");
        for (auto c : reader.galaxy_read().children("connection"))
            if (const auto was = named(list, "connection", "name", c.attribute("name").value()); was && std::string_view(c.attribute("ref").value()) == "destination" && !xml_equal(was, c))
                for (auto end : {c.attribute("path").value(), c.child("macro").attribute("path").value()})
                    if (const auto names = path_names(end); names.size() >= 4) led.insert(lower(reader.zone_at(names)) + "/" + lower(names[3]));
    }
    for (auto m = before.document_element().child("macro"); m;) {
        const auto next = m.next_sibling("macro");
        if (std::string_view(m.attribute("class").value()) == "highway" && ways.contains(lower(m.attribute("name").value()))) {
            now.document_element().remove_child(named(now.document_element(), "macro", "name", m.attribute("name").value()));
            before.document_element().remove_child(m);
        } else if (std::string_view(m.attribute("class").value()) == "highway")  // (what a highway looks like is told by itself)
            if (auto other = named(now.document_element(), "macro", "name", m.attribute("name").value()); looked.contains(lower(m.attribute("name").value())))
                for (auto x : {m, other}) x.child("properties").remove_child("configuration");
        m = next;
    }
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
            if (std::string_view(c.attribute("ref").value()) == "gates") {
                const auto still = named(left, "connection", "name", c.attribute("name").value());
                auto was = c.child("macro").attribute("ref");
                const auto is = still.child("macro").attribute("ref");
                auto known = [](const pugi::xml_attribute& a) { return lower(a.value()) == kGate || lower(a.value()).starts_with(kAccelerators); };
                if (!still) list.remove_child(c);
                else if (((systems || led.contains(lower(m.attribute("name").value()) + "/" + lower(c.attribute("name").value()))) && known(was) && known(is)) || std::any_of(models.begin(), models.end(), [&](auto& g) { return same(g.zone, m.attribute("name").value()) && same(g.gate, c.attribute("name").value()); })) was.set_value(is.value());
            } else if (c.attribute("name") && ways.contains(lower(c.attribute("name").value()))) {
                left.remove_child(named(left, "connection", "name", c.attribute("name").value()));
                list.remove_child(c);
            }
            c = next;
        }
    }
    return xml_equal(now.document_element(), before.document_element());
}

}  // namespace x4
