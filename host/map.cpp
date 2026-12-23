#include "map.h"

#include <map>

#include <algorithm>
#include <cctype>

#include "x4/error.h"
#include "x4/map.h"
#include "x4/map_edit.h"

namespace x4host {

using nlohmann::json;

json handle_map(const x4::EntityStore& store, const x4::AssetIndex& index, const WriteFiles& write, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    auto text = [&](const char* key) { return params.value(key, std::string()); };
    auto made = [&](x4::MapEdit e) { return json{{"files", write(e.files)}, {"id", e.id}}; };
    if (method == "map.addCluster")
        return made(x4::add_cluster(store, {text("name"), params.value("x", 0.0), params.value("z", 0.0), text("like"), params.value("sunlight", 1.0),
                                            params.value("economy", 0.25), params.value("security", 0.5)}, lang));
    if (method == "map.addSector")
        return made(x4::add_sector(store, {text("cluster"), text("name"), params.value("sunlight", 1.0), params.value("economy", 0.25), params.value("security", 0.5)}, lang));
    if (method == "map.addGate") return made(x4::add_gate(store, text("from"), text("to")));
    if (method == "map.addRegion") return made(x4::add_region(store, text("sector"), text("region")));
    if (method == "map.ownRegion") return made(x4::own_region(store, text("cluster"), text("connection"), lang));
    if (method == "map.removeRegion") return write(x4::remove_region(store, text("cluster"), text("connection")));
    if (method != "map.get" && method != "map.members") throw x4::Error("unknown method " + method);
    auto own = [&](const std::string& macro) {
        auto m = index.macros.resolve(macro);
        return m && store.own_file(m->path);
    };
    // the galaxies the game starts use (a mod may bring its own: the Star Wars mod's swi_galaxy_macro), the most used first;
    // a start that names none is in the game's own
    std::map<std::string, int> used;
    if (auto starts = store.document("libraries/gamestarts.xml"))
        for (auto s : starts->select_nodes("//gamestart")) {
            // <gamestart><location galaxy="swi_galaxy_macro" sector="…">
            std::string g = s.node().child("location").attribute("galaxy").value();
            if (g.empty()) g = s.node().attribute("galaxy").value();
            ++used[g.empty() ? std::string(x4::kGalaxyMacro) : g];
        }
    // only whole galaxies: the tutorials and timelines bring tiny ones of a few clusters
    auto clusters_of = [&](const std::string& macro) {
        auto m = index.macros.resolve(macro);
        if (!m || !m->exists) return std::size_t(0);
        auto doc = store.document(m->path);
        return doc ? doc->select_nodes("/macros/macro/connections/connection[@ref='clusters']").size() : std::size_t(0);
    };
    std::erase_if(used, [&](auto& g) { return g.first != x4::kGalaxyMacro && clusters_of(g.first) < 5; });
    std::vector<std::pair<std::string, int>> galaxies(used.begin(), used.end());
    std::stable_sort(galaxies.begin(), galaxies.end(), [](auto& a, auto& b) { return a.second > b.second; });
    std::string galaxy = text("galaxy");
    if (galaxy.empty()) galaxy = galaxies.empty() ? std::string(x4::kGalaxyMacro) : galaxies.front().first;
    if (!index.macros.resolve(galaxy)) galaxy = x4::kGalaxyMacro;
    json choices = json::array();
    for (auto& [g, n] : galaxies)
        if (index.macros.resolve(g)) choices.push_back({{"macro", g}, {"starts", n}});
    if (method == "map.members") {
        // the clusters and sectors of that galaxy (lower case), for the lists beside the map: galaxy -> clusters -> sectors
        json clusters = json::array(), sectors = json::array();
        auto children = [&](const std::string& macro, const char* ref) {
            std::vector<std::string> out;
            auto m = index.macros.resolve(macro);
            if (!m || !m->exists) return out;
            if (auto doc = store.document(m->path))
                for (auto c : doc->select_nodes(("/macros/macro/connections/connection[@ref='" + std::string(ref) + "']/macro").c_str()))
                    if (std::string r = c.node().attribute("ref").value(); !r.empty()) out.push_back(r);
            return out;
        };
        auto lower = [](std::string s) {
            for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };
        for (auto& c : children(galaxy, "clusters")) {
            clusters.push_back(lower(c));
            for (auto& s : children(c, "sectors")) sectors.push_back(lower(s));
        }
        return {{"galaxy", galaxy}, {"clusters", clusters}, {"sectors", sectors}};
    }
    auto map = x4::load_map(index, [&](const std::string& p) { return store.document(p); },
                            [&](std::string_view raw) { return store.readable(raw, lang); }, galaxy);
    json clusters = json::array(), links = json::array(), factions = json::array();
    for (auto& c : map.clusters) {
        json sectors = json::array();
        for (auto& s : c.sectors) {
            json resources = json::array();
            for (auto& r : s.resources) resources.push_back({{"ware", r.ware}, {"yield", r.yield}, {"region", r.region}, {"connection", r.connection}, {"speed", r.speed}, {"amount", r.amount}});
            json stations = json::array();
            for (auto& p : s.stations) stations.push_back({{"id", p.id}, {"owner", p.owner}, {"type", p.type}});
            sectors.push_back({{"own", own(s.macro)}, {"macro", s.macro}, {"name", s.name}, {"x", s.x}, {"z", s.z}, {"sunlight", s.sunlight},
                               {"economy", s.economy}, {"security", s.security}, {"owner", s.owner}, {"stations", stations},
                               {"resources", resources}});
        }
        clusters.push_back({{"own", own(c.macro)}, {"connection", c.connection}, {"macro", c.macro}, {"name", c.name}, {"x", c.x}, {"z", c.z}, {"sectors", sectors}});
    }
    for (auto& l : map.links) links.push_back({{"name", l.name}, {"from", l.from}, {"to", l.to}, {"highway", l.highway}});
    for (auto& f : map.factions) factions.push_back({{"id", f.id}, {"name", f.name}, {"color", {f.r, f.g, f.b}}});
    // (adding to the map writes into the game's own galaxy only: map_edit.cpp)
    return {{"clusters", clusters}, {"links", links}, {"factions", factions}, {"notes", map.notes}, {"galaxy", galaxy},
            {"galaxies", choices}, {"editable", galaxy == x4::kGalaxyMacro},
            {"regions", std::atoi(store.game().game_version().c_str()) < 900}};
}

}  // namespace x4host
