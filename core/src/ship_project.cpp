// Own ships, the project half: meshes, levels of detail, collision, textures, component, macro, ware and their removal
// (x4/ship.h, docs/SHIPS.md)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <set>

#include <meshoptimizer.h>
#include <nlohmann/json.hpp>

#include "project_text.h"
#include "x4/catalog.h"
#include "x4/collision.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/image.h"
#include "x4/index.h"
#include "x4/ship.h"
#include "x4/texture.h"
#include "x4/xmf.h"

namespace x4 {
namespace {

using json = nlohmann::json;
using V3 = std::array<float, 3>;

constexpr const char* kMaterials = "libraries/material_library.xml";
constexpr const char* kComponents = "index/components.xml";
constexpr const char* kIcons = "libraries/icons.xml";

bool simple_id(std::string_view s) {
    return !s.empty() && s.size() <= 40 && s[0] >= 'a' && s[0] <= 'z' &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

std::string backslashes(std::string s) {
    std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}

std::string file_name(const std::filesystem::path& p) {
    const auto s = p.filename().u8string();
    return {s.begin(), s.end()};
}

// ---- the vertex frame as the game's files hold it (docs/formats/xmf.md, "Normals and tangents") ----

std::uint8_t snorm(float c) { return static_cast<std::uint8_t>(std::clamp(std::lround((c + 1) * 127.5f), 0L, 255L)); }

// D3DCOLOR bytes B G R A: x in byte 2, y in byte 1, z in byte 0
void put_frame(std::vector<std::uint8_t>& out, V3 v, std::uint8_t w) { out.insert(out.end(), {snorm(v[2]), snorm(v[1]), snorm(v[0]), w}); }

// per vertex: the tangent, against u as in the game's files, and the sign the shader turns cross(normal, tangent) with
// to point along v: it lies in the normal's fourth byte (shadergl common.vh, ReconstructTangentFrameFromColorSign)
void tangents(const Mesh& m, std::vector<V3>& tan, std::vector<std::uint8_t>& sign) {
    const std::size_t n = m.vertex_count();
    std::vector<V3> du(n, V3{}), dv(n, V3{});
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {
        const std::uint32_t i[3] = {m.indices[t], m.indices[t + 1], m.indices[t + 2]};
        auto P = [&](int k) { const float* q = &m.positions[i[k] * 3]; return V3{q[0], q[1], q[2]}; };
        const V3 e1 = {P(1)[0] - P(0)[0], P(1)[1] - P(0)[1], P(1)[2] - P(0)[2]}, e2 = {P(2)[0] - P(0)[0], P(2)[1] - P(0)[1], P(2)[2] - P(0)[2]};
        const float s1 = m.uvs[i[1] * 2] - m.uvs[i[0] * 2], t1 = m.uvs[i[1] * 2 + 1] - m.uvs[i[0] * 2 + 1];
        const float s2 = m.uvs[i[2] * 2] - m.uvs[i[0] * 2], t2 = m.uvs[i[2] * 2 + 1] - m.uvs[i[0] * 2 + 1];
        const float det = s1 * t2 - s2 * t1;
        if (std::abs(det) < 1e-12f) continue;
        const float r = 1 / det;
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c) {
                du[i[k]][static_cast<std::size_t>(c)] += (e1[static_cast<std::size_t>(c)] * t2 - e2[static_cast<std::size_t>(c)] * t1) * r;
                dv[i[k]][static_cast<std::size_t>(c)] += (e2[static_cast<std::size_t>(c)] * s1 - e1[static_cast<std::size_t>(c)] * s2) * r;
            }
    }
    tan.assign(n, V3{});
    sign.assign(n, 255);
    for (std::size_t v = 0; v < n; ++v) {
        const V3 N = {m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]};
        V3 T = {-du[v][0], -du[v][1], -du[v][2]};
        const float d = T[0] * N[0] + T[1] * N[1] + T[2] * N[2];
        for (int c = 0; c < 3; ++c) T[static_cast<std::size_t>(c)] -= N[static_cast<std::size_t>(c)] * d;
        float l = std::sqrt(T[0] * T[0] + T[1] * T[1] + T[2] * T[2]);
        if (l < 1e-8f) {  // no texture coordinates here: any tangent across the normal
            T = std::abs(N[0]) < 0.9f ? V3{0, -N[2], N[1]} : V3{-N[2], 0, N[0]};
            l = std::sqrt(T[0] * T[0] + T[1] * T[1] + T[2] * T[2]);
        }
        for (auto& c : T) c /= l;
        tan[v] = T;
        const V3 B = {N[1] * T[2] - N[2] * T[1], N[2] * T[0] - N[0] * T[2], N[0] * T[1] - N[1] * T[0]};
        sign[v] = B[0] * dv[v][0] + B[1] * dv[v][1] + B[2] * dv[v][2] >= 0 ? 255 : 0;
    }
}

// a hull mesh as the game writes its own: position, normal, tangent, texture coordinates, tint and masks, 36 bytes
std::vector<std::uint8_t> hull_xmf(const Mesh& m, const std::vector<std::string>& materials) {
    std::vector<V3> tan;
    std::vector<std::uint8_t> sign;
    tangents(m, tan, sign);
    XmfFile f;
    f.primitive = 4;
    f.vertex_count = static_cast<std::uint32_t>(m.vertex_count());
    f.index_count = static_cast<std::uint32_t>(m.indices.size());
    XmfBuffer v;
    v.format = kXmfDeclared, v.compressed = true, v.sections = 1;
    v.item_count = f.vertex_count, v.item_size = 36;
    v.elements = {{kFloat3, kPosition, 0, 0}, {kD3dColor, kNormal, 0, 12}, {kD3dColor, kTangent, 0, 16},
                  {kFloat2, kTexcoord, 0, 20}, {kD3dColor, kColor, 0, 28}, {kD3dColor, kColor, 1, 32}};
    v.data.reserve(std::size_t(v.item_count) * 36);
    for (std::size_t i = 0; i < m.vertex_count(); ++i) {
        const auto* p = reinterpret_cast<const std::uint8_t*>(&m.positions[i * 3]);
        v.data.insert(v.data.end(), p, p + 12);
        put_frame(v.data, {m.normals[i * 3], m.normals[i * 3 + 1], m.normals[i * 3 + 2]}, sign[i]);
        put_frame(v.data, tan[i], 255);
        const auto* uv = reinterpret_cast<const std::uint8_t*>(&m.uvs[i * 2]);
        v.data.insert(v.data.end(), uv, uv + 8);
        v.data.insert(v.data.end(), {255, 255, 255, 255});  // tint: white, the textures' own colours
        v.data.insert(v.data.end(), {0, 0, 0, 0});          // masks: no paint, no dirt
    }
    XmfBuffer ix;
    ix.type = 30, ix.compressed = true, ix.sections = 1, ix.item_count = f.index_count;
    const bool wide = m.vertex_count() > 65535;
    ix.format = wide ? kXmfIndex32 : kXmfIndex16, ix.item_size = wide ? 4 : 2;
    for (auto i : m.indices)
        for (std::uint32_t b = 0; b < ix.item_size; ++b) ix.data.push_back(static_cast<std::uint8_t>(i >> (8 * b)));
    f.buffers = {std::move(v), std::move(ix)};
    for (std::size_t g = 0; g < m.groups.size() && g < 255; ++g)
        f.materials.push_back({m.groups[g].first, m.groups[g].count, materials[std::min(g, materials.size() - 1)]});
    return write_xmf(f);
}

// a collision mesh as the game's: every place once, 32-bit indices, no material (docs/formats/jcs.md)
Mesh welded(const Mesh& m) {
    Mesh out;
    std::map<std::array<float, 3>, std::uint32_t> at;
    std::vector<std::uint32_t> remap(m.vertex_count());
    for (std::size_t v = 0; v < m.vertex_count(); ++v) {
        auto [it, fresh] = at.try_emplace({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]}, static_cast<std::uint32_t>(out.vertex_count()));
        if (fresh) out.positions.insert(out.positions.end(), {m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
        remap[v] = it->second;
    }
    for (auto i : m.indices) out.indices.push_back(remap[i]);
    return out;
}

std::vector<std::uint8_t> collision_xmf(const Mesh& c) {
    XmfFile f;
    f.primitive = 4;
    f.vertex_count = static_cast<std::uint32_t>(c.vertex_count());
    f.index_count = static_cast<std::uint32_t>(c.indices.size());
    XmfBuffer v;
    v.type = kPosition, v.format = kFloat3, v.compressed = true, v.sections = 1, v.item_count = f.vertex_count, v.item_size = 12;
    const auto* p = reinterpret_cast<const std::uint8_t*>(c.positions.data());
    v.data.assign(p, p + c.positions.size() * 4);
    XmfBuffer ix;
    ix.type = 30, ix.format = kXmfIndex32, ix.compressed = true, ix.sections = 1, ix.item_count = f.index_count, ix.item_size = 4;
    const auto* q = reinterpret_cast<const std::uint8_t*>(c.indices.data());
    ix.data.assign(q, q + c.indices.size() * 4);
    f.buffers = {std::move(v), std::move(ix)};
    return write_xmf(f);
}

// a simpler hull: every material group alone, its open edges kept so that groups still meet
Mesh simplified(const Mesh& m, float share) {
    Mesh out;
    std::vector<std::uint32_t> used(m.vertex_count(), ~0u);
    for (auto& g : m.groups) {
        std::vector<std::uint32_t> src(m.indices.begin() + g.first, m.indices.begin() + g.first + g.count), dst(src.size());
        const auto target = static_cast<std::size_t>(std::max(3.0f, src.size() * share)) / 3 * 3;
        float error = 0;
        dst.resize(meshopt_simplify(dst.data(), src.data(), src.size(), m.positions.data(), m.vertex_count(), 12, target, 0.05f,
                                    meshopt_SimplifyLockBorder, &error));
        const auto first = static_cast<std::uint32_t>(out.indices.size());
        for (auto i : dst) {
            if (used[i] == ~0u) {
                used[i] = static_cast<std::uint32_t>(out.vertex_count());
                out.positions.insert(out.positions.end(), {m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]});
                out.normals.insert(out.normals.end(), {m.normals[i * 3], m.normals[i * 3 + 1], m.normals[i * 3 + 2]});
                out.uvs.insert(out.uvs.end(), {m.uvs[i * 2], m.uvs[i * 2 + 1]});
            }
            out.indices.push_back(used[i]);
        }
        out.groups.push_back({g.material, first, static_cast<std::uint32_t>(dst.size())});
    }
    return out;
}

// ---- notes ----

json to_json(const ProjectShip& s) {
    json points = json::object();
    for (auto& [name, t] : s.options.points) points[name] = {t.pos[0], t.pos[1], t.pos[2], t.rot[0], t.rot[1], t.rot[2], t.rot[3]};
    const auto& o = s.options;
    return {{"id", s.id}, {"ware", s.ware}, {"like", s.like}, {"source", s.source}, {"sourceSize", s.source_size}, {"sourceTime", s.source_time},
            {"forward", to_string(o.forward)}, {"up", to_string(o.up)}, {"fit", o.fit}, {"scale", o.scale}, {"centre", o.centre},
            {"offset", o.offset}, {"points", points}, {"maxTexture", o.max_texture}, {"name", o.name}, {"description", o.description},
            {"lods", o.lods}, {"triangles", s.triangles}};
}

ProjectShip from_json(const json& j) {
    ProjectShip s;
    s.id = j.at("id").get<std::string>();
    s.ware = j.value("ware", std::string());
    s.like = j.value("like", std::string());
    s.source = j.value("source", std::string());
    s.source_size = j.value("sourceSize", std::uint64_t(0));
    s.source_time = j.value("sourceTime", std::int64_t(0));
    auto& o = s.options;
    o.id = s.id, o.like = s.like;
    o.forward = parse_axis(j.value("forward", std::string("+z")));
    o.up = parse_axis(j.value("up", std::string("+y")));
    o.fit = j.value("fit", true);
    o.scale = j.value("scale", 1.0f);
    o.centre = j.value("centre", true);
    o.offset = j.value("offset", o.offset);
    o.max_texture = j.value("maxTexture", o.max_texture);
    o.name = j.value("name", std::string());
    o.description = j.value("description", std::string());
    o.lods = j.value("lods", o.lods);
    for (auto& [name, v] : j.value("points", json::object()).items())
        if (v.is_array() && v.size() == 7) {
            Transform t;
            for (int k = 0; k < 3; ++k) t.pos[static_cast<std::size_t>(k)] = v[static_cast<std::size_t>(k)].get<float>();
            for (int k = 0; k < 4; ++k) t.rot[static_cast<std::size_t>(k)] = v[static_cast<std::size_t>(3 + k)].get<float>();
            o.points[name] = t;
        }
    s.triangles = j.value("triangles", std::size_t(0));
    return s;
}

std::filesystem::path notes_folder(const std::filesystem::path& project) { return project / ".x4kit" / "ships"; }

std::string data_folder(const std::string& size, const std::string& ware) { return "assets/units/size_" + size + "/" + ware + "_data"; }
std::string texture_folder(const std::string& ware) { return "assets/textures/" + ware; }

std::string size_of_ware(std::string_view ware) {  // ship_own_<size>_<id>
    const auto a = ware.find('_', 5), b = ware.find('_', a + 1);
    return a == ware.npos || b == ware.npos ? std::string() : std::string(ware.substr(a + 1, b - a - 1));
}

// the component: the template's, without its hull's parts and lights, with one part for the new hull
void build_component(pugi::xml_node comp, const ShipTemplate& like, const ShipFit& fit, const std::string& name, const std::string& geometry,
                     const std::vector<std::string>& materials, std::size_t lods) {
    comp.attribute("name").set_value(name.c_str());
    comp.child("source").attribute("geometry").set_value(backslashes(geometry).c_str());
    std::map<std::string, Transform> placed;
    for (auto& p : fit.points) placed[p.name] = p.place;
    std::set<std::string> removed;  // parts that go
    auto connections = comp.child("connections");
    for (auto c : connections.children("connection"))
        for (auto p : c.child("parts").children("part")) removed.insert(p.attribute("name").value());
    // connections that held parts go; the others stay, placed anew where they are points, without parents that went
    for (auto c = connections.first_child(); c;) {
        auto next = c.next_sibling();
        if (c.child("parts")) {
            connections.remove_child(c);
        } else {
            const std::string parent = c.attribute("parent").value();
            if (!parent.empty() && removed.contains(parent)) c.remove_attribute("parent");
            c.remove_child("animations");
            if (auto it = placed.find(c.attribute("name").value()); it != placed.end()) {
                c.remove_child("offset");
                auto o = c.prepend_child("offset");
                auto pos = o.append_child("position");
                pos.append_attribute("x") = it->second.pos[0];
                pos.append_attribute("y") = it->second.pos[1];
                pos.append_attribute("z") = it->second.pos[2];
                const auto& q = it->second.rot;
                if (q != std::array<float, 4>{0, 0, 0, 1}) {
                    auto r = o.append_child("quaternion");
                    r.append_attribute("qx") = q[0], r.append_attribute("qy") = q[1], r.append_attribute("qz") = q[2], r.append_attribute("qw") = q[3];
                }
            }
        }
        c = next;
    }
    // the hull: one part, as the Star Wars total conversion's and many game ships' hulls are (docs/SHIPS.md)
    auto hull = connections.insert_child_before("connection", connections.find_child_by_attribute("connection", "name", "space").next_sibling());
    if (!hull) hull = connections.append_child("connection");
    hull.append_attribute("name") = "con_hull_x4kit";
    hull.append_attribute("tags") = "part ";
    hull.append_child("offset");
    auto part = hull.append_child("parts").append_child("part");
    part.append_attribute("name") = "part_main";
    auto lod_list = part.append_child("lods");
    for (std::size_t l = 0; l < lods; ++l) {
        auto lod = lod_list.append_child("lod");
        lod.append_attribute("index") = static_cast<unsigned>(l);
        auto ms = lod.append_child("materials");
        for (std::size_t i = 0; i < materials.size(); ++i) {
            auto m = ms.append_child("material");
            m.append_attribute("id") = static_cast<unsigned>(i + 1);
            m.append_attribute("ref") = materials[i].c_str();
        }
    }
    auto size = [&](const char* tag) {
        auto s = part.append_child(tag);
        auto mx = s.append_child("max"), ce = s.append_child("center");
        const auto& b = fit.bounds;
        for (int k = 0; k < 3; ++k) {
            const char* axis[] = {"x", "y", "z"};
            mx.append_attribute(axis[k]) = (b.max[static_cast<std::size_t>(k)] - b.min[static_cast<std::size_t>(k)]) / 2;
            ce.append_attribute(axis[k]) = (b.max[static_cast<std::size_t>(k)] + b.min[static_cast<std::size_t>(k)]) / 2;
        }
    };
    size("size");
    size("size_raw");
    // lights belonged to the template's hull; trails follow the exhaust points
    for (auto layer : comp.child("layers").children("layer")) {
        layer.remove_child("lights");
        std::size_t trail = 0;
        for (auto e : layer.child("trailemitters").children("emitter")) {
            const auto it = placed.find(std::format("trail:{}", trail++));
            if (it == placed.end()) continue;
            e.remove_child("offset");
            auto pos = e.append_child("offset").append_child("position");
            pos.append_attribute("x") = it->second.pos[0], pos.append_attribute("y") = it->second.pos[1], pos.append_attribute("z") = it->second.pos[2];
        }
    }
    (void)like;
}

}  // namespace

