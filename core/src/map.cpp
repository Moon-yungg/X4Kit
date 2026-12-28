#include "x4/entity.h"
#include "x4/map.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "x4/error.h"

namespace x4 {

namespace {

// macro and connection names compare without case (docs/formats/index.md; the DLCs mix both)
std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

pugi::xml_node position(const pugi::xml_node& connection) { return connection.child("offset").child("position"); }

// "../Cluster_01_connection/Cluster_01_Sector001_connection/Zone..." -> the names, without the ".."
std::vector<std::string> path_names(std::string_view path) {
    std::vector<std::string> out;
    for (std::size_t p = 0; p <= path.size();) {
        auto end = path.find('/', p);
        if (end == std::string_view::npos) end = path.size();
        auto part = path.substr(p, end - p);
        if (!part.empty() && part != "..") out.push_back(lower(part));
        p = end + 1;
    }
    return out;
}

class Reader {
public:
    Reader(const AssetIndex& index, const OpenXml& open, const std::function<std::string(std::string_view)>& readable)
        : index_(index), open_(open), readable_(readable) {}

    GalaxyMap read(std::string_view galaxy) {
        auto root = macro(galaxy);
        if (!root) throw Error("the galaxy " + std::string(galaxy) + " is not in the game");
        read_defaults();
        for (auto c : root.child("connections").children("connection"))
            if (std::string_view(c.attribute("ref").value()) == "clusters") read_cluster(c);
        for (auto c : root.child("connections").children("connection")) {
            if (std::string_view(c.attribute("ref").value()) != "destination") continue;
            auto a = gate_sector(c.attribute("path").value()), b = gate_sector(c.child("macro").attribute("path").value());
            if (a && b) map_.links.push_back({c.attribute("name").value(), *a, *b, false, is_accelerator(*a, c.attribute("path").value()), end_at(*a, path_names(c.attribute("path").value()), 2),
                                                    end_at(*b, path_names(c.child("macro").attribute("path").value()), 2)});
            else map_.notes.push_back(std::string("gate ") + c.attribute("name").value() + ": an end is not in a sector of the map");
        }
        read_owners();
        return std::move(map_);
    }

private:
    pugi::xml_node macro(std::string_view name) {
        const auto m = index_.macros.resolve(std::string(name));
        if (!m || !m->exists) return {};
        if (auto n = macro_in(m->path, name)) return n;
        // the index sends some to a file without them, a "zone*" of a DLC over the game's: the game still has them (index.cpp, find_macro)
        if (m->path.find("maps/xu_ep2_universe/") != std::string::npos)
            for (auto& e : index_.macros.entries())
                if (e.exists && e.path != m->path && e.path.find("maps/xu_ep2_universe/") != std::string::npos)
                    if (auto n = macro_in(e.path, name)) return n;
        return {};
    }
    pugi::xml_node macro_in(const std::string& path, std::string_view name) {
        auto& file = files_[path];
        if (!file.doc) {
            try {
                file.doc = open_(path);
            } catch (const Error& e) {
                map_.notes.push_back(path + ": " + e.what());
                file.doc = std::make_shared<pugi::xml_document>();
            }
            for (auto n : file.doc->document_element().children("macro")) file.macros.emplace(lower(n.attribute("name").value()), n);
        }
        auto it = file.macros.find(lower(name));
        return it == file.macros.end() ? pugi::xml_node() : it->second;
    }

    void read_defaults() {
        defaults_doc_ = open_("libraries/mapdefaults.xml");
        for (auto d : defaults_doc_->document_element().children("dataset"))
            defaults_.emplace(lower(d.attribute("macro").value()), d.child("properties"));
        try {  // (before 9.00 it says something else, and nothing of this)
            const auto yields = open_("libraries/regionyields.xml");
            for (auto y : yields->document_element().child("yields").children("yield"))
                for (auto w : y.children("ware"))
                    holds_[lower(y.attribute("id").value()) + "/" + lower(w.attribute("id").value())] = {w.attribute("yield").as_double(), w.attribute("respawndelay").as_double()};
            for (auto g : yields->document_element().child("gatherspeeds").children("gatherspeed")) speeds_[lower(g.attribute("id").value())] = g.attribute("factor").as_double();
        } catch (const Error&) {
        }
        regions_doc_ = open_("libraries/region_definitions.xml");
        for (auto r : regions_doc_->document_element().children("region")) regions_.emplace(lower(r.attribute("name").value()), r);
    }

    std::string name_of(const std::string& macro_name) {
        auto it = defaults_.find(lower(macro_name));
        std::string raw = it == defaults_.end() ? "" : it->second.child("identification").attribute("name").value();
        auto name = raw.empty() ? std::string() : readable_(raw);
        return name.empty() ? macro_name : name;
    }

