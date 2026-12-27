#include "map.h"
#include "reports.h"

#include <map>
#include <set>

#include <algorithm>
#include <cctype>

#include "x4/error.h"
#include "x4/map.h"
#include "x4/map_edit.h"

namespace x4host {

using nlohmann::json;

x4::EditedFiles arrange_sector(const x4::EntityStore& store, const std::string& sector, const json& changes, x4::EditedFiles start) {
    const auto plan = x4::sector_plan(store, sector, x4::kEnglish);
    std::vector<x4::FieldPlace> fields;
    std::vector<x4::SpotPlace> spots;
    bool field = false, spot = false;
    std::set<std::string> gone, known;
    for (auto& g : changes.value("gone", json::array())) gone.insert(g.get<std::string>());
    const auto moved = changes.value("moved", json::object()), made = changes.value("made", json::object());
    // what a field is to hold, and how large it is to be
    auto fill = [&](const std::string& key, x4::FieldPlace& p) {
        const auto it = made.find(key);
        if (it == made.end()) return;
        if (const auto w = it->find("way"); w != it->end()) {
            p.way.emplace();
            for (auto& at : *w)
                p.way->push_back({at.value("x", 0.0), at.value("y", 0.0), at.value("z", 0.0), at.value("tx", 0.0), at.value("ty", 0.0), at.value("tz", 0.0), at.value("before", 0.0), at.value("after", 0.0)});
        }
        p.wares = it->value("wares", std::vector<std::string>()), p.radius = it->value("radius", 0.0), field = true;
        if (it->contains("wares") && p.wares.empty()) throw x4::Error("a field without a ware: " + key);
    };
    // as it is, moved, or out
    auto stays = [&](const std::string& key, double& x, double& y, double& z, bool& touched) {
        known.insert(key);
        if (gone.contains(key)) return touched = true, false;
        if (auto m = moved.find(key); m != moved.end()) x = m->value("x", x), y = m->value("y", y), z = m->value("z", z), touched = true;
        return true;
    };
    for (auto& f : plan.fields) {
        x4::FieldPlace p{f.id, {}, f.x, f.y, f.z};
        fill("field:" + f.id, p);
        if (stays("field:" + f.id, p.x, p.y, p.z, field)) fields.push_back(p);
    }
    for (auto& f : plan.gone) {  // moved: brought back
        known.insert("field:" + f.id);
        if (moved.contains("field:" + f.id)) fields.push_back({f.id, {}, f.x, f.y, f.z}), field = true, fill("field:" + f.id, fields.back());
    }
    for (auto& s : plan.spots) {
        x4::SpotPlace p{s.kind, s.id, {}, s.x, s.y, s.z};
        if (s.kind != "highway" && stays(s.kind + ":" + s.id, p.x, p.y, p.z, spot)) spots.push_back(p);
    }
    for (auto& key : gone)
        if (!known.contains(key)) throw x4::Error("not in this sector, or not to be taken out: " + key);
    for (auto& [key, to] : made.items())
        if (!known.contains(key) && !key.starts_with("new:")) throw x4::Error("not a field of this sector: " + key);
    for (auto& [key, to] : moved.items())
        if (!known.contains(key)) throw x4::Error("not in this sector, or not to be moved: " + key);
    for (auto& a : changes.value("added", json::array())) {
        const auto kind = a.value("kind", std::string()), what = a.value("what", std::string());
        const double x = a.value("x", 0.0), y = a.value("y", 0.0), z = a.value("z", 0.0);
        if (kind == "field") fields.push_back({{}, what, x, y, z}), field = true, fill(a.value("key", std::string()), fields.back());
        else spots.push_back({kind, {}, what, x, y, z}), spot = true;
    }
    // Fields placed for wares that are new in the same save are not in `start`, where each got one of X4Kit's own already: settled again, these
    // go, and a ware that lost its last field gets one
    if (field) start = x4::settle_fields(store, sector, x4::arrange_fields(store, sector, fields, std::move(start)));
    if (spot) start = x4::arrange_spots(store, sector, spots, std::move(start));
    return start;
}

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
    if (method == "map.sectorPlan") {
        const auto p = x4::sector_plan(store, text("sector"), lang);
        auto field_json = [](const x4::SectorPlan::Field& f) {
            auto way_json = [](const std::vector<x4::WayPoint>& way) {
                json out = json::array();
                for (auto& w : way) out.push_back({{"x", w.x}, {"y", w.y}, {"z", w.z}, {"tx", w.tx}, {"ty", w.ty}, {"tz", w.tz}, {"before", w.before}, {"after", w.after}});
                return out;
            };
            json j = {{"id", f.id}, {"region", f.region}, {"wares", f.wares}, {"x", f.x}, {"y", f.y}, {"z", f.z}, {"radius", f.radius}, {"way", way_json(f.way)}, {"own", f.own}, {"round", f.round}};
            if (f.bent) j["shape"] = {{"way", way_json(f.was_way)}, {"radius", f.was_radius}};
            if (f.moved) j["was"] = {{"x", f.was_x}, {"y", f.was_y}, {"z", f.was_z}};
            return j;
        };
        json fields = json::array(), gone = json::array(), spots = json::array(), ready = json::array();
        for (auto& f : p.fields) fields.push_back(field_json(f));
        for (auto& f : p.gone) gone.push_back(field_json(f));
        for (auto& s : p.spots) {
            spots.push_back({{"kind", s.kind}, {"id", s.id}, {"name", s.name}, {"owner", s.owner}, {"x", s.x}, {"y", s.y}, {"z", s.z}, {"own", s.own}});
            if (s.kind == "gate") spots.back()["linked"] = !s.link.empty();
            if (s.moved) spots.back()["was"] = {{"x", s.was_x}, {"y", s.was_y}, {"z", s.was_z}};
        }
        json designs = json::array();
        for (auto& d : p.designs) designs.push_back({{"station", d.station}, {"owner", d.owner}, {"type", d.type}});
        for (auto& r : p.ready) ready.push_back({{"region", r.region}, {"wares", r.wares}, {"radius", r.radius}});
        json planets = json::array();
        for (auto& [part, name] : p.planets) planets.push_back({{"part", part}, {"name", name}});
        const bool can_place = std::atoi(store.game().game_version().c_str()) >= 900;
        return {{"cluster", p.cluster}, {"clusterName", p.cluster_name}, {"planets", planets}, {"canPlace", can_place}, {"everywhere", p.everywhere}, {"fields", fields}, {"gone", gone}, {"spots", spots}, {"ready", ready}, {"designs", designs}, {"loose", p.loose}, {"bounds", {{"x", p.x}, {"z", p.z}, {"wide", p.wide}, {"deep", p.deep}}}, {"reach", p.reach}, {"automatic", p.automatic}};
    }
    if (method == "map.arrange") {
        if (params.value("anew", false)) return write(x4::arrange_fields_anew(store, text("sector")));
        return write(arrange_sector(store, text("sector"), params, {}));
    }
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
            const auto without = bare.find(x4::normalize_path(s.macro));
            sectors.push_back({{"own", own(s.macro)}, {"macro", s.macro}, {"name", s.name}, {"x", s.x}, {"z", s.z}, {"sunlight", s.sunlight},
                               {"economy", s.economy}, {"security", s.security}, {"owner", s.owner}, {"stations", stations},
                               {"resources", resources}, {"noField", without != bare.end()},
                               {"canAddFields", without != bare.end() && std::any_of(without->second.begin(), without->second.end(), [](auto& w) { return x4::has_ready_field(w); })}});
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
