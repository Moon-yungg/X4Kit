// The editor's ship import (x4/ship.h): templates to choose from, a preview after every change, the import into the open
// mod, reading again and removing. Runs in the backend's workers; nothing here blocks the window
#include "ships.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

#include "json_text.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/image.h"
#include "x4/texture.h"

namespace x4host {
namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxPreview = 120'000'000;  // of .glb
constexpr std::size_t kMaxKept = 200'000'000;     // of all the templates' .glb kept, as base64

std::string base64(std::span<const std::uint8_t> d) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < d.size(); i += 3) {
        const std::size_t n = std::min<std::size_t>(3, d.size() - i);
        const std::uint32_t v = std::uint32_t(d[i]) << 16 | (n > 1 ? std::uint32_t(d[i + 1]) << 8 : 0) | (n > 2 ? d[i + 2] : 0);
        out += abc[v >> 18];
        out += abc[v >> 12 & 63];
        out += n > 1 ? abc[v >> 6 & 63] : '=';
        out += n > 2 ? abc[v & 63] : '=';
    }
    return out;
}

std::vector<std::uint8_t> unbase64(const std::string& s) {
    std::vector<std::uint8_t> out;
    std::uint32_t bits = 0;
    int n = 0;
    for (char c : s) {
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) continue;
        bits = bits << 6 | static_cast<std::uint32_t>(v);
        if (++n == 4) {
            for (int k = 16; k >= 0; k -= 8) out.push_back(static_cast<std::uint8_t>(bits >> k));
            n = 0;
        }
    }
    if (n >= 2) out.push_back(static_cast<std::uint8_t>(bits >> (n == 2 ? 4 : 10)));
    if (n == 3) out.push_back(static_cast<std::uint8_t>(bits >> 2));
    return out;
}

std::string utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

std::pair<std::uint64_t, std::int64_t> file_stamp(const std::filesystem::path& p) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) return {0, 0};
    return {size, std::filesystem::last_write_time(p, ec).time_since_epoch().count()};
}

json points_json(const std::vector<x4::ShipPoint>& points) {
    json out = json::array();
    for (auto& p : points)
        out.push_back({{"name", p.name}, {"kind", x4::to_string(p.kind)}, {"tags", p.tags}, {"partner", p.partner},
                       {"position", p.place.pos}, {"rotation", p.place.rot}});
    return out;
}

json bounds_json(const x4::Bounds& b) { return {{"min", b.min}, {"max", b.max}}; }

x4::ShipImportOptions options_from(const json& j) {
    x4::ShipImportOptions o;
    o.id = j.value("id", std::string());
    o.like = j.value("like", std::string());
    o.forward = x4::parse_axis(j.value("forward", std::string("+z")));
    o.up = x4::parse_axis(j.value("up", std::string("+y")));
    o.fit = j.value("fit", true);
    o.scale = j.value("scale", 1.0f);
    o.centre = j.value("centre", true);
    if (j.contains("offset")) o.offset = j.at("offset").get<std::array<float, 3>>();
    for (auto& [name, v] : j.value("points", json::object()).items())
        if (v.is_array() && v.size() >= 3) {
            x4::Transform t;
            for (std::size_t k = 0; k < 3; ++k) t.pos[k] = v[k].get<float>();
            if (v.size() >= 7)
                for (std::size_t k = 0; k < 4; ++k) t.rot[k] = v[3 + k].get<float>();
            o.points[name] = t;
        }
    o.name = j.value("name", std::string());
    o.description = j.value("description", std::string());
    o.allow_outside = j.value("allowOutside", false);
    o.pieces = j.value("pieces", o.pieces);
    for (auto& [name, c] : j.value("clips", json::object()).items()) o.clips[name] = {x4::parse_move_when(c.at("when").get<std::string>()), c.value("reverse", false)};
    for (auto& [name, p] : j.value("poses", json::object()).items()) {
        x4::OwnPose pose;
        pose.when = x4::parse_move_when(p.at("when").get<std::string>());
        pose.turn = p.value("turn", pose.turn), pose.shift = p.value("shift", pose.shift), pose.seconds = p.value("seconds", pose.seconds);
        o.poses[name] = pose;
    }
    o.bullet = j.value("bullet", std::string());
    o.factions = j.value("factions", true);
    for (auto& [part, fate] : j.value("shell", json::object()).items()) o.shell[part] = x4::parse_shell_fate(fate.get<std::string>());
    o.cockpit = j.value("cockpit", false);
    o.ships = j.value("ships", o.ships);
    o.bare = j.value("bare", false), o.invisible = j.value("invisible", false), o.size = j.value("size", std::string());
    o.reset_places = j.value("resetPlaces", false);
    return o;
}

