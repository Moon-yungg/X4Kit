// The editor's ship import (x4/ship.h): templates to choose from, a preview after every change, the import into the open
// mod, reading again and removing. Runs in the backend's workers; nothing here blocks the window
#include "ships.h"

#include <chrono>
#include <filesystem>
#include <fstream>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/image.h"
#include "x4/texture.h"

namespace x4host {
namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxPreview = 120'000'000;  // of .glb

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

json messages_json(const std::vector<x4::Message>& list) {
    json out = json::array();
    for (auto& m : list) out.push_back({{"text", m.text}, {"args", m.args}});
    return out;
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
    return o;
}

json options_json(const x4::ShipImportOptions& o) {
    json points = json::object();
    for (auto& [name, t] : o.points) points[name] = {t.pos[0], t.pos[1], t.pos[2], t.rot[0], t.rot[1], t.rot[2], t.rot[3]};
    return {{"id", o.id}, {"like", o.like}, {"forward", x4::to_string(o.forward)}, {"up", x4::to_string(o.up)}, {"fit", o.fit}, {"scale", o.scale},
            {"centre", o.centre}, {"offset", o.offset}, {"points", points}, {"name", o.name}, {"description", o.description}};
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
    x4::GltfMesh mesh;
    mesh.name = "hull";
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
        mesh.primitives.push_back(std::move(p));
    }
    g.meshes.push_back(std::move(mesh));
    x4::GltfNode n;
    n.name = "hull";
    n.mesh = 0;
    g.nodes.push_back(n);
    return g;
}

}  // namespace

std::shared_ptr<const x4::GltfFile> Ships::model(const std::string& path, bool allow_outside) {
    const auto [size, time] = file_stamp(x4::utf8_path(path));
    const std::string key = path + "|" + std::to_string(size) + "|" + std::to_string(time) + "|" + (allow_outside ? "1" : "0");
    {
        std::lock_guard lock(mutex_);
        if (key == model_key_ && model_) return model_;
    }
    x4::SceneOptions o;
    o.allow_outside = allow_outside;
    auto g = std::make_shared<const x4::GltfFile>(x4::read_scene(x4::utf8_path(path), o));
    std::lock_guard lock(mutex_);
    model_key_ = key;
    model_ = g;
    return g;
}

std::shared_ptr<const x4::ShipTemplate> Ships::like(const ShipContext& ctx, const std::string& ware) {
    {
        std::lock_guard lock(mutex_);
        if (templates_of_ != ctx.game) templates_of_ = ctx.game, templates_.clear(), template_glb_.clear();
        if (auto it = templates_.find(ware); it != templates_.end()) return it->second;
    }
    auto t = std::make_shared<const x4::ShipTemplate>(x4::read_ship_template(*ctx.game, *ctx.index, ware));
    std::lock_guard lock(mutex_);
    templates_[ware] = t;
    return t;
}