    void add_region(MapSector& s, std::string_view region, std::string_view connection = {}) {
        auto it = regions_.find(lower(region));
        if (it == regions_.end()) return;
        for (auto r : it->second.child("resources").children("resource"))
            s.resources.push_back({r.attribute("ware").value(), r.attribute("yield").value(), it->second.attribute("name").value(), std::string(connection)});
    }

    void read_cluster(const pugi::xml_node& c) {
        MapCluster cluster;
        cluster.connection = c.attribute("name").value();
        cluster.macro = c.child("macro").attribute("ref").value();
        cluster.name = name_of(cluster.macro);
        if (auto it = defaults_.find(lower(cluster.macro)); it != defaults_.end()) cluster.system = it->second.child("identification").attribute("system").as_int();
        cluster.x = position(c).attribute("x").as_double();
        cluster.z = position(c).attribute("z").as_double();
        auto m = macro(cluster.macro);
        if (!m) map_.notes.push_back("cluster " + cluster.macro + " has no macro");
        const auto connection = lower(cluster.connection);
        for (auto n : m.child("connections").children("connection")) {
            if (std::string_view(n.attribute("ref").value()) != "sectors") continue;
            MapSector s;
            s.macro = n.child("macro").attribute("ref").value();
            s.name = name_of(s.macro);
            s.x = position(n).attribute("x").as_double();
            s.z = position(n).attribute("z").as_double();
            // a cluster of one sector often says it in the sector's place (Kingdom End, every sector of the Star Wars mod)
            const auto own = defaults_.find(lower(s.macro)), around = defaults_.find(lower(cluster.macro));
            auto area = [&](const char* key) {
                for (auto& of : {own, around})
                    if (of != defaults_.end())
                        if (auto a = of->second.child("area").attribute(key)) return a.as_double();
                return 0.0;
            };
            s.sunlight = area("sunlight"), s.economy = area("economy"), s.security = area("security");
            if (auto it = own; it != defaults_.end()) {
                for (auto r : it->second.child("resourceareas").children("resourcearea")) {
                    MapResource area_of{get_path(r, "@ref#1").value_or(""), get_path(r, "@ref#2").value_or(""), "", "", get_path(r, "@ref#3").value_or("")};
                    area_of.amount = r.attribute("amount").as_int(1);
                    if (auto y = holds_.find(lower(area_of.yield) + "/" + lower(area_of.ware)); y != holds_.end()) std::tie(area_of.holds, area_of.respawn) = y->second;
                    if (auto g = speeds_.find(lower(area_of.speed)); g != speeds_.end()) area_of.factor = g->second;
                    if (!area_of.ware.empty()) s.resources.push_back(std::move(area_of));
                }
            }
            add_region(s, "globalregion_" + s.macro);  // placed by its name alone (region_definitions.xml says so)
            sector_by_connection_[connection + "/" + lower(n.attribute("name").value())] = s.macro;
            places_[lower(s.macro)] = lower(s.macro);
            for (auto z : macro(s.macro).child("connections").children("connection"))
                if (std::string_view(z.attribute("ref").value()) == "zones")
                    places_[lower(z.child("macro").attribute("ref").value())] = lower(s.macro),
                    zones_[lower(z.child("macro").attribute("ref").value())] = {position(z).attribute("x").as_double(), position(z).attribute("z").as_double()};
            cluster.sectors.push_back(std::move(s));
        }
        if (!cluster.sectors.empty()) places_[lower(cluster.macro)] = lower(cluster.sectors[0].macro);
        for (auto n : m.child("connections").children("connection")) {
            std::string_view ref = n.attribute("ref").value();
            if (ref == "regions" && !cluster.sectors.empty()) {
                // regions hang on the cluster: the nearest sector is the one they lie in
                auto p = position(n);
                const double x = p.attribute("x").as_double(), z = p.attribute("z").as_double();
                auto near = std::min_element(cluster.sectors.begin(), cluster.sectors.end(), [&](auto& a, auto& b) {
                    auto d = [&](const MapSector& s) { return (s.x - x) * (s.x - x) + (s.z - z) * (s.z - z); };
                    return d(a) < d(b);
                });
                add_region(*near, n.child("macro").child("properties").child("region").attribute("ref").value(), n.attribute("name").value());
            } else if (ref == "sechighways") {
                std::string from, to;
                MapLink::End from_at, to_at;
                for (auto e : n.child("macro").child("connections").children("connection")) {
                    auto names = path_names(e.child("macro").attribute("path").value());
                    auto it = names.empty() ? sector_by_connection_.end() : sector_by_connection_.find(connection + "/" + names[0]);
                    if (it == sector_by_connection_.end()) continue;
                    const bool entry = std::string_view(e.attribute("ref").value()) == "entrypoint";
                    (entry ? from : to) = it->second, (entry ? from_at : to_at) = end_at(it->second, names, 1);
                }
                // each direction is a highway of its own: one line for both
                if (!from.empty() && !to.empty() && from != to && highways_.insert(std::minmax(from, to)).second)
                    map_.links.push_back({n.attribute("name").value(), from, to, true, false, from_at, to_at});
            }
        }
        map_.clusters.push_back(std::move(cluster));
    }