std::string ship_ware_id(std::string_view size, std::string_view id) { return "ship_own_" + std::string(size) + "_" + std::string(id); }

std::vector<ProjectShip> project_ships(const std::filesystem::path& project) {
    std::vector<ProjectShip> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(notes_folder(project), ec)) {
        if (e.path().extension() != ".json") continue;
        try {
            std::ifstream f(e.path(), std::ios::binary);
            auto s = from_json(json::parse(f));
            if (simple_id(s.id) && file_name(e.path()) == s.id + ".json") out.push_back(std::move(s));
        } catch (const std::exception&) {  // (a broken note is left alone)
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

ShipFiles import_ship(const EntityStore& store, const GameFs& fs, const std::string& mod, const GltfFile& model, const ShipTemplate& like,
                      const ShipImportOptions& o, const std::function<void(std::size_t, std::size_t)>& progress) {
    (void)fs;
    if (!simple_id(o.id)) throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {o.id}});
    if (mod.empty() || mod.find_first_of("/\\:") != mod.npos) throw Error("the mod's id cannot be part of a path: " + mod);
    if (like.ware.empty()) throw MessageError({L("%1 is sold by no ware: choose a ship of the game as the template."), {like.macro}});
    const auto* kind = find_entity_kind("ship");
    if (!kind) throw Error("no entity kind ship");
    std::size_t done = 0;
    const std::size_t all = 6 + model.materials.size() * 4;
    auto step = [&] {
        if (progress) progress(std::min(++done, all), all);
    };

    ShipFiles out;
    out.ware = ship_ware_id(like.size, o.id);
    out.macro = out.ware + "_macro";
    out.component = out.ware;
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    const std::string own = "extensions/" + mod + "/";

    const ShipFit fit = fit_ship(model, like, o);
    out.notes = fit.notes;
    step();

    // the ware and its macro: a copy of the template's (the entity store gives it its own macro, index entry, name and
    // picture); a second import keeps them and replaces the rest
    const bool again = static_cast<bool>(store.read(*kind, out.ware, 44));
    std::string name = o.name;
    if (!again) {
        out.documents = store.duplicate(*kind, like.ware, out.ware, name, 44);
    }
    // the macro file the copy got (or has): its component is the new one
    std::string macro_path;
    for (auto& [path, doc] : out.documents)
        if (path.ends_with("/" + out.macro + ".xml")) macro_path = path;
    if (macro_path.empty()) {
        const auto m = store.index().macros.resolve(out.macro);
        if (!m) throw Error("the ship's macro is missing: " + out.macro);
        macro_path = m->path;
        auto doc = std::make_unique<pugi::xml_document>();
        doc->reset(*store.document(macro_path));
        out.documents[macro_path] = std::move(doc);
    }
    auto macro = out.documents[macro_path]->document_element().find_child_by_attribute("macro", "name", out.macro.c_str());
    macro.child("component").attribute("ref").set_value(out.component.c_str());
    // its own description, in the ware and the macro as the game's wares have it (docs/ENTITIES.md)
    if (!o.description.empty()) {
        auto& wares = editable_document(out.documents, documents, kind->file);
        auto ware = wares.document_element().find_child_by_attribute("ware", "id", out.ware.c_str());
        auto ident = macro.child("properties").child("identification");
        const std::string now = ware.attribute("description").value();
        const std::string like_description = wares.document_element().find_child_by_attribute("ware", "id", like.ware.c_str()).attribute("description").value();
        const std::string ref = write_project_text(out.documents, documents, mod, again && now != like_description ? now : "", escape_text(o.description), 44);
        if (!ware.attribute("description")) ware.append_attribute("description");
        ware.attribute("description").set_value(ref.c_str());
        if (!ident.attribute("description")) ident.append_attribute("description");
        ident.attribute("description").set_value(ref.c_str());
    }
    // its picture: one icon of its own, which the macro names and the menus' picture by macro name shows as well
    if (!o.picture.empty()) {
        const std::string file = "assets/textures/ui/shipicon/" + out.ware;
        out.files.push_back({file + ".gz", ship_icon_file(decode_image(o.picture))});
        auto& icons = editable_document(out.documents, documents, kIcons);
        auto root = icons.document_element();
        for (const auto& n : {out.ware, "ship_" + out.macro})
            while (auto old = root.find_child_by_attribute("icon", "name", n.c_str())) root.remove_child(old);
        for (const auto& n : {out.ware, "ship_" + out.macro}) {
            auto icon = root.append_child("icon");
            icon.append_attribute("name") = n.c_str();
            icon.append_attribute("texture") = backslashes(own + file + ".tga").c_str();  // (as the game's own entries are written)
            icon.append_attribute("height") = 128;
            icon.append_attribute("width") = 128;
        }
        auto ident = macro.child("properties").child("identification");
        if (!ident.attribute("icon")) ident.append_attribute("icon");
        ident.attribute("icon").set_value(out.ware.c_str());
    }
    step();

    // materials: one per material of the model, on the game's hull shader with its own pictures
    const auto library = store.document(kMaterials, false);
    if (library->document_element().find_child_by_attribute("collection", "name", out.ware.c_str()))
        throw MessageError({L("The game already has materials called %1: choose another id."), {out.ware}});
    auto& lib = editable_document(out.documents, documents, kMaterials);
    while (auto c = lib.document_element().find_child_by_attribute("collection", "name", out.ware.c_str())) lib.document_element().remove_child(c);
    auto collection = lib.document_element().append_child("collection");  // (at the end: no other mod's entry becomes an anchor)
    collection.append_attribute("name") = out.ware.c_str();
    const auto hull_material = library->document_element().select_node("collection[@name='generic']/material[@name='generic_p1_hulltexture']").node();
    std::vector<std::string> material_names;
    std::map<int, std::optional<Image>> decoded;
    auto image = [&](int index) -> const Image* {
        if (index < 0 || index >= static_cast<int>(model.images.size())) return nullptr;
        auto [it, fresh] = decoded.try_emplace(index);
        if (fresh) {
            const auto& f = model.images[static_cast<std::size_t>(index)];
            try {
                if (!f.bytes.empty()) it->second = decode_image(f.bytes);
            } catch (const Error&) {
                out.notes.push_back({L("The picture %1 cannot be read and is left out."), {f.name}});
            }
        }
        return it->second ? &*it->second : nullptr;
    };
    auto solid = [](std::array<std::uint8_t, 4> c) {
        Image img{4, 4, {}};
        for (int i = 0; i < 16; ++i) img.rgba.insert(img.rgba.end(), c.begin(), c.end());
        return img;
    };
    auto texture = [&](const std::string& stem, const Image& img, TextureKind kind) {
        const std::string path = texture_folder(out.ware) + "/" + stem;
        out.files.push_back({path + ".gz", gzip(write_dds(img, kind, static_cast<std::uint32_t>(o.max_texture)))});
        return backslashes(own + path);
    };
    auto srgb = [](float linear) {
        const float v = std::clamp(linear, 0.0f, 1.0f);
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
    };
    std::set<std::string> taken;
    for (std::size_t g = 0; g < fit.group_material.size(); ++g) {
        const int mi = fit.group_material[g];
        const GltfMaterial m = mi >= 0 && mi < static_cast<int>(model.materials.size()) ? model.materials[static_cast<std::size_t>(mi)] : GltfMaterial{"", {0.7f, 0.7f, 0.7f, 1}, 0, 0.6f};
        std::string mname;
        for (char c : m.name.empty() ? std::string("hull") : m.name)
            mname += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
        mname = mname.substr(0, 40);
        while (!taken.insert(mname).second) mname += "_";
        material_names.push_back(out.ware + "." + mname);
        auto e = collection.append_child("material");
        e.append_attribute("name") = mname.c_str();
        e.append_attribute("shader") = "P1_complex_surface.fx";
        e.append_attribute("blendmode") = "NONE";
        e.append_attribute("preview") = "none";
        auto props = e.append_child("properties");
        auto prop = [&](const char* type, const char* key, const std::string& value) {
            auto p = props.append_child("property");
            p.append_attribute("type") = type;
            p.append_attribute("name") = key;
            p.append_attribute("value") = value.c_str();
        };
        // base colour times its factor; without a picture, the factor alone
        Image diffuse = image(m.base_image) ? *image(m.base_image) : solid({255, 255, 255, 255});
        const std::array<float, 3> f{srgb(m.base_color[0]), srgb(m.base_color[1]), srgb(m.base_color[2])};
        if (f != std::array<float, 3>{1, 1, 1})
            for (std::size_t i = 0; i < diffuse.rgba.size(); i += 4)
                for (int k = 0; k < 3; ++k) diffuse.rgba[i + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(std::lround(diffuse.rgba[i + static_cast<std::size_t>(k)] * f[static_cast<std::size_t>(k)]));
        prop("BitMap", "diffuse_map", texture(mname + "_diff", diffuse, TextureKind::Color));
        step();
        const Image* normal = image(m.normal_image);
        prop("BitMap", "normal_map", texture(mname + "_normal", normal ? *normal : solid({128, 128, 255, 255}), TextureKind::Normal));
        step();
        // smoothness is 1 - roughness, metalness as it is (glTF: green and blue of one picture; FBX, OBJ: one each)
        Image smooth = solid({static_cast<std::uint8_t>(std::lround(255 * (1 - m.roughness))), 0, 0, 255});
        Image metal = solid({static_cast<std::uint8_t>(std::lround(255 * m.metallic)), 0, 0, 255});
        if (const Image* mr = image(m.metal_rough_image)) {
            smooth = metal = *mr;
            for (std::size_t i = 0; i < mr->rgba.size(); i += 4) {
                smooth.rgba[i] = static_cast<std::uint8_t>(255 - std::lround(mr->rgba[i + 1] * m.roughness));
                metal.rgba[i] = static_cast<std::uint8_t>(std::lround(mr->rgba[i + 2] * m.metallic));
            }
        }
        if (const Image* r = image(m.roughness_image)) {
            smooth = *r;
            for (std::size_t i = 0; i < r->rgba.size(); i += 4) smooth.rgba[i] = static_cast<std::uint8_t>(255 - r->rgba[i]);
        }
        if (const Image* r = image(m.metallic_image)) metal = *r;
        prop("BitMap", "smooth_map", texture(mname + "_smooth", smooth, TextureKind::Gray));
        prop("BitMap", "metal_map", texture(mname + "_metal", metal, TextureKind::Gray));
        step();
        const bool glows = m.emissive[0] + m.emissive[1] + m.emissive[2] > 0.001f;
        if (glows) {
            Image glow = image(m.emissive_image) ? *image(m.emissive_image) : solid({255, 255, 255, 255});
            for (std::size_t i = 0; i < glow.rgba.size(); i += 4)
                for (int k = 0; k < 3; ++k) glow.rgba[i + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(std::lround(glow.rgba[i + static_cast<std::size_t>(k)] * srgb(m.emissive[static_cast<std::size_t>(k)])));
            prop("BitMap", "color_glow_map", texture(mname + "_glow", glow, TextureKind::Color));
        }
        step();
        // the rest as the game's own hull material has it: dirt, fine detail, strengths
        for (auto p : hull_material.child("properties").children("property")) {
            const std::string key = p.attribute("name").value();
            if (key == "diffuse_map" || key == "normal_map" || key == "smooth_map" || key == "metal_map" || key == "color_glow_map") continue;
            if (key == "color_glowStr" && !glows) continue;
            props.append_copy(p);
        }
        if (glows && !props.find_child_by_attribute("property", "name", "color_glowStr")) prop("Float", "color_glowStr", "1.0");
    }

    // the meshes: LOD 0 as fitted, three simpler ones; collision from LOD 0 and 1 as the game's files are made
    const std::string data = data_folder(like.size, out.ware);
    std::vector<Mesh> lods = {fit.hull};
    for (float share : o.lods)
        if (share > 0 && share < 1 && fit.triangles * share >= 64) lods.push_back(simplified(fit.hull, share));
    for (std::size_t l = 0; l < lods.size(); ++l) out.files.push_back({data + std::format("/part_main-lod{}.xmf", l), hull_xmf(lods[l], material_names)});
    step();
    const Mesh c0 = welded(lods[0]), c1 = welded(lods.size() > 1 ? lods[1] : lods[0]);
    out.files.push_back({data + "/part_main-collision.xmf", collision_xmf(c0)});
    if (lods.size() > 1) out.files.push_back({data + "/part_main-collision1.xmf", collision_xmf(c1)});
    // the hull a ship collides with: pieces, so that the space between wings and below a hull stays free
    const std::size_t pieces = like.size == "s" ? 6 : like.size == "m" ? 10 : like.size == "l" ? 20 : 32;
    const Mesh& rough = lods.size() > 2 ? lods[2] : lods.back();
    out.files.push_back({data + "/part_main-hull.jcs", write_hull_jcs(convex_pieces(rough.positions, rough.indices, pieces))});
    out.files.push_back({data + "/part_main-mesh.jcs", write_mesh_jcs(c1.positions, c1.indices)});
    step();

    // the component, in a file of the mod's own, and its index entry
    const auto template_doc = store.document(like.component_file);
    auto comp_doc = std::make_unique<pugi::xml_document>();
    auto comps = comp_doc->append_child("components");
    auto comp = comps.append_copy(find_component(*template_doc, like.component));
    build_component(comp, like, fit, out.component, own + data, material_names, lods.size());
    const std::string comp_path = own + "assets/units/size_" + like.size + "/" + out.component + ".xml";
    out.documents[comp_path] = std::move(comp_doc);
    auto& index = editable_document(out.documents, documents, kComponents);
    while (auto e = index.document_element().find_child_by_attribute("entry", "name", out.component.c_str())) index.document_element().remove_child(e);
    auto entry = index.document_element().append_child("entry");
    entry.append_attribute("name") = out.component.c_str();
    entry.append_attribute("value") = backslashes(comp_path.substr(0, comp_path.size() - 4)).c_str();
    step();
    return out;
}

std::vector<std::string> write_ship(const GameFs& base, const std::filesystem::path& project, const ShipFiles& files, const ProjectShip& notes) {
    std::vector<std::string> written;
    for (auto& w : write_project_files(base, project, files.documents))
        if (w.ops) written.push_back(w.path);
    std::error_code ec;
    // what an earlier import of this ship wrote, and this one does not
    std::set<std::string> now;
    for (auto& [path, bytes] : files.files) now.insert(path);
    const auto size = size_of_ware(files.ware);
    for (const auto& folder : {project / utf8_path(data_folder(size, files.ware)), project / utf8_path(texture_folder(files.ware))})
        for (auto& e : std::filesystem::directory_iterator(folder, ec)) {
            const auto rel = e.path().lexically_relative(project).generic_u8string();
            if (!now.contains(std::string(rel.begin(), rel.end()))) std::filesystem::remove(e.path(), ec);
        }
    for (auto& [path, bytes] : files.files) {
        const auto disk = project / utf8_path(path);
        std::filesystem::create_directories(disk.parent_path());
        std::ofstream f(disk, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.close();
        if (!f) throw Error("cannot write " + path);
        written.push_back(path);
    }
    std::filesystem::create_directories(notes_folder(project));
    std::ofstream(notes_folder(project) / utf8_path(notes.id + ".json"), std::ios::binary) << to_json(notes).dump(2) << "\n";
    return written;
}

void remove_ship(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, const std::string& id) {
    if (!simple_id(id)) throw Error("bad id");
    std::string ware;
    for (auto& s : project_ships(project))
        if (s.id == id) ware = s.ware;
    if (ware.empty()) throw MessageError({L("The mod has no imported ship %1."), {id}});
    const auto* kind = find_entity_kind("ship");
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    EditedFiles files;
    if (store.read(*kind, ware, 44)) files = store.remove(*kind, ware);
    if (!store.document(kMaterials, false)->document_element().find_child_by_attribute("collection", "name", ware.c_str())) {
        auto& lib = editable_document(files, documents, kMaterials);
        while (auto c = lib.document_element().find_child_by_attribute("collection", "name", ware.c_str())) lib.document_element().remove_child(c);
    }
    auto& index = editable_document(files, documents, kComponents);
    while (auto e = index.document_element().find_child_by_attribute("entry", "name", ware.c_str())) index.document_element().remove_child(e);
    if (store.document(kIcons)->document_element().find_child_by_attribute("icon", "name", ware.c_str())) {
        auto& icons = editable_document(files, documents, kIcons);
        while (auto i = icons.document_element().find_child_by_attribute("icon", "name", ware.c_str())) icons.document_element().remove_child(i);
    }
    std::error_code ec;
    std::filesystem::remove(project / utf8_path("assets/textures/ui/shipicon/" + ware + ".gz"), ec);
    for (auto p : {"assets/textures/ui/shipicon", "assets/textures/ui"}) std::filesystem::remove(project / p, ec);
    const std::string size = size_of_ware(ware);
    files["extensions/" + store.project_dir() + "/assets/units/size_" + size + "/" + ware + ".xml"] = nullptr;
    for (auto& [path, doc] : store.unused_texts(files)) files[path] = std::move(doc);
    write_project_files(base, project, files);
    for (auto& folder : {data_folder(size, ware), texture_folder(ware)}) std::filesystem::remove_all(project / utf8_path(folder), ec);
    std::filesystem::remove(notes_folder(project) / utf8_path(id + ".json"), ec);
    for (auto p : {"assets/units/size_" + size, std::string("assets/units"), std::string("assets/textures"), std::string("assets"),
                   std::string(".x4kit/ships"), std::string(".x4kit")})
        std::filesystem::remove(project / utf8_path(p), ec);  // (only when empty)
}

std::vector<std::uint8_t> ship_icon_file(const Image& picture) {
    // 128 x 128, uncompressed 32 bits, one level: as assets/textures/ui/shipicon/*.gz are
    const Image img = resample(picture, 128, 128);
    std::vector<std::uint8_t> dds;
    auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) dds.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    dds.insert(dds.end(), {'D', 'D', 'S', ' '});
    u32(124), u32(0x100f), u32(128), u32(128), u32(128 * 4), u32(0), u32(1);
    for (int i = 0; i < 11; ++i) u32(0);
    u32(32), u32(0x41), u32(0), u32(32), u32(0xff0000), u32(0xff00), u32(0xff), u32(0xff000000);
    u32(0x1000), u32(0), u32(0), u32(0), u32(0);
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) dds.insert(dds.end(), {img.rgba[i + 2], img.rgba[i + 1], img.rgba[i], img.rgba[i + 3]});
    return gzip(dds);
}

}  // namespace x4

