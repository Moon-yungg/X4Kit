#include "map.h"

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
    if (method != "map.get") throw x4::Error("unknown method " + method);
    auto own = [&](const std::string& macro) {
        auto m = index.macros.resolve(macro);
        return m && store.own_file(m->path);
    };
    auto map = x4::load_map(index, [&](const std::string& p) { return store.document(p); },
                            [&](std::string_view raw) { return store.readable(raw, lang); });
    json clusters = json::array(), links = json::array(), factions = json::array();
    for (auto& c : map.clusters) {
        json sectors = json::array();
        for (auto& s : c.sectors) {
            json resources = json::array();
            for (auto& r : s.resources) resources.push_back({{"ware", r.ware}, {"yield", r.yield}, {"region", r.region}, {"connection", r.connection}});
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
    return {{"clusters", clusters}, {"links", links}, {"factions", factions}, {"notes", map.notes}};
}

}  // namespace x4host