    std::optional<std::string> gate_sector(std::string_view path) const {
        auto names = path_names(path);
        if (names.size() < 2) return std::nullopt;
        auto it = sector_by_connection_.find(names[0] + "/" + names[1]);
        return it == sector_by_connection_.end() ? std::nullopt : std::optional(it->second);
    }

    // where in its sector: the zone's place and the gate's in it (zones are not turned)
    MapLink::End end_at(const std::string& sector, const std::vector<std::string>& names, std::size_t first) {
        MapLink::End at;
        auto in = macro(sector);
        for (auto i = first; i < names.size() && i < first + 2 && in; ++i) {
            const auto list = in.child("connections");
            in = {};
            for (auto c : list.children("connection")) {
                if (lower(c.attribute("name").value()) != names[i]) continue;
                at.x += position(c).attribute("x").as_double(), at.z += position(c).attribute("z").as_double();
                if (i == first) in = macro(c.child("macro").attribute("ref").value());
                break;
            }
        }
        return at;
    }

    // the object at a gate's end; the game's own say it of themselves
    bool is_accelerator(const std::string& sector, std::string_view path) {
        const auto names = path_names(path);
        auto inner = [&](const pugi::xml_node& m, const std::string& name) {
            for (auto c : m.child("connections").children("connection"))
                if (lower(c.attribute("name").value()) == name) return macro(c.child("macro").attribute("ref").value());
            return pugi::xml_node();
        };
        return names.size() >= 4 && inner(inner(macro(sector), names[2]), names[3]).child("properties").child("gate").attribute("accelerator").as_bool();
    }

    void read_owners() {
        // whose stations stand there when a normal game starts; a defence station claims a sector, so it counts most
        std::map<std::string, std::map<std::string, int>> weight;
        std::map<std::string, std::vector<MapStation>> placed;
        auto god = open_("libraries/god.xml");
        for (auto list : god->document_element().children("stations"))
            for (auto s : list.children("station")) {
                std::string owner = s.attribute("owner").value();
                auto place = places_.find(lower(s.child("location").attribute("macro").value()));
                if (owner.empty() || owner == "player" || place == places_.end()) continue;
                bool special = false;
                for (auto q : s.child("quotas").children("quota")) special |= static_cast<bool>(q.attribute("gamestart"));
                if (special) continue;
                // most are of type "factory", shipyards as well: the tags of the wanted design say more
                std::string_view tags = s.child("station").child("select").attribute("tags").value();
                std::string type = s.attribute("type").value();
                for (auto k : {"shipyard", "wharf", "equipmentdock", "defence", "tradestation", "piratebase"})
                    if (tags.contains(k)) type = std::string_view(k) == "tradestation" ? "tradingstation" : k;
                MapStation station{s.attribute("id").value(), owner, type};
                const auto zone = zones_.find(place->first);
                if (const auto p = s.child("position"); p || zone != zones_.end()) {
                    station.placed = true;
                    station.x = p.attribute("x").as_double(), station.z = p.attribute("z").as_double();
                    if (zone != zones_.end()) station.x += zone->second.x, station.z += zone->second.z;
                }
                placed[place->second].push_back(std::move(station));
                if (owner == "ownerless" || owner == "civilian") continue;  // landmarks and the like claim nothing
                weight[place->second][owner] += tags.contains("defence") ? 10 : 1;
            }
        std::set<std::string> owners;
        for (auto& c : map_.clusters)
            for (auto& s : c.sectors) {
                s.stations = std::move(placed[lower(s.macro)]);
                auto it = weight.find(lower(s.macro));
                if (it == weight.end()) continue;
                s.owner = std::max_element(it->second.begin(), it->second.end(), [](auto& a, auto& b) { return a.second < b.second; })->first;
                owners.insert(s.owner);
            }
        read_factions(owners);
    }