json options_json(const x4::ShipImportOptions& o) {
    json points = json::object();
    for (auto& [name, t] : o.points) points[name] = {t.pos[0], t.pos[1], t.pos[2], t.rot[0], t.rot[1], t.rot[2], t.rot[3]};
    json shell = json::object();
    for (auto& [part, fate] : o.shell) shell[part] = x4::to_string(fate);
    json clips = json::object(), poses = json::object();
    for (auto& [name, c] : o.clips) clips[name] = {{"when", x4::to_string(c.when)}, {"reverse", c.reverse}};
    for (auto& [name, p] : o.poses) poses[name] = {{"when", x4::to_string(p.when)}, {"turn", p.turn}, {"shift", p.shift}, {"seconds", p.seconds}};
    return {{"clips", clips}, {"poses", poses}, {"shell", shell}, {"cockpit", o.cockpit}, {"bare", o.bare}, {"invisible", o.invisible}, {"size", o.size}, {"ships", o.ships}, {"id", o.id}, {"like", o.like}, {"forward", x4::to_string(o.forward)}, {"up", x4::to_string(o.up)}, {"fit", o.fit}, {"scale", o.scale},
            {"centre", o.centre}, {"offset", o.offset}, {"points", points}, {"name", o.name}, {"description", o.description},
            {"pieces", o.pieces}, {"bullet", o.bullet}, {"factions", o.factions}};
}

json parts_json(const std::vector<x4::WeaponPart>& parts) {
    json out = json::array();
    for (auto& p : parts) out.push_back({{"name", p.name}, {"role", x4::to_string(p.role)}, {"parent", p.parent}, {"motion", p.motion}});
    return out;
}

// the file's animations and the ship's own moving parts, their way for the 3D view (what a part's shape is moved by, in game space)
json own_json(const x4::ShipFit& fit) {
    json clips = json::array(), own = json::array();
    for (auto& c : fit.clips) clips.push_back({{"name", c.name}, {"seconds", c.seconds}, {"moves", c.moves}});
    for (auto& p : fit.own) {
        std::string parent;
        for (auto& w : fit.parts)
            if (w.name == p.part) parent = w.parent;
        json way = json::array();
        for (auto& t : p.way) way.push_back({t.pos[0], t.pos[1], t.pos[2], t.rot[0], t.rot[1], t.rot[2], t.rot[3]});
        own.push_back({{"part", p.part}, {"object", p.object}, {"clip", p.clip}, {"when", x4::to_string(p.when)}, {"seconds", p.seconds}, {"parent", parent}, {"way", way}});
    }
    return {{"clips", clips}, {"own", own}};
}

json zones_json(const std::vector<x4::ShellZone>& zones) {
    json out = json::array();
    for (auto& z : zones)
        out.push_back({{"kind", x4::to_string(z.kind)}, {"name", z.name}, {"position", z.place.pos}, {"rotation", z.place.rot}, {"bounds", bounds_json(z.box)}});
    return out;
}

// of a template that keeps its working parts: what may be chosen, and how many always stay
json shell_json(const x4::ShipTemplate& t) {
    json parts = json::array();
    std::size_t works = 0;
    for (auto& p : t.shell) {
        if (p.what == x4::ShellPart::What::Works) ++works;
        else parts.push_back({{"name", p.name}, {"what", x4::to_string(p.what)}, {"fate", x4::to_string(p.fate)}, {"collides", p.collides}, {"triangles", p.triangles}});
    }
    return {{"parts", parts}, {"works", works}, {"zones", zones_json(t.zones)}};
}

