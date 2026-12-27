#include "map.h"
#include "reports.h"

#include <map>

#include <algorithm>
#include <cctype>

#include "x4/error.h"
#include "x4/map.h"
#include "x4/map_edit.h"

namespace x4host {

using nlohmann::json;

json handle_map(const x4::EntityStore& store, const x4::AssetIndex& index, const WriteFiles& write, const MapHelp& help, const std::string& method,
                const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    auto text = [&](const char* key) { return params.value(key, std::string()); };
    auto made = [&](x4::MapEdit e) { return json{{"files", write(e.files)}, {"id", e.id}, {"sector", e.sector}}; };
    if (method == "map.addCluster")
        return made(x4::add_cluster(store, {text("name"), params.value("x", 0.0), params.value("z", 0.0), text("like"), params.value("sunlight", 1.0),
                                            params.value("economy", 0.25), params.value("security", 0.5)}, lang));
    if (method == "map.addSector")
        return made(x4::add_sector(store, {text("cluster"), text("name"), params.value("sunlight", 1.0), params.value("economy", 0.25), params.value("security", 0.5)}, lang));
    if (method == "map.template") {
        const auto t = x4::place_template(store, text("macro"), lang);
        auto named = [](const std::vector<x4::PlaceTemplate::Named>& list) {
            json out = json::array();
            for (auto& x : list) out.push_back({{"id", x.id}, {"name", x.name}});
            return out;
        };
        return {{"cluster", t.cluster}, {"name", t.name}, {"sky", {{"id", t.sky}, {"name", t.sky_name}}}, {"sectors", t.sectors}, {"regions", t.regions}, {"areas", t.areas},
                {"stations", named(t.stations)}, {"once", named(t.once)}, {"jobs", named(t.jobs)}};
    }
    if (method == "map.copyPlace")
        return made(x4::copy_place(store, text("macro"), {text("name"), params.value("x", 0.0), params.value("z", 0.0), text("like"), params.value("conditions", true),
                                                          params.value("resources", true), params.value("stations", false), params.value("jobs", false)}, lang));
    if (method == "map.sky") {
        const auto like = x4::sky_of(store, text("cluster"));
        return {{"like", like}, {"name", like.empty() ? "" : x4::sky_name(store, like, lang)}, {"changed", x4::sky_changed(store, text("cluster"))}};
    }
    if (method == "map.setSky") return write(x4::set_sky(store, text("cluster"), text("like")));
    if (method == "map.addGate") return made(x4::add_gate(store, text("from"), text("to")));
    if (method == "map.addRegion") return made(x4::add_region(store, text("sector"), text("region")));
    if (method == "map.addFields") return write(x4::settle_fields(store, text("sector")));
    if (method == "map.ownRegion") return made(x4::own_region(store, text("cluster"), text("connection"), lang));
    if (method == "map.removeRegion") return write(x4::remove_region(store, text("cluster"), text("connection")));
    if (method == "map.clusterUses") {
        const auto u = x4::cluster_uses(store, text("cluster"), lang);
        auto named = [](const std::vector<x4::ClusterUses::Named>& list) {
            json out = json::array();
            for (auto& x : list) out.push_back({{"id", x.id}, {"name", x.name}, {"kind", x.kind}});
            return out;
        };
        json out = {{"connection", u.connection}, {"macro", u.macro}, {"name", u.name}, {"owner", u.owner}, {"gates", u.gates}, {"neighbours", named(u.neighbours)}, {"own", named(u.own)}, {"cutOff", named(u.cut_off)},
                    {"stations", named(u.stations)}, {"jobs", named(u.jobs)}, {"begin", named(u.begin)}, {"starts", named(u.starts)}};
        // (the page asks again while the scripts are read, as for script.uses)
        const auto scripts = help.naming(u.keys, lang);
        if (!scripts) out["pending"] = true;
        out["scripts"] = json::array();
        if (scripts)
            for (auto& s : scripts->scripts) out["scripts"].push_back({{"id", s.script.id}, {"name", s.script.name}, {"nameKey", s.script.name_key}});
        return out;
    }
    if (method == "map.takeOutCluster") {
        const auto edit = x4::take_out_cluster(store, text("connection"), 0);
        for (auto& mod : edit.after) help.load_after(mod);  // (first: a patch before the other mod's would find nothing)
        return write(edit.files);
    }
    if (method != "map.get" && method != "map.members") throw x4::Error("unknown method " + method);
    auto own = [&](const std::string& macro) {
        auto m = index.macros.resolve(macro);
        return m && store.own_file(m->path);
    };
    auto open = [&](const std::string& p) { return store.document(p); };
    const auto galaxies = x4::galaxies_of(index, open);
    const auto galaxy = x4::chosen_galaxy(galaxies, text("galaxy"));
    json choices = json::array();
    for (auto& g : galaxies) choices.push_back({{"macro", g.macro}, {"starts", g.starts}});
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
    auto map = x4::load_map(index, open,
                            [&](std::string_view raw) { return store.readable(raw, lang); }, galaxy);
    json clusters = json::array(), links = json::array(), factions = json::array();
    const auto bare = x4::resources_without_field(store);
    for (auto& c : map.clusters) {
        json sectors = json::array();
        for (auto& s : c.sectors) {
            json resources = json::array();
            for (auto& r : s.resources) resources.push_back({{"ware", r.ware}, {"yield", r.yield}, {"region", r.region}, {"connection", r.connection}, {"speed", r.speed}, {"amount", r.amount}});
            json stations = json::array();
            for (auto& p : s.stations) stations.push_back({{"id", p.id}, {"owner", p.owner}, {"type", p.type}});
            sectors.push_back({{"own", own(s.macro)}, {"macro", s.macro}, {"name", s.name}, {"x", s.x}, {"z", s.z}, {"sunlight", s.sunlight},
                               {"economy", s.economy}, {"security", s.security}, {"owner", s.owner}, {"stations", stations},
                               {"resources", resources}, {"noField", bare.contains(x4::normalize_path(s.macro))}});
        }
        clusters.push_back({{"own", own(c.macro)}, {"connection", c.connection}, {"macro", c.macro}, {"name", c.name}, {"x", c.x}, {"z", c.z}, {"sectors", sectors}});
    }
    for (auto& l : map.links) links.push_back({{"name", l.name}, {"from", l.from}, {"to", l.to}, {"highway", l.highway}});
    for (auto& f : map.factions) factions.push_back({{"id", f.id}, {"name", f.name}, {"color", {f.r, f.g, f.b}}});
    // (adding to the map writes into the game's own galaxy only: map_edit.cpp)
    return {{"clusters", clusters}, {"links", links}, {"factions", factions}, {"notes", map.notes}, {"galaxy", galaxy},
            {"galaxies", choices}, {"editable", galaxy == x4::kGalaxyMacro},
            {"clashes", galaxy == x4::kGalaxyMacro ? clashes_json(x4::cluster_clashes(store, lang), store.game()) : json::array()},
            {"regions", std::atoi(store.game().game_version().c_str()) < 900}};
}

}  // namespace x4host