    void read_factions(const std::set<std::string>& owners) {
        auto colors = open_("libraries/colors.xml");
        std::map<std::string_view, pugi::xml_node> color;
        std::map<std::string_view, std::string_view> mapping;
        for (auto n : colors->document_element().child("colors").children("color")) color.emplace(n.attribute("id").value(), n);
        for (auto n : colors->document_element().child("mappings").children("mapping"))
            mapping.emplace(n.attribute("id").value(), n.attribute("ref").value());
        auto factions = open_("libraries/factions.xml");
        for (auto f : factions->document_element().children("faction")) {
            if (!owners.contains(f.attribute("id").value())) continue;
            MapFaction out;
            out.id = f.attribute("id").value();
            out.name = readable_(f.attribute("name").value());
            // the colour as written in place (<color r="0" g="85" b="255"/>, as the Star Wars mod does), else by reference
            if (auto own = f.child("color"); own.attribute("r") || own.attribute("g") || own.attribute("b")) {
                auto part = [&](const char* k) { return static_cast<std::uint8_t>(std::clamp(own.attribute(k).as_int(), 0, 255)); };
                out.r = part("r"), out.g = part("g"), out.b = part("b");
                map_.factions.push_back(std::move(out));
                continue;
            }
            std::string_view ref = f.child("color").attribute("ref").value();
            for (int hops = 0; hops < 8 && mapping.contains(ref); ++hops) ref = mapping[ref];
            if (auto c = color.find(ref); c != color.end()) {
                auto part = [&](const char* k) { return static_cast<std::uint8_t>(std::clamp(c->second.attribute(k).as_int(), 0, 255)); };
                out.r = part("r"), out.g = part("g"), out.b = part("b");
            }
            map_.factions.push_back(std::move(out));
        }
    }

    struct File {
        std::shared_ptr<const pugi::xml_document> doc;
        std::map<std::string, pugi::xml_node> macros;
    };
    const AssetIndex& index_;
    const OpenXml& open_;
    const std::function<std::string(std::string_view)>& readable_;
    GalaxyMap map_;
    std::map<std::string, File> files_;
    std::shared_ptr<const pugi::xml_document> defaults_doc_, regions_doc_;
    std::map<std::string, pugi::xml_node> defaults_, regions_;
    std::map<std::string, std::string> sector_by_connection_;  // "cluster connection/sector connection" -> macro
    std::map<std::string, std::string> places_;                // sector, zone or cluster macro -> sector macro
    std::map<std::string, MapLink::End> zones_;                // zone macro -> its place in the sector
    std::set<std::pair<std::string, std::string>> highways_;
    std::map<std::string, std::pair<double, double>> holds_;  // "yield/ware" -> units of an area, minutes until the next
    std::map<std::string, double> speeds_;
};

}  // namespace

GalaxyMap load_map(const AssetIndex& index, const OpenXml& open, const std::function<std::string(std::string_view)>& readable,
                   std::string_view galaxy) {
    return Reader(index, open, readable).read(galaxy);
}

std::vector<GalaxyChoice> galaxies_of(const AssetIndex& index, const OpenXml& open) {
    std::map<std::string, int> used;
    std::shared_ptr<const pugi::xml_document> starts;
    try {
        starts = open("libraries/gamestarts.xml");
    } catch (const Error&) {  // a game without starts has its own galaxy all the same
    }
    if (starts)
        for (auto s : starts->select_nodes("//gamestart")) {
            // <gamestart><location galaxy="swi_galaxy_macro" sector="…">; one that names none is in the game's own
            std::string g = s.node().child("location").attribute("galaxy").value();
            if (g.empty()) g = s.node().attribute("galaxy").value();
            ++used[g.empty() ? std::string(kGalaxyMacro) : g];
        }
    std::vector<GalaxyChoice> out;
    for (auto& [macro, number] : used) {
        const auto m = index.macros.resolve(macro);
        if (!m) continue;
        // only whole galaxies: the tutorials and timelines bring tiny ones of a few clusters
        const auto doc = macro != kGalaxyMacro && m->exists ? open(m->path) : nullptr;
        if (macro == kGalaxyMacro || (doc && doc->select_nodes("/macros/macro/connections/connection[@ref='clusters']").size() >= 5)) out.push_back({macro, number});
    }
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.starts > b.starts; });
    return out;
}

std::string chosen_galaxy(const std::vector<GalaxyChoice>& all, std::string_view wanted) {
    // only what is offered: a choice remembered from another mod may name a galaxy no start uses now, which would be shown
    // all empty and, as the only one left to choose is another, without a way back
    for (auto& g : all)
        if (lower(g.macro) == lower(wanted)) return g.macro;
    return all.empty() ? std::string(kGalaxyMacro) : all.front().macro;
}

}  // namespace x4