// the fitted hull as glTF for the 3D view, in glTF's space (the game's x mirrored, as x4::export_ship), with the model's
// base colour pictures made smaller
x4::GltfFile preview_glb(const x4::ShipFit& fit, const x4::GltfFile& model) {
    x4::GltfFile g;
    g.generator = "X4Kit";
    std::map<int, int> pictures;
    auto picture = [&](int i) {
        if (i < 0 || i >= static_cast<int>(model.images.size())) return -1;
        auto [it, fresh] = pictures.try_emplace(i, -1);
        if (fresh) try {
                x4::GltfImage img;
                img.name = model.images[static_cast<std::size_t>(i)].name;
                img.bytes = x4::write_png(x4::shrink(x4::decode_image(model.images[static_cast<std::size_t>(i)].bytes), 512));
                it->second = static_cast<int>(g.images.size());
                g.images.push_back(std::move(img));
            } catch (const x4::Error&) {
            }
        return it->second;
    };
    // what moves by itself lies in nodes of its own, "part:<name>"; the rest in "hull"
    std::map<std::string, x4::GltfMesh> meshes;
    auto node_of = [&](std::size_t group) {
        const std::string part = group < fit.group_part.size() ? fit.group_part[group] : std::string();
        return std::any_of(fit.own.begin(), fit.own.end(), [&](auto& p) { return p.part == part; }) ? "part:" + part : std::string("hull");
    };
    const auto& h = fit.hull;
    for (std::size_t gi = 0; gi < h.groups.size(); ++gi) {
        x4::GltfPrimitive p;
        std::map<std::uint32_t, std::uint32_t> used;
        for (std::uint32_t k = h.groups[gi].first; k < h.groups[gi].first + h.groups[gi].count; ++k) {
            const auto v = h.indices[k];
            auto [it, fresh] = used.try_emplace(v, static_cast<std::uint32_t>(p.vertex_count()));
            if (fresh) {
                p.positions.insert(p.positions.end(), {-h.positions[v * 3], h.positions[v * 3 + 1], h.positions[v * 3 + 2]});
                p.normals.insert(p.normals.end(), {-h.normals[v * 3], h.normals[v * 3 + 1], h.normals[v * 3 + 2]});
                p.uvs.insert(p.uvs.end(), {h.uvs[v * 2], h.uvs[v * 2 + 1]});
                if (h.colors.size() == h.vertex_count() * 4)
                    for (std::size_t k4 = 0; k4 < 4; ++k4) {  // (glTF's are linear, the game's sRGB; the tint's alpha is no see-through)
                        const float c = static_cast<float>(h.colors[v * 4 + k4]) / 255;
                        p.colors.push_back(k4 == 3 ? 255 : static_cast<std::uint8_t>(std::lround(255 * (c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f)))));
                    }
            }
            p.indices.push_back(it->second);
        }
        const int mi = fit.group_material[gi];
        x4::GltfMaterial m;
        if (mi >= 0 && mi < static_cast<int>(model.materials.size())) {
            const auto& src = model.materials[static_cast<std::size_t>(mi)];
            m.name = src.name, m.base_color = src.base_color, m.emissive = src.emissive;
            m.metallic = src.metallic, m.roughness = src.roughness;
            m.base_image = picture(src.base_image);
        } else {
            m.base_color = {0.7f, 0.7f, 0.7f, 1}, m.metallic = 0, m.roughness = 0.6f;
        }
        p.material = static_cast<int>(g.materials.size());
        g.materials.push_back(m);
        meshes[node_of(gi)].primitives.push_back(std::move(p));
    }
    for (auto& [name, mesh] : meshes) {
        x4::GltfNode n;
        mesh.name = n.name = name;
        n.mesh = static_cast<int>(g.meshes.size());
        g.meshes.push_back(std::move(mesh));
        g.nodes.push_back(n);
    }
    return g;
}

// (a ship whose cockpit this mod replaced is still a template with the one the game gave it)
std::map<std::string, std::string> made_from(const ShipContext& ctx) { return ctx.project ? x4::own_cockpits(ctx.project->folder) : std::map<std::string, std::string>(); }

}  // namespace

std::shared_ptr<const x4::GltfFile> Ships::model(const ShipContext& ctx, const std::string& path, bool allow_outside) {
    const auto [size, time] = file_stamp(x4::utf8_path(path));
    const std::string key = path + "|" + std::to_string(size) + "|" + std::to_string(time) + "|" + (allow_outside ? "1" : "0") + "|" + std::to_string(reinterpret_cast<std::uintptr_t>(ctx.game.get()));  // (a model of X4 wears the game's materials)
    {
        std::lock_guard lock(mutex_);
        if (key == model_key_ && model_) return model_;
    }
    x4::SceneOptions o;
    o.allow_outside = allow_outside, o.clips = true;
    o.game = ctx.game.get();
    auto g = std::make_shared<const x4::GltfFile>(x4::read_scene(x4::utf8_path(path), o));
    std::lock_guard lock(mutex_);
    model_key_ = key;
    model_ = g;
    return g;
}