namespace x4 {

std::vector<ProjectChange> with_ship_changes(const std::filesystem::path& project, const std::string& mod, std::vector<ProjectChange> changes) {
    const auto mine = project_ships(project);
    if (mine.empty()) return changes;
    // what an imported ship is made of is the ship: its files and its entries in the shared libraries go under its row
    std::vector<std::string> own;
    for (auto& s : mine) {
        const auto size = size_of_ware(s.ware);
        const std::string root = "extensions/" + mod + "/";
        for (const auto& p : {data_folder(size, s.ware) + "/", texture_folder(s.ware) + "/", "assets/textures/ui/shipicon/" + s.ware + ".",
                              "assets/units/size_" + size + "/" + s.ware + ".xml"})
            own.push_back(root + p);
    }
    const bool only_ships = std::none_of(changes.begin(), changes.end(), [&](auto& c) {
        return c.kind.empty() && (c.path == "index/components.xml" || c.path == kMaterials || c.path == kIcons) &&
               std::none_of(mine.begin(), mine.end(), [&](auto& s) { return c.target.find(s.ware) != std::string::npos; }) && !c.target.empty();
    });
    std::erase_if(changes, [&](auto& c) {
        if (!c.kind.empty()) return false;
        if (std::any_of(own.begin(), own.end(), [&](auto& p) { return c.path.starts_with(p); })) return true;
        return only_ships && (c.path == "index/components.xml" || c.path == kMaterials || c.path == kIcons);
    });
    for (auto& s : mine)
        for (auto& c : changes)
            if (c.kind == "ship" && c.id == s.ware && c.field.empty()) c.where = "imported";  // (the editor offers "read again")
    return changes;
}

}  // namespace x4