json Ships::handle(const ShipContext& ctx, const std::string& method, const json& params) {
    if (method == "ship.templates") {
        json out = json::array();
        for (auto& c : x4::ship_templates(*ctx.game, *ctx.index)) {
            if (c.ware.starts_with("ship_own_")) continue;  // (imported ones are no templates)
            out.push_back({{"ware", c.ware}, {"macro", c.macro}, {"size", c.size}, {"name", ctx.readable(c.name)}});
        }
        return out;
    }
    if (method == "ship.template") {  // the template in 3D with its points
        const std::string ware = params.value("ware", std::string());
        const auto t = like(ctx, ware);
        json out = {{"ware", t->ware}, {"macro", t->macro}, {"size", t->size}, {"points", points_json(t->points)}, {"bounds", bounds_json(t->bounds)},
                    {"triangles", t->hull.indices.size() / 3}};
        if (params.value("glb", true)) {
            std::string glb;
            {
                std::lock_guard lock(mutex_);
                if (auto it = template_glb_.find(ware); it != template_glb_.end()) glb = it->second;
            }
            if (glb.empty()) {
                const auto bytes = x4::write_glb(x4::export_ship(*ctx.game, *ctx.index, ware));
                if (bytes.size() <= kMaxPreview) glb = base64(bytes);
                std::lock_guard lock(mutex_);
                template_glb_[ware] = glb;
            }
            out["glb"] = glb;
        }
        return out;
    }
    if (method == "ship.preview") {  // what an import would make, without writing; what the user can mend is an answer
        const auto o = options_from(params.value("options", json::object()));
        json out = json::object();
        try {
            const auto g = model(params.value("path", std::string()), o.allow_outside);
            const auto t = like(ctx, o.like);
            auto fit = x4::fit_ship(*g, *t, o);
            // named empties (as `ship export` writes them) place their points exactly, unless moved by hand here
            std::set<std::string> names;
            for (auto& p : t->points) names.insert(p.name);
            const auto global = x4::gltf_global(*g);
            json placed = json::array();
            auto exact = o;
            for (std::size_t n = 0; n < g->nodes.size(); ++n)
                if (g->nodes[n].mesh < 0 && names.contains(g->nodes[n].name) && !o.points.contains(g->nodes[n].name)) {
                    exact.points[g->nodes[n].name] = x4::ship_point_from_model({global[n][12], global[n][13], global[n][14]}, fit, o);
                    placed.push_back(g->nodes[n].name);
                }
            if (!placed.empty()) fit = x4::fit_ship(*g, *t, exact);
            out["points"] = points_json(fit.points);
            out["fromModel"] = placed;
            out["checks"] = messages_json(fit.checks);
            out["notes"] = messages_json(fit.notes);
            out["triangles"] = fit.triangles;
            out["scale"] = fit.scale;
            out["bounds"] = bounds_json(fit.bounds);
            out["format"] = x4::to_string(x4::scene_format(x4::utf8_path(params.value("path", std::string())), {}));
            out["skeleton"] = x4::scene_has_skeleton(*g);
            const auto bytes = x4::write_glb(preview_glb(fit, *g));
            if (bytes.size() <= kMaxPreview) out["glb"] = base64(bytes);
        } catch (const x4::MessageError& e) {
            out["error"] = {{"text", e.message.text}, {"args", e.message.args}};
        }
        return out;
    }
    if (method == "ship.list") {
        json out = json::array();
        if (!ctx.project) return out;
        for (auto& s : x4::project_ships(ctx.project->folder)) {
            std::string state = "missing";
            if (const auto [size, time] = file_stamp(x4::utf8_path(s.source)); size) state = size == s.source_size && time == s.source_time ? "same" : "changed";
            out.push_back({{"id", s.id}, {"ware", s.ware}, {"like", s.like}, {"source", s.source}, {"state", state}, {"triangles", s.triangles},
                           {"options", options_json(s.options)}});
        }
        return out;
    }
    if (method == "ship.export") {  // a ship of the game as .glb for modellers, beside other files in a chosen folder
        const std::string ware = params.value("ware", std::string());
        const auto g = x4::export_ship(*ctx.game, *ctx.index, ware);
        const auto bytes = x4::write_glb(g);
        const auto folder = x4::utf8_path(params.value("folder", std::string()));
        auto file = folder / x4::utf8_path(ware + ".glb");
        for (int n = 2; std::filesystem::exists(file); ++n) file = folder / x4::utf8_path(ware + "_" + std::to_string(n) + ".glb");
        std::ofstream f(file, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.close();
        if (!f) throw x4::Error("cannot write " + utf8(file));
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
            if (!params.value("again", false))
                for (auto& s : x4::project_ships(project.folder))
                    if (s.id == o.id) throw x4::MessageError({x4::L("Your mod already has a ship with the id %1."), {o.id}});
            if (params.contains("picture")) o.picture = unbase64(params.at("picture").get<std::string>());
        } else {
            for (auto& s : x4::project_ships(project.folder))
                if (s.id == params.value("id", std::string())) o = s.options, source = s.source;
            if (source.empty()) throw x4::Error("no such ship");
        }
        tell("read");
        const auto stamp = file_stamp(x4::utf8_path(source));
        const auto g = model(source, o.allow_outside);
        const auto t = like(ctx, o.like);
        // named empties, as in the preview
        {
            std::set<std::string> names;
            for (auto& p : t->points) names.insert(p.name);
            const auto global = x4::gltf_global(*g);
            const auto rough = x4::fit_ship(*g, *t, o);
            for (std::size_t n = 0; n < g->nodes.size(); ++n)
                if (g->nodes[n].mesh < 0 && names.contains(g->nodes[n].name) && !o.points.contains(g->nodes[n].name))
                    o.points[g->nodes[n].name] = x4::ship_point_from_model({global[n][12], global[n][13], global[n][14]}, rough, o);
        }
        tell("fit");
        auto files = x4::import_ship(*ctx.store, *ctx.game, project.dir, *g, *t, o, [&](std::size_t d, std::size_t a) { tell("pictures", d, a); });
        x4::ProjectShip notes;
        notes.id = o.id, notes.ware = files.ware, notes.like = t->ware, notes.source = source, notes.triangles = x4::fit_ship(*g, *t, o).triangles;
        o.picture.clear();  // (written; the notes keep no pictures)
        notes.options = o;
        std::tie(notes.source_size, notes.source_time) = stamp;
        tell("write");
        x4::write_ship(*ctx.base, project.folder, files, notes);
        ctx.reload();
        return {{"id", o.id}, {"ware", files.ware}, {"notes", messages_json(files.notes)}};
    }
    if (method == "ship.remove") {
        x4::remove_ship(*ctx.store, *ctx.base, project.folder, params.value("id", std::string()));
        ctx.reload();
        return true;
    }
    throw x4::Error("unknown request " + method);
}

}  // namespace x4host