std::shared_ptr<const x4::ShipTemplate> Ships::like(const ShipContext& ctx, const std::string& ware, x4::OwnKind kind) {
    const std::string key = std::string(x4::to_string(kind)) + "|" + ware;
    {
        std::lock_guard lock(mutex_);
        if (templates_of_ != ctx.game) templates_of_ = ctx.game, templates_.clear(), template_glb_.clear(), choices_.clear();
        if (auto it = templates_.find(key); it != templates_.end()) return it->second;
    }
    auto t = std::make_shared<const x4::ShipTemplate>(x4::read_ship_template(*ctx.game, *ctx.index, ware, kind, made_from(ctx)));
    std::lock_guard lock(mutex_);
    templates_[key] = t;
    return t;
}

json Ships::handle(const ShipContext& ctx, const std::string& method, const json& params) {
    const auto kind = x4::parse_own_kind(params.value("kind", std::string("ship")));
    if (method == "ship.templates") {
        std::vector<x4::ShipChoice> choices;
        {
            std::lock_guard lock(mutex_);
            if (templates_of_ != ctx.game) templates_of_ = ctx.game, templates_.clear(), template_glb_.clear(), choices_.clear();
            if (auto it = choices_.find(kind); it != choices_.end()) choices = it->second;
        }
        if (choices.empty()) {
            choices = x4::ship_templates(*ctx.game, *ctx.index, kind);
            if (kind == x4::OwnKind::Cockpit)  // the bridges, the rooms, then the many small ships
                std::stable_sort(choices.begin(), choices.end(), [](auto& a, auto& b) {
                    auto rank = [](auto& c) { return c.cls == "cockpit" ? 0 : c.cls == "room" ? 1 : 2; };
                    return rank(a) < rank(b);
                });
            std::lock_guard lock(mutex_);
            if (templates_of_ == ctx.game) choices_[kind] = choices;
        }
        // (the game calls every bridge "Bridge"; the ship page's list knows them apart)
        std::map<std::string, std::string> bridges;
        if (kind == x4::OwnKind::Cockpit)
            for (auto& b : ctx.store->list(*x4::find_entity_kind("bridge"), params.value("lang", x4::kEnglish))) bridges[b.id] = b.name;
        json out = json::array();
        for (auto& c : choices) {
            if (x4::is_own_ware(c.ware)) continue;  // (imported ones are no templates)
            out.push_back({{"ware", c.ware}, {"macro", c.macro}, {"size", c.size}, {"name", bridges.contains(c.ware) ? bridges.at(c.ware) : ctx.readable(c.name)}, {"class", c.cls}});
        }
        return out;
    }
    if (method == "ship.template") {  // the template in 3D with its points
        const std::string ware = params.value("ware", std::string());
        const auto t = like(ctx, ware, kind);
        const bool seat = params.value("seat", false);  // of a small ship only what it keeps with its cockpit
        const std::string key = std::string(x4::to_string(kind)) + "|" + ware + (seat ? "|seat" : "");
        json out = {{"around", t->around}, {"hasCockpit", t->has_cockpit}, {"ware", t->ware}, {"parts", parts_json(t->parts)}, {"class", t->cls}, {"pointsStay", t->points_stay}, {"macro", t->macro}, {"size", t->size}, {"points", points_json(t->points)}, {"bounds", bounds_json(t->bounds)},
                    {"triangles", t->hull.indices.size() / 3}};
        if (kind == x4::OwnKind::Pad) out["places"] = t->bays.size(), out["sizes"] = x4::pad_sizes(*t), out["skin"] = !t->hull.indices.empty();
        if (t->around || seat) out["shell"] = shell_json(*t);
        if (kind == x4::OwnKind::Cockpit && t->cls.starts_with("ship_")) {
            json ships = json::array();  // which may get the cockpit: those with the same hull
            const auto wares = ctx.game->merge_xml("libraries/wares.xml");
            for (auto& macro : x4::ships_like(*ctx.store, t->component, made_from(ctx))) {
                const auto w = wares.doc->document_element().find_child([&](pugi::xml_node n) { return macro == n.child("component").attribute("ref").value(); });
                ships.push_back({{"macro", macro}, {"name", w ? ctx.readable(w.attribute("name").value()) : macro}});
            }
            out["ships"] = ships;
        }
        if (params.value("glb", true)) {
            std::string glb;
            {
                std::lock_guard lock(mutex_);
                if (auto it = template_glb_.find(key); it != template_glb_.end()) glb = it->second;
            }
            if (glb.empty()) {
                const auto bytes = x4::write_glb(t->around || seat ? x4::shell_view(*ctx.game, *ctx.index, *t) : x4::export_ship(*ctx.game, *ctx.index, ware, kind, made_from(ctx)));
                if (bytes.size() <= kMaxPreview) glb = base64(bytes);
                std::lock_guard lock(mutex_);
                std::size_t kept = glb.size();
                for (auto& [k, v] : template_glb_) kept += v.size();
                if (kept > kMaxKept) template_glb_.clear();
                if (templates_of_ == ctx.game && glb.size() <= kMaxKept) template_glb_[key] = glb;
            }
            out["glb"] = glb;
        }
        return out;
    }
    if (method == "ship.preview") {  // what an import would make, without writing; what the user can mend is an answer
        auto o = options_from(params.value("options", json::object()));
        json out = json::object();
        try {
            const auto g = o.invisible ? std::make_shared<const x4::GltfFile>() : model(ctx, params.value("path", std::string()), o.allow_outside);
            const auto t = std::make_shared<const x4::ShipTemplate>(x4::pad_template(*like(ctx, o.like, kind), o));
            // named empties and pieces (as `ship export` writes them) place their points exactly, unless moved by hand here
            const json placed = x4::place_named_points(*g, *t, o);
            const auto fit = x4::fit_ship(*g, *t, o);
            json pieces = json::array();
            for (auto& p : fit.pieces) pieces.push_back({{"name", p.name}, {"part", p.part}, {"triangles", p.triangles}});
            out["pieces"] = pieces;
            out["onlyFloors"] = fit.only_floors && !o.invisible;
            if (o.bare || o.invisible) {
                const auto& to = t->bays.at(0).turned;
                out["zones"] = zones_json(x4::pad_zones(fit, *t));
                out["turned"] = {to.pos[0], to.pos[1], to.pos[2], to.rot[0], to.rot[1], to.rot[2], to.rot[3]};
            }
            out["parts"] = parts_json(fit.parts);
            out.update(own_json(fit));
            out["points"] = points_json(fit.points);
            out["fromModel"] = placed;
            out["checks"] = messages_json(fit.checks);
            out["notes"] = messages_json(fit.notes);
            out["triangles"] = fit.triangles;
            out["scale"] = fit.scale;
            out["bounds"] = bounds_json(fit.bounds);
            if (o.invisible) return out;
            out["format"] = x4::to_string(x4::scene_format(x4::utf8_path(params.value("path", std::string())), {}));
            out["skeleton"] = x4::scene_has_skeleton(*g);
            const auto bytes = x4::write_glb(preview_glb(fit, *g));
            if (bytes.size() <= kMaxPreview) out["glb"] = base64(bytes);
        } catch (const x4::MessageError& e) {
            out["error"] = error_json(e);
        }
        return out;
    }
    if (method == "ship.list") {
        json out = json::array();
        if (!ctx.project) return out;
        for (auto& s : x4::project_ships(ctx.project->folder, kind)) {
            std::string state = "missing";
            if (s.options.invisible) state = "same";
            else if (const auto [size, time] = file_stamp(x4::utf8_path(s.source)); size) state = size == s.source_size && time == s.source_time ? "same" : "changed";
            out.push_back({{"id", s.id}, {"ware", s.ware}, {"like", s.like}, {"source", s.source}, {"state", state}, {"triangles", s.triangles},
                           {"edited", x4::component_edited(ctx.project->folder, s)},
                           {"options", options_json(s.options)}});
        }
        return out;
    }
    if (method == "ship.export") {  // a ship of the game as .glb for modellers, beside other files in a chosen folder
        const std::string ware = params.value("ware", std::string());
        const auto g = x4::export_ship(*ctx.game, *ctx.index, ware, kind, made_from(ctx), params.value("whole", false));
        const auto bytes = x4::write_glb(g);
        const auto folder = x4::utf8_path(params.value("folder", std::string()));
        auto file = folder / x4::utf8_path(ware + ".glb");
        for (int n = 2; std::filesystem::exists(file); ++n) file = folder / x4::utf8_path(ware + "_" + std::to_string(n) + ".glb");
        x4::write_file(file, bytes);
        return {{"file", utf8(file)}};
    }

    // ---- what writes into the mod ----
    if (!ctx.project) throw x4::MessageError({x4::L("Open or create a mod first."), {}});
    const auto& project = *ctx.project;
    std::lock_guard one(write_mutex_);
    if (method == "ship.import" || method == "ship.reimport") {
        auto tell = [&](const char* step, std::size_t done = 0, std::size_t all = 0) {
            if (ctx.progress) ctx.progress({{"step", step}, {"done", done}, {"all", all}});
        };
        x4::ShipImportOptions o;
        std::string source;
        if (method == "ship.import") {
            o = options_from(params.value("options", json::object()));
            source = params.value("path", std::string());
            if (params.value("again", false)) {  // "Change the import": what the page does not show stays
                for (auto& s : x4::project_ships(project.folder, kind))
                    if (s.id == o.id) o.max_texture = s.options.max_texture, o.lods = s.options.lods;
            } else
                for (auto& s : x4::project_ships(project.folder, kind))
                    if (s.id == o.id)
                        throw x4::MessageError({kind == x4::OwnKind::Ship ? x4::L("Your mod already has a ship with the id %1.")
                                                : kind == x4::OwnKind::Module ? x4::L("Your mod already has a module with the id %1.")
                                                : kind == x4::OwnKind::Weapon ? x4::L("Your mod already has a weapon with the id %1.")
                                                : kind == x4::OwnKind::Pad ? x4::L("Your mod already has a landing pad with the id %1.")
                                                : kind == x4::OwnKind::Gate ? x4::L("Your mod already has a gate model with the id %1.")
                                                                              : x4::L("Your mod already has a cockpit with the id %1."), {o.id}});
            if (params.contains("picture")) o.picture = unbase64(params.at("picture").get<std::string>());
        } else {
            for (auto& s : x4::project_ships(project.folder, kind))
                if (s.id == params.value("id", std::string())) o = s.options, source = s.source;
            if (source.empty() || o.invisible) throw x4::Error("no such import");
            if (const auto now = params.value("path", std::string()); !now.empty()) source = now;  // (what Blender wrote from it)
        }
        tell("read");
        if (o.invisible) source.clear();
        const auto stamp = o.invisible ? decltype(file_stamp(x4::utf8_path(source))){} : file_stamp(x4::utf8_path(source));
        const auto g = o.invisible ? std::make_shared<const x4::GltfFile>() : model(ctx, source, o.allow_outside);
        const auto t = std::make_shared<const x4::ShipTemplate>(x4::pad_template(*like(ctx, o.like, kind), o));
        const auto asked = o;
        x4::place_named_points(*g, *t, o);  // (as in the preview)
        tell("fit");
        auto files = x4::import_ship(*ctx.store, *ctx.game, project.dir, *g, *t, o, [&](std::size_t d, std::size_t a) { tell("pictures", d, a); });
        x4::ProjectShip notes;
        notes.id = o.id, notes.ware = files.ware, notes.like = t->ware, notes.source = source, notes.triangles = x4::fit_ship(*g, *t, o).triangles;
        o.picture.clear();  // (written; the notes keep no pictures)
        // only what was chosen by hand, so that an empty moved in the 3D program is followed on reading again
        notes.options = asked;
        notes.options.picture.clear();
        std::tie(notes.source_size, notes.source_time) = stamp;
        tell("write");
        x4::write_ship(*ctx.base, project.folder, files, notes);
        ctx.reload();
        return {{"id", o.id}, {"ware", files.ware}, {"notes", messages_json(files.notes)}};
    }
    if (method == "ship.remove") {
        x4::remove_ship(*ctx.store, *ctx.base, project.folder, params.value("id", std::string()), kind, params.value("lang", x4::kEnglish));
        ctx.reload();
        return true;
    }
    throw x4::Error("unknown request " + method);
}

}  // namespace x4host
