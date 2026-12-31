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

#include "own_meshes.h"
#include "own_motion.h"
#include "project_text.h"
#include "shell.h"
#include "weapon_parts.h"
#include "x4/catalog.h"
#include "pad.h"
#include "x4/files.h"
#include "x4/collision.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/image.h"
#include "x4/index.h"
#include "x4/map_edit.h"
#include "x4/md5.h"
#include "x4/model.h"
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
constexpr const char* kModules = "libraries/modules.xml";
constexpr const char* kModuleGroups = "libraries/modulegroups.xml";
constexpr const char* kMacros = "index/macros.xml";
constexpr const char* kRoomGroups = "libraries/roomgroups.xml";
constexpr const char* kFloorMesh = "part_floor";

bool simple_id(std::string_view s) {
    return !s.empty() && s.size() <= 40 && s[0] >= 'a' && s[0] <= 'z' &&
           std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

}  // namespace

std::string backslashes(std::string s) {
    std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}

namespace {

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

}  // namespace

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
    const bool tinted = m.colors.size() == m.vertex_count() * 4 && m.masks.size() == m.colors.size();
    for (std::size_t i = 0; i < m.vertex_count(); ++i) {
        const auto* p = reinterpret_cast<const std::uint8_t*>(&m.positions[i * 3]);
        v.data.insert(v.data.end(), p, p + 12);
        put_frame(v.data, {m.normals[i * 3], m.normals[i * 3 + 1], m.normals[i * 3 + 2]}, sign[i]);
        put_frame(v.data, tan[i], 255);
        const auto* uv = reinterpret_cast<const std::uint8_t*>(&m.uvs[i * 2]);
        v.data.insert(v.data.end(), uv, uv + 8);
        // (a D3DCOLOR lies as b g r a)
        if (tinted) for (auto* c : {&m.colors[i * 4], &m.masks[i * 4]}) v.data.insert(v.data.end(), {c[2], c[1], c[0], c[3]});
        else v.data.insert(v.data.end(), {255, 255, 255, 255, 0, 0, 0, 0});  // tint: white, the textures' own colours; masks: no paint, no dirt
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

namespace {

void copy_tint(Mesh& to, const Mesh& from, std::uint32_t v) {
    if (from.colors.size() != from.vertex_count() * 4 || from.masks.size() != from.colors.size()) return;
    const auto at = static_cast<std::ptrdiff_t>(v) * 4;
    to.colors.insert(to.colors.end(), from.colors.begin() + at, from.colors.begin() + at + 4);
    to.masks.insert(to.masks.end(), from.masks.begin() + at, from.masks.begin() + at + 4);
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
                copy_tint(out, m, i);
            }
            out.indices.push_back(used[i]);
        }
        out.groups.push_back({g.material, first, static_cast<std::uint32_t>(dst.size())});
    }
    return out;
}

// ---- notes ----

json places_json(const std::map<std::string, Transform>& places) {
    json out = json::object();
    for (auto& [name, t] : places) out[name] = {t.pos[0], t.pos[1], t.pos[2], t.rot[0], t.rot[1], t.rot[2], t.rot[3]};
    return out;
}

std::map<std::string, Transform> places_from(const json& j) {
    std::map<std::string, Transform> out;
    for (auto& [name, v] : j.items())
        if (v.is_array() && v.size() == 7) {
            Transform t;
            for (std::size_t k = 0; k < 3; ++k) t.pos[k] = v[k].get<float>();
            for (std::size_t k = 0; k < 4; ++k) t.rot[k] = v[3 + k].get<float>();
            out[name] = t;
        }
    return out;
}

json to_json(const ProjectShip& s) {
    const json points = places_json(s.options.points);
    const auto& o = s.options;
    json out = {{"id", s.id}, {"ware", s.ware}, {"like", s.like}, {"source", s.source}, {"sourceSize", s.source_size}, {"sourceTime", s.source_time},
            {"forward", to_string(o.forward)}, {"up", to_string(o.up)}, {"fit", o.fit}, {"scale", o.scale}, {"centre", o.centre},
            {"offset", o.offset}, {"points", points}, {"maxTexture", o.max_texture}, {"name", o.name}, {"description", o.description},
            {"lods", o.lods}, {"triangles", s.triangles}};
    if (s.kind != OwnKind::Ship) {
        out["kind"] = to_string(s.kind), out["folder"] = s.folder;
        if (s.kind == OwnKind::Weapon) out["bullet"] = o.bullet;
        else out["factions"] = o.factions;
    }
    if (s.kind == OwnKind::Weapon || !o.pieces.empty()) out["pieces"] = o.pieces;
    for (auto& [name, c] : o.clips) out["clips"][name] = {{"when", to_string(c.when)}, {"reverse", c.reverse}};
    for (auto& [name, p] : o.poses) out["poses"][name] = {{"when", to_string(p.when)}, {"turn", p.turn}, {"shift", p.shift}, {"seconds", p.seconds}};
    if (!o.shell.empty()) {
        json shell = json::object();
        for (auto& [part, fate] : o.shell) shell[part] = to_string(fate);
        out["shell"] = shell;
    }
    if (o.cockpit) out["cockpit"] = true;
    if (!s.written.empty()) out["written"] = s.written;
    if (!s.places.empty()) out["places"] = places_json(s.places);
    if (o.bare) out["bare"] = true;
    if (o.invisible) out["invisible"] = true;
    if (!o.size.empty()) out["size"] = o.size;
    if (s.kind == OwnKind::Cockpit) out["component"] = s.component, out["ships"] = o.ships;
    return out;
}

ProjectShip from_json(const json& j) {
    ProjectShip s;
    s.id = j.at("id").get<std::string>();
    s.ware = j.value("ware", std::string());
    s.like = j.value("like", std::string());
    s.source = j.value("source", std::string());
    s.source_size = j.value("sourceSize", std::uint64_t(0));
    s.source_time = j.value("sourceTime", std::int64_t(0));
    s.written = j.value("written", std::string());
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
    o.points = places_from(j.value("points", json::object()));
    s.places = places_from(j.value("places", json::object()));
    s.triangles = j.value("triangles", std::size_t(0));
    s.kind = parse_own_kind(j.value("kind", std::string("ship")));
    s.folder = j.value("folder", std::string());
    o.pieces = j.value("pieces", o.pieces);
    for (auto& [name, c] : j.value("clips", json::object()).items()) o.clips[name] = {parse_move_when(c.at("when").get<std::string>()), c.value("reverse", false)};
    for (auto& [name, p] : j.value("poses", json::object()).items()) {
        OwnPose pose;
        pose.when = parse_move_when(p.at("when").get<std::string>());
        pose.turn = p.value("turn", pose.turn), pose.shift = p.value("shift", pose.shift), pose.seconds = p.value("seconds", pose.seconds);
        o.poses[name] = pose;
    }
    o.bullet = j.value("bullet", std::string());
    o.factions = j.value("factions", true);
    for (auto& [part, fate] : j.value("shell", json::object()).items()) o.shell[part] = parse_shell_fate(fate.get<std::string>());
    o.cockpit = j.value("cockpit", false);
    o.bare = j.value("bare", false), o.invisible = j.value("invisible", false), o.size = j.value("size", std::string());
    o.ships = j.value("ships", o.ships);
    s.component = j.value("component", std::string());
    return s;
}

std::filesystem::path notes_folder(const std::filesystem::path& project, OwnKind kind) {
    return project / ".x4kit" / (kind == OwnKind::Ship ? "ships" : kind == OwnKind::Module ? "modules" : kind == OwnKind::Weapon ? "weapons" : kind == OwnKind::Pad ? "pads" : kind == OwnKind::Gate ? "gatemodels" : "cockpits");
}

std::string script_file(const std::string& ware) { return "md/x4kit_" + ware + ".xml"; }  // what plays a ship's own moving parts (own_motion.h)
std::string data_folder(const std::string& folder, const std::string& ware) { return folder + "/" + ware + "_data"; }
// the component file of a hull that lies outside its thing's own component (shell.h)
std::string hull_file(const std::string& folder, const std::string& ware) { return folder + "/" + ware + "_hull.xml"; }
// the room an own floor lies in, its component and macro
std::string floor_file(const std::string& folder, const std::string& ware) { return folder + "/" + ware + "_floor.xml"; }
std::string floor_macro_file(const std::string& folder, const std::string& ware) { return folder + "/macros/" + ware + "_floor_macro.xml"; }
std::string macro_file(const std::string& folder, const std::string& ware) { return folder + "/macros/" + ware + "_macro.xml"; }  // of a bridge or room
// a bare pad's own bay (pad.h)
std::string bay_file(const std::string& folder, const std::string& ware) { return folder + "/" + ware + "_bay.xml"; }
std::string bay_macro_file(const std::string& folder, const std::string& ware) { return folder + "/macros/" + ware + "_bay_macro.xml"; }
// a folder a note names: inside the project's assets and nowhere else, whoever wrote the note
bool own_folder(std::string_view f) { return f.starts_with("assets/") && f.find("..") == f.npos && f.find_first_of("\\:") == f.npos && !f.ends_with("/"); }
// the menus' picture of a thing: ships by an icon of their own, the others by the macro's name
std::string picture_file(OwnKind kind, const std::string& ware) {
    return std::string("assets/textures/ui/") + (kind == OwnKind::Ship ? "shipicon/" : kind == OwnKind::Module ? "stationmodules/" : "upgrades/") + ware;
}
std::string texture_folder(const std::string& ware) { return "assets/textures/" + ware; }

std::string size_of_ware(std::string_view ware) {  // ship_own_<size>_<id>
    const auto a = ware.find('_', 5), b = ware.find('_', a + 1);
    return a == ware.npos || b == ware.npos ? std::string() : std::string(ware.substr(a + 1, b - a - 1));
}

}  // namespace

// <size> and <size_raw> of a part, and its levels of detail with their materials
void fill_part(pugi::xml_node part, const Bounds& b, const std::vector<std::string>& materials, std::size_t lods) {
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
    for (auto tag : {"size", "size_raw"}) {
        auto s = part.append_child(tag);
        auto mx = s.append_child("max"), ce = s.append_child("center");
        for (int k = 0; k < 3; ++k) {
            const char* axis[] = {"x", "y", "z"};
            mx.append_attribute(axis[k]) = (b.max[static_cast<std::size_t>(k)] - b.min[static_cast<std::size_t>(k)]) / 2;
            ce.append_attribute(axis[k]) = (b.max[static_cast<std::size_t>(k)] + b.min[static_cast<std::size_t>(k)]) / 2;
        }
    }
}

// a box as a mesh: what a hidden stand-in and a pier's marked room are
Mesh box_mesh(const Bounds& b) {
    Mesh m;
    for (int axis = 0; axis < 3; ++axis)
        for (int side = 0; side < 2; ++side) {
            const auto base = static_cast<std::uint32_t>(m.vertex_count());
            const auto n = static_cast<std::size_t>(axis), u = (n + 1) % 3, v = (n + 2) % 3;
            for (int c = 0; c < 4; ++c) {
                V3 p{}, normal{};
                const bool cu = c == 1 || c == 2, cv = c >= 2;
                p[n] = side ? b.max[n] : b.min[n], p[u] = cu ? b.max[u] : b.min[u], p[v] = cv ? b.max[v] : b.min[v];
                normal[n] = side ? 1.0f : -1.0f;
                m.positions.insert(m.positions.end(), p.begin(), p.end());
                m.normals.insert(m.normals.end(), normal.begin(), normal.end());
                m.uvs.insert(m.uvs.end(), {cu ? 1.0f : 0.0f, cv ? 1.0f : 0.0f});
            }
            if (side) m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            else m.indices.insert(m.indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
        }
    m.groups.push_back({"", 0, static_cast<std::uint32_t>(m.indices.size())});
    return m;
}

namespace {

// the groups of a hull that belong to one part, in the part's own space, and which materials they wear
Mesh part_mesh(const ShipFit& fit, const WeaponPart& part, const std::vector<std::string>& materials, std::vector<std::string>& used) {
    Mesh out;
    const Transform to = part.place.inverse();
    std::map<std::uint32_t, std::uint32_t> at;
    for (std::size_t g = 0; g < fit.hull.groups.size(); ++g) {
        if (fit.group_part[g] != part.name) continue;
        const auto& group = fit.hull.groups[g];
        const auto first = static_cast<std::uint32_t>(out.indices.size());
        for (std::uint32_t k = group.first; k < group.first + group.count; ++k) {
            const auto v = fit.hull.indices[k];
            auto [it, fresh] = at.try_emplace(v, static_cast<std::uint32_t>(out.vertex_count()));
            if (fresh) {
                const auto p = to.apply({fit.hull.positions[v * 3], fit.hull.positions[v * 3 + 1], fit.hull.positions[v * 3 + 2]});
                const auto n = to.rotate({fit.hull.normals[v * 3], fit.hull.normals[v * 3 + 1], fit.hull.normals[v * 3 + 2]});
                out.positions.insert(out.positions.end(), p.begin(), p.end());
                out.normals.insert(out.normals.end(), n.begin(), n.end());
                out.uvs.insert(out.uvs.end(), {fit.hull.uvs[v * 2], fit.hull.uvs[v * 2 + 1]});
                copy_tint(out, fit.hull, v);
            }
            out.indices.push_back(it->second);
        }
        out.groups.push_back({group.material, first, group.count});
        used.push_back(materials[g]);
    }
    return out;
}

// the component: the template's, without its hull's parts and lights, with one part for the new hull
void build_component(pugi::xml_node comp, const ShipTemplate& like, const ShipFit& fit, const std::string& name, const std::string& geometry,
                     const std::vector<std::string>& materials, std::size_t lods, const Bounds& box, const std::string& hull_name, const std::vector<WeaponPart>& moving) {
    const auto carriers = moving_carriers(comp, moving);  // (read before the parts go)
    comp.attribute("name").set_value(name.c_str());
    comp.child("source").attribute("geometry").set_value(backslashes(geometry).c_str());
    std::map<std::string, Transform> placed;
    for (auto& p : fit.points) placed[p.name] = p.place;
    std::set<std::string> removed;  // parts that go
    auto connections = comp.child("connections");
    // a pier's arms are other components' parts and stay where their landing places are, with the room it marks
    auto stays = [&](pugi::xml_node c) {
        if (!like.points_stay) return false;
        for (auto p : c.child("parts").children("part"))
            if (!p.attribute("ref") && std::none_of(like.boxes.begin(), like.boxes.end(), [&](auto& b) { return b.first == p.attribute("name").value(); })) return false;
        return static_cast<bool>(c.child("parts"));
    };
    for (auto c : connections.children("connection"))
        for (auto p : c.child("parts").children("part"))
            if (!stays(c)) removed.insert(p.attribute("name").value());
    // connections that held parts go; the others stay, placed anew where they are points, without parents that went
    for (auto c = connections.first_child(); c;) {
        auto next = c.next_sibling();
        if (stays(c)) {
        } else if (c.child("parts")) {
            connections.remove_child(c);
        } else {
            const std::string parent = c.attribute("parent").value();
            const WeaponPart* on = nullptr;  // the moving part it goes with
            for (auto& f : fit.points)
                if (!f.on.empty() && f.name == c.attribute("name").value())
                    for (auto& p : moving)
                        if (p.name == f.on) on = &p;
            if (const auto by = carriers.find(parent); !on && by != carriers.end())
                for (auto& p : moving)
                    if (p.name == by->second) on = &p;
            if (on && !c.attribute("parent")) c.append_attribute("parent");
            if (on) c.attribute("parent").set_value(on->name.c_str());
            else if (!parent.empty() && removed.contains(parent)) c.remove_attribute("parent");
            c.remove_child("animations");
            if (auto it = placed.find(c.attribute("name").value()); it != placed.end()) {
                if (on) it->second = on->place.inverse() * it->second;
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
    part.append_attribute("name") = hull_name.c_str();
    fill_part(part, box, materials, lods);
    // lights belonged to the template's hull; trails follow the exhaust points
    for (auto layer : comp.child("layers").children("layer")) {
        layer.remove_child("lights");
        // the ways drones and small ships take round a module: at the same share of the new one's box
        if (like.kind == OwnKind::Module && !like.points_stay)
            for (auto w : layer.child("waypoints").children("waypoint"))
                for (std::size_t k = 0; k < 3; ++k) {
                    const char* axis[] = {"x", "y", "z"};
                    const float span = like.bounds.max[k] - like.bounds.min[k];
                    if (auto a = w.attribute(axis[k]); a && span > 1e-4f)
                        a.set_value(fit.bounds.min[k] + (a.as_float() - like.bounds.min[k]) / span * (fit.bounds.max[k] - fit.bounds.min[k]));
                }
        std::size_t trail = 0;
        for (auto e : layer.child("trailemitters").children("emitter")) {
            const auto it = placed.find(std::format("trail:{}", trail++));
            if (it == placed.end()) continue;
            e.remove_child("offset");
            auto pos = e.append_child("offset").append_child("position");
            pos.append_attribute("x") = it->second.pos[0], pos.append_attribute("y") = it->second.pos[1], pos.append_attribute("z") = it->second.pos[2];
        }
    }
}

// The plans the factions build their stations by (libraries/modules.xml: which faction takes a module of which group,
// how many, together with what; libraries/modulegroups.xml: the macros of a group): for every plan whose group holds
// the template's macro a copy of its own, for a group of the new macro alone. Nothing the game has is changed
void write_plans(EditedFiles& files, const DocumentSource& documents, const std::string& like_macro, const ShipFiles& own, bool wanted, std::vector<Message>& notes) {
    auto& groups = editable_document(files, documents, kModuleGroups);
    auto& modules = editable_document(files, documents, kModules);
    auto root = groups.document_element(), plans = modules.document_element();
    while (auto g = root.find_child_by_attribute("group", "name", own.ware.c_str())) root.remove_child(g);
    while (auto m = plans.find_child_by_attribute("module", "group", own.ware.c_str())) plans.remove_child(m);
    if (!wanted) return;
    std::vector<pugi::xml_node> copies;
    for (auto g : root.children("group")) {
        bool holds = false;
        for (auto x : g.children("select")) holds |= like_macro == x.attribute("macro").value();
        if (!holds) continue;
        for (auto m : plans.children("module"))
            if (std::string_view(m.attribute("group").value()) == g.attribute("name").value()) copies.push_back(m);
    }
    if (copies.empty()) {
        notes.push_back({L("No faction builds its stations with the template: this module is there for the player alone."), {}});
        return;
    }
    auto g = root.append_child("group");
    g.append_attribute("name") = own.ware.c_str();
    g.append_child("select").append_attribute("macro") = own.macro.c_str();
    for (std::size_t i = 0; i < copies.size(); ++i) {
        auto m = plans.append_copy(copies[i]);
        m.attribute("id").set_value((i ? own.ware + "_" + std::to_string(i + 1) : own.ware).c_str());
        m.attribute("group").set_value(own.ware.c_str());
    }
}

}  // namespace

void index_entry(pugi::xml_node index, const std::string& name, const std::string& path) {
    while (auto e = index.find_child_by_attribute("entry", "name", name.c_str())) index.remove_child(e);
    if (path.empty()) return;
    auto entry = index.append_child("entry");
    entry.append_attribute("name") = name.c_str();
    entry.append_attribute("value") = backslashes(path.substr(0, path.size() - 4)).c_str();
}

namespace {

pugi::xml_node macro_in(const pugi::xml_document& doc, std::string_view name) {
    auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) { return std::tolower(x) == std::tolower(y); });
    };
    for (auto m : doc.document_element().children("macro"))
        if (same(m.attribute("name").value(), name)) return m;
    return {};
}

// every ship macro of the given sizes (none: of any) with its file. The game's are told by their folders, which spares reading the rest; a mod's by their class
void each_ship(const EntityStore& store, std::initializer_list<const char*> sizes, const std::function<void(const std::string& name, const std::string& path, pugi::xml_node)>& f) {
    for (auto& e : store.index().macros.entries()) {
        if (e.wildcard || !e.exists) continue;
        const bool mod = of_a_mod(store.game(), e.path);
        auto any = [&](auto&& is) { return sizes.size() == 0 || std::any_of(sizes.begin(), sizes.end(), is); };
        if (!mod && (e.path.find("/units/") == e.path.npos || !any([&](auto s) { return e.path.find(std::string("/units/size_") + s + "/") != e.path.npos; }))) continue;
        const auto doc = store.document(e.path);
        const auto m = macro_in(*doc, e.name);
        const std::string_view cls = m.attribute("class").value();
        if (cls.starts_with("ship_") && (!mod || any([&](auto s) { return cls.substr(5) == s; }))) f(e.name, e.path, m);
    }
}

pugi::xml_node bridge_of(pugi::xml_node ship) {
    for (auto c : ship.child("connections").children("connection"))
        if (holds_bridge(c)) return c.child("macro");
    return {};
}

// stations choose their rooms by these groups: beside the template in each that holds it, or in none
void write_rooms(EditedFiles& files, const DocumentSource& documents, const std::string& like_macro, const std::string& macro, bool wanted) {
    auto root = editable_document(files, documents, kRoomGroups).document_element();
    for (auto g : root.children("group")) {
        while (auto s = g.find_child_by_attribute("select", "macro", macro.c_str())) g.remove_child(s);
        if (auto s = g.find_child_by_attribute("select", "macro", like_macro.c_str()); s && wanted) g.append_copy(s).attribute("macro").set_value(macro.c_str());
    }
}

// what else of the project stands on the files of an import: a duplicate has the same component, or, once its places were changed,
// one of its own with the import's meshes and materials
struct ModelUse {
    std::string name;             // its macro, or the component when no macro has it
    bool macro = false, direct = false;  // direct: by the import's own component
    std::string path, component;  // of a component of its own
    bool mesh = false, hull = false, floor = false;  // which of the import's things it names
};
std::vector<ModelUse> model_uses(const EntityStore& store, const std::string& folder, const std::string& ware) {
    const std::string own = "extensions/" + normalize_path(store.project_dir()) + "/", geometry = normalize_path(own + data_folder(folder, ware));
    const std::set<std::string> mine = {own + folder + "/" + ware + ".xml", own + hull_file(folder, ware), own + floor_file(folder, ware), own + floor_macro_file(folder, ware)};
    std::vector<ModelUse> parts, out;
    std::vector<std::shared_ptr<const pugi::xml_document>> macros;
    for (auto& [path, vf] : store.game().files()) {
        if (!path.ends_with(".xml") || path.find("assets/") == path.npos || mine.contains(path)) continue;
        const bool changed = std::any_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == store.project(); });
        if (!store.own_file(path) && !(changed && path.find("/macros/") != path.npos)) continue;
        std::shared_ptr<const pugi::xml_document> doc;
        try {
            doc = store.document(path);
        } catch (const Error&) {  // (one that does not read names nothing)
            continue;
        }
        if (doc->document_element().child("macro")) macros.push_back(doc);
        for (auto c : doc->document_element().children("component")) {
            ModelUse u;
            u.name = u.component = c.attribute("name").value(), u.path = path;
            u.mesh = normalize_path(c.child("source").attribute("geometry").value()) == geometry;
            for (auto& x : c.select_nodes(".//part/@ref")) u.hull |= std::string_view(x.attribute().value()).starts_with(ware + "_hull.");
            for (auto& x : c.select_nodes(".//material/@ref")) u.mesh |= std::string_view(x.attribute().value()).starts_with(ware + ".");
            if (u.mesh || u.hull) parts.push_back(std::move(u));
        }
    }
    std::set<std::string> named;
    for (auto& doc : macros)
        for (auto m : doc->document_element().children("macro")) {
            const std::string name = m.attribute("name").value(), component = normalize_path(m.child("component").attribute("ref").value());
            if (normalize_path(name) == ware + "_macro") continue;
            ModelUse u;
            u.direct = component == ware;
            for (auto& p : parts)
                if (normalize_path(p.component) == component) u = p, named.insert(p.component);
            u.name = name, u.macro = true;
            for (auto c : m.child("connections").children("connection")) u.floor |= normalize_path(c.child("macro").attribute("ref").value()) == ware + "_floor_macro";
            if (u.direct || u.floor || !u.component.empty()) out.push_back(std::move(u));
        }
    for (auto& p : parts)
        if (!named.contains(p.component)) out.push_back(std::move(p));
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.name < b.name; });
    return out;
}
std::string names_of(const std::vector<ModelUse>& uses) {
    std::string out;
    for (auto& u : uses) out += (out.empty() ? "" : ", ") + u.name;
    return out;
}

// the parts of a component that have meshes of their own, by name
std::map<std::string, pugi::xml_node> parts_with_meshes(const pugi::xml_node& component) {
    std::map<std::string, pugi::xml_node> out;
    for (auto c : component.child("connections").children("connection"))
        for (auto p : c.child("parts").children("part"))
            if (!p.attribute("ref")) out[p.attribute("name").value()] = p;
    return out;
}

// Copies with components of their own follow a new model: the meshes lie in the import's folder, so sizes, levels of detail and
// materials have to be those of now. One whose parts are others now cannot
void follow_model(EditedFiles& files, const DocumentSource& documents, const std::vector<ModelUse>& uses, const pugi::xml_node& component, const std::string& hull_part, bool hull_goes, bool floor_goes) {
    const auto now = parts_with_meshes(component);
    std::vector<ModelUse> left;
    std::set<std::string> done;
    for (auto& u : uses) {
        if ((hull_goes && u.hull) || (floor_goes && u.floor)) {
            left.push_back(u);
            continue;
        }
        if (!u.mesh || !done.insert(u.component).second) continue;
        const auto had = documents(u.path, true);
        const auto were = parts_with_meshes(find_component(*had, u.component));
        if (were.size() != now.size() || !std::equal(were.begin(), were.end(), now.begin(), [](auto& a, auto& b) { return a.first == b.first; })) {
            left.push_back(u);
            continue;
        }
        for (auto& [name, part] : parts_with_meshes(find_component(editable_document(files, documents, u.path), u.component))) {
            const auto from = now.at(name);
            auto to = part;
            for (auto tag : {"lods", "size", "size_raw"}) {
                to.remove_child(tag);
                if (auto x = from.child(tag)) to.append_copy(x);
            }
            if (name == hull_part) continue;
            auto at = to.parent().parent();  // (a moving part's mesh is seen from its place)
            at.remove_child("offset");
            if (auto x = from.parent().parent().child("offset")) at.prepend_copy(x);
        }
    }
    if (!left.empty()) throw MessageError({L("The new model has other parts than the one before, and these copies need those: %1. Remove them first, or import the model under another id."), {names_of(left)}});
}

// Ways of their own to a landing pad lie in copies of its bays and its component (kPadCopy, x4/model.h), for one ship or for all.
// After another import they are made anew from the pad as it is now; the ways stay where they are, seen from the pad.
// `macro`: the pad's new one, still without them. false: a place with such ways is gone
bool renew_ways(EditedFiles& files, const EntityStore& store, const DocumentSource& documents, const std::string& own, pugi::xml_node macro, const pugi::xml_node& component) {
    const std::string pad = macro.attribute("name").value();
    std::vector<std::string> pads;  // the pad itself last: the ships' copies are made from it as it is without ways
    for (auto& e : store.index().macros.entries())
        if (!e.wildcard && e.exists && e.name.find(kPadCopy) != e.name.npos && pad_original(e.name) == pad && std::find(pads.begin(), pads.end(), e.name) == pads.end()) pads.push_back(e.name);
    if (const auto was = store.index().macros.resolve(pad); was && was->exists) pads.push_back(pad);
    auto stem = [](std::string name) {
        name = normalize_path(name);
        return name.ends_with("_macro") ? name.substr(0, name.size() - 6) : name;
    };
    // a macro or component as this import leaves it
    std::vector<std::shared_ptr<const pugi::xml_document>> kept;
    auto find_now = [&](const std::string& name, bool is_macro) {
        const auto in = [&](const pugi::xml_document& doc) { return is_macro ? macro_in(doc, name) : find_component(doc, name); };
        for (auto& [path, doc] : files)
            if (doc && path.starts_with(own))
                if (auto n = in(*doc)) return n;
        const auto at = (is_macro ? store.index().macros : store.index().components).resolve(name);
        if (!at || !at->exists) return pugi::xml_node();
        kept.push_back(store.document(at->path));
        return in(*kept.back());
    };
    auto joint_of = [](const pugi::xml_node& c) {
        for (auto x : c.child("connections").children("connection"))
            if (tags_of_connection(x).contains("component")) return place_of_connection(c, x);
        return Transform{};
    };
    auto tagged = [](const pugi::xml_node& c, const char* tag) {
        return c.child("connections").find_child([&](pugi::xml_node x) { return tags_of_connection(x).contains(tag); });
    };
    auto same = [](const V3& a, const V3& b) { return std::abs(a[0] - b[0]) < 0.005f && std::abs(a[1] - b[1]) < 0.005f && std::abs(a[2] - b[2]) < 0.005f; };
    auto read = [](const pugi::xml_node& p) { return V3{p.attribute("x").as_float(), p.attribute("y").as_float(), p.attribute("z").as_float()}; };
    auto put = [](pugi::xml_node p, const V3& v) {
        const char* axes[] = {"x", "y", "z"};
        for (std::size_t k = 0; k < 3; ++k) {
            auto a = p.attribute(axes[k]);
            if (!a) a = p.append_attribute(axes[k]);
            a.set_value(std::format("{}", std::round(v[k] * 1000) / 1000 + 0.0f).c_str());
        }
    };
    struct File {
        const char* list;
        std::string path;
    };
    std::map<std::string, File> before, made;  // copies by name
    auto note_old = [&](const std::string& name, bool is_macro) {
        const auto at = (is_macro ? store.index().macros : store.index().components).resolve(name);
        if (at && at->exists && store.own_file(at->path)) before[name] = {is_macro ? kMacros : kComponents, at->path};
    };
    auto write = [&](const char* list, const std::string& name, XmlDoc doc) {
        const std::string path = own + "assets/structures/dock/" + (list == kMacros ? "macros/" : "") + name + ".xml";
        files[path] = std::move(doc);
        index_entry(editable_document(files, documents, list).document_element(), name, path);
        made[name] = {list, path};
    };
    const Transform joint = joint_of(component);
    pugi::xml_document plain;
    const auto from = plain.append_copy(macro);
    std::vector<pugi::xml_node> places;  // of the pad now, in order
    for (auto c : from.child("connections").children("connection"))
        if (auto bay = find_now(c.child("macro").attribute("ref").value(), true); bay && std::string_view(bay.attribute("class").value()) == "dockingbay") places.push_back(c);
    bool all = true;
    for (auto& name : pads) {
        const auto was_doc = store.document(store.index().macros.resolve(name)->path);
        const auto was = macro_in(*was_doc, name);
        const auto known = load_pad(store.game(), store.index(), name);
        const std::string area = was.child("component").attribute("ref").value();
        const bool paths = area.find(kPadCopy) != area.npos;
        XmlDoc doc;
        pugi::xml_node to = macro;
        if (name != pad) {
            doc = std::make_unique<pugi::xml_document>();
            to = doc->append_child("macros").append_copy(from);
            to.attribute("name").set_value(name.c_str());
            note_old(name, true);
        }
        std::map<std::string, std::string> now_at;  // the connection of a landing place then -> now
        for (std::size_t i = 0; i < known.bays.size(); ++i) {
            const auto& b = known.bays[i];
            auto place = std::find_if(places.begin(), places.end(), [&](auto& c) { return b.ref == c.attribute("ref").value(); });
            if (place == places.end() && i < places.size()) place = places.begin() + static_cast<std::ptrdiff_t>(i);
            const std::string copy = was.child("connections").find_child_by_attribute("connection", "ref", b.ref.c_str()).child("macro").attribute("ref").value();
            if (place != places.end()) now_at[b.ref] = place->attribute("ref").value();
            if (copy.find(kPadCopy) == copy.npos) continue;
            note_old(copy, true);
            const auto copy_at = store.index().macros.resolve(copy);
            if (!copy_at || !copy_at->exists) continue;
            const auto copy_doc = store.document(copy_at->path);
            const std::string model = macro_in(*copy_doc, copy).child("component").attribute("ref").value();
            const auto model_at = store.index().components.resolve(model);
            if (!model_at || !model_at->exists) continue;
            note_old(model, false);
            if (place == places.end()) {
                all = false;
                continue;
            }
            const auto model_doc = store.document(model_at->path);
            const auto old = find_component(*model_doc, model);
            const std::string bay = place->child("macro").attribute("ref").value();
            const auto bay_macro = find_now(bay, true);
            const auto bay_component = find_now(bay_macro.child("component").attribute("ref").value(), false);
            const auto stands = component.child("connections").find_child_by_attribute("connection", "name", place->attribute("ref").value());
            if (!bay_component || !stands) {
                all = false;
                continue;
            }
            const Transform to_bay = (joint.inverse() * place_of_connection(component, stands) * joint_of(bay_component).inverse()).inverse();
            auto new_doc = std::make_unique<pugi::xml_document>();
            auto fresh = new_doc->append_child("components").append_copy(bay_component);
            bool differs = false;
            std::string key;
            for (auto [tag, game] : {std::pair("todock", b.from), std::pair("launchpos", b.leave)}) {
                const V3 at = b.frame.apply(read(tagged(old, tag).child("offset").child("position")));
                auto point = tagged(fresh, tag);
                if (!point) continue;
                if (!same(at, game)) {  // (else the pad's own, wherever that is now)
                    auto offset = point.child("offset") ? point.child("offset") : point.prepend_child("offset");
                    put(offset.child("position") ? offset.child("position") : offset.prepend_child("position"), to_bay.apply(at));
                    differs = true;
                }
            }
            if (!differs) continue;
            // (two places that shared a copy may have to part when the pad's template is another)
            std::string end = stem(copy.substr(copy.find(kPadCopy)));
            auto differs_from = [&](const std::string& other) {
                const auto x = find_now(other, false);
                for (auto tag : {"todock", "launchpos"})
                    if (!same(read(tagged(x, tag).child("offset").child("position")), read(tagged(fresh, tag).child("offset").child("position")))) return true;
                return false;
            };
            const std::string own_model = stem(bay_component.attribute("name").value());
            for (int n = 2; made.contains(own_model + end) && differs_from(own_model + end); ++n) end = stem(copy.substr(copy.find(kPadCopy))) + "_other" + std::to_string(n);
            if (!made.contains(own_model + end)) {
                fresh.attribute("name").set_value((own_model + end).c_str());
                auto macro_doc = std::make_unique<pugi::xml_document>();
                auto m = macro_doc->append_child("macros").append_copy(bay_macro);
                m.attribute("name").set_value((stem(bay) + end + "_macro").c_str());
                m.child("component").attribute("ref").set_value((own_model + end).c_str());
                write(kComponents, own_model + end, std::move(new_doc));
                write(kMacros, stem(bay) + end + "_macro", std::move(macro_doc));
            }
            to.child("connections").find_child_by_attribute("connection", "ref", place->attribute("ref").value()).child("macro").attribute("ref").set_value((stem(bay) + end + "_macro").c_str());
        }
        if (const auto area_at = store.index().components.resolve(area); paths && area_at && area_at->exists) {
            note_old(area, false);
            const auto area_doc = store.document(area_at->path);
            const auto old = find_component(*area_doc, area);
            auto new_doc = std::make_unique<pugi::xml_document>();
            auto fresh = new_doc->append_child("components").append_copy(component);
            fresh.attribute("name").set_value(area.c_str());
            std::set<pugi::xml_node> gone, taken;
            for (auto& way : dock_paths(fresh))
                for (auto& w : way)
                    if (gone.insert(w).second) w.parent().remove_child(w);
            auto layers = fresh.child("layers");
            if (!layers) layers = fresh.child("connections") ? fresh.insert_child_before("layers", fresh.child("connections")) : fresh.append_child("layers");
            auto layer = layers.child("layer") ? layers.child("layer") : layers.append_child("layer");
            auto list = layer.child("waypoints") ? layer.child("waypoints") : layer.prepend_child("waypoints");
            for (auto& way : dock_paths(old))
                for (auto& w : way)
                    if (taken.insert(w).second) {
                        auto point = list.append_copy(w);
                        put(point, joint.apply(known.joint.inverse().apply(read(w))));
                    }
            for (auto& [then, now] : now_at)  // (ships take the path of their place's group)
                if (const auto group = old.child("connections").find_child_by_attribute("connection", "name", then.c_str()).attribute("group"))
                    if (auto c = fresh.child("connections").find_child_by_attribute("connection", "name", now.c_str())) {
                        c.remove_attribute("group");
                        c.append_attribute("group").set_value(group.value());
                    }
            write(kComponents, area, std::move(new_doc));
            to.child("component").attribute("ref").set_value(area.c_str());
        }
        if (doc) write(kMacros, name, std::move(doc));
    }
    for (auto& [name, file] : before) {
        const auto now = made.find(name);
        if (now == made.end()) index_entry(editable_document(files, documents, file.list).document_element(), name, "");
        if (now == made.end() || now->second.path != file.path) files[file.path] = nullptr;
    }
    return all;
}

}  // namespace

std::map<std::string, std::string> own_cockpits(const std::filesystem::path& project) {
    std::map<std::string, std::string> out;
    if (project.empty()) return out;
    for (auto& s : project_ships(project, OwnKind::Cockpit))
        if (!s.component.empty()) out[s.ware] = s.component;
    return out;
}

std::vector<std::string> ships_like(const EntityStore& store, const std::string& component, const std::map<std::string, std::string>& made_from) {
    std::vector<std::string> out;
    each_ship(store, {"s", "m"}, [&](auto& name, auto&, auto macro) {
        const std::string has = macro.child("component").attribute("ref").value();
        const auto was = made_from.find(has);
        if ((was == made_from.end() ? has : was->second) == component) out.push_back(name);
    });
    std::sort(out.begin(), out.end());
    return out;
}

namespace {
std::string component_sum(const std::filesystem::path& project, const std::string& folder, const std::string& ware) {
    std::ifstream f(in_folder(project, utf8_path(folder + "/" + ware + ".xml")), std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(f)), {});
    return bytes.empty() ? std::string() : md5_hex(bytes);
}
}  // namespace

bool component_edited(const std::filesystem::path& project, const ProjectShip& s) {
    return s.written.empty() || s.written != component_sum(project, s.folder, s.ware);
}

std::vector<ProjectShip> project_models(const std::filesystem::path& project) {
    std::vector<ProjectShip> out;
    for (auto k : {OwnKind::Ship, OwnKind::Module, OwnKind::Weapon, OwnKind::Cockpit, OwnKind::Pad, OwnKind::Gate})
        for (auto& s : project_ships(project, k)) out.push_back(std::move(s));
    return out;
}

namespace {
std::map<std::string, Transform> mounts_of(const pugi::xml_node& component) {
    std::map<std::string, Transform> out;
    for (auto c : component.child("connections").children("connection"))
        if (is_mount(c)) out[c.attribute("name").value()] = place_of_connection(component, c);
    return out;
}

// what was moved on the ship's page, as points moved in its import: so the import shows them there, and keeps them. Without a note of where
// the import had set them (before 0.9.43) all stay where they are, once the file is known to be changed
void take_moved_places(const std::filesystem::path& project, ProjectShip& s) {
    if (s.kind != OwnKind::Ship || s.written.empty() || !component_edited(project, s)) return;
    try {
        const auto doc = load_xml_file(in_folder(project, utf8_path(s.folder + "/" + s.ware + ".xml")));
        for (auto& [name, now] : mounts_of(find_component(*doc, s.ware))) {
            if (name.starts_with(kOwnPlace)) continue;
            const auto was = s.places.find(name);
            if (was == s.places.end() ? !s.places.empty() : [&] {
                    float away = 0, same = 0;
                    for (std::size_t k = 0; k < 3; ++k) away = std::max(away, std::abs(was->second.pos[k] - now.pos[k]));
                    for (std::size_t k = 0; k < 4; ++k) same += was->second.rot[k] * now.rot[k];
                    return away < 0.002f && std::abs(same) > 1 - 1e-7f;
                }()) continue;
            auto to = now;
            if (std::abs(to.rot[3]) > 1 - 1e-7f) to.rot = {0, 0, 0, -1};  // (meant: straight ahead; 0 0 0 1 would be the template's direction)
            s.options.points[name] = to;
        }
    } catch (const Error&) {}  // (no component to read: the notes as they are)
}

// what else was changed on the ship's page: its new places, and those taken out
void keep_places(pugi::xml_node to, const pugi::xml_node& from) {
    auto list = to.child("connections");
    for (auto c : from.child("connections").children("connection")) {
        const std::string name = c.attribute("name").value();
        if (name.starts_with(kPlaceGone)) {
            auto there = list.find_child_by_attribute("connection", "name", name.substr(std::strlen(kPlaceGone)).c_str());
            if (!there || !is_mount(there)) continue;
            there.attribute("name").set_value(name.c_str());
            for (const char* a : {"tags", "group"}) there.remove_attribute(a);
        } else if (name.starts_with(kOwnPlace) && !list.find_child_by_attribute("connection", "name", name.c_str())) {
            auto made = list.append_copy(c);
            const std::string parent = c.attribute("parent").value();
            const auto holds = [&](const pugi::xml_node& x) { return static_cast<bool>(x.child("parts").find_child_by_attribute("part", "name", parent.c_str())); };
            if (parent.empty() || list.find_child(holds)) continue;
            made.remove_attribute("parent");
            place_connection(made, place_of_connection(from, c));
        }
    }
}
}  // namespace

std::vector<ProjectShip> project_ships(const std::filesystem::path& project, OwnKind kind) {
    std::vector<ProjectShip> out;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(notes_folder(project, kind), ec)) {
        if (e.path().extension() != ".json") continue;
        try {
            std::ifstream f(e.path(), std::ios::binary);
            auto s = from_json(json::parse(f));
            if (s.kind == OwnKind::Ship) s.folder = "assets/units/size_" + size_of_ware(s.ware);
            // (its ware and folder decide what a removal deletes: only names an import gives)
            if (s.kind == kind && simple_id(s.id) && is_own_ware(s.ware) && simple_id(s.ware.substr(s.ware.find("_own_") + 5)) && own_folder(s.folder) &&
                file_name(e.path()) == s.id + ".json") {
                take_moved_places(project, s);
                out.push_back(std::move(s));
            }
        } catch (const std::exception&) {  // (a broken note is left alone)
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.id < b.id; });
    return out;
}

// materials: one per material of the model, on the game's hull shader with its own pictures
std::vector<std::string> write_materials(const MaterialOutput& to, const std::vector<int>& groups) {
    const auto hull_material = to.library.select_node("collection[@name='generic']/material[@name='generic_p1_hulltexture']").node();
    std::vector<std::string> material_names;
    std::map<int, std::optional<Image>> decoded;
    auto image = [&](int index) -> const Image* {
        if (index < 0 || index >= static_cast<int>(to.model.images.size())) return nullptr;
        auto [it, fresh] = decoded.try_emplace(index);
        if (fresh) {
            const auto& f = to.model.images[static_cast<std::size_t>(index)];
            try {
                if (!f.bytes.empty()) it->second = decode_image(f.bytes);
            } catch (const Error&) {
                to.notes.push_back({L("The picture %1 cannot be read and is left out."), {f.name}});
            }
        }
        return it->second ? &*it->second : nullptr;
    };
    auto solid = [](std::array<std::uint8_t, 4> c) {
        Image img{4, 4, {}};
        for (int i = 0; i < 16; ++i) img.rgba.insert(img.rgba.end(), c.begin(), c.end());
        return img;
    };
    auto srgb = [](float linear) {
        const float v = std::clamp(linear, 0.0f, 1.0f);
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
    };
    std::set<std::string> taken;
    std::map<int, std::string> made;  // (a weapon's parts share their materials)
    for (std::size_t g = 0; g < groups.size(); ++g) {
        const int mi = groups[g];
        if (const auto it = made.find(mi); it != made.end()) {
            material_names.push_back(it->second);
            continue;
        }
        const GltfMaterial m = mi >= 0 && mi < static_cast<int>(to.model.materials.size()) ? to.model.materials[static_cast<std::size_t>(mi)] : GltfMaterial{"", {0.7f, 0.7f, 0.7f, 1}, 0, 0.6f};
        if (m.of_game) {  // (a model of X4 in a material of the game, which the reader has looked up: no copy)
            material_names.push_back(m.name);
            made[mi] = m.name;
            continue;
        }
        std::string mname;
        for (char c : m.name.empty() ? std::string("hull") : m.name)
            mname += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
        mname = mname.substr(0, 40);
        while (!taken.insert(mname).second) mname += "_";
        material_names.push_back(to.name + "." + mname);
        made[mi] = material_names.back();
        auto e = pugi::xml_node(to.collection).append_child("material");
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
        prop("BitMap", "diffuse_map", to.texture(mname + "_diff", diffuse, TextureKind::Color));
        if (to.step) to.step();
        const Image* normal = image(m.normal_image);
        prop("BitMap", "normal_map", to.texture(mname + "_normal", normal ? *normal : solid({128, 128, 255, 255}), TextureKind::Normal));
        if (to.step) to.step();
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
        prop("BitMap", "smooth_map", to.texture(mname + "_smooth", smooth, TextureKind::Gray));
        prop("BitMap", "metal_map", to.texture(mname + "_metal", metal, TextureKind::Gray));
        if (to.step) to.step();
        const bool glows = m.emissive[0] + m.emissive[1] + m.emissive[2] > 0.001f;
        if (glows) {
            Image glow = image(m.emissive_image) ? *image(m.emissive_image) : solid({255, 255, 255, 255});
            for (std::size_t i = 0; i < glow.rgba.size(); i += 4)
                for (int k = 0; k < 3; ++k) glow.rgba[i + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(std::lround(glow.rgba[i + static_cast<std::size_t>(k)] * srgb(m.emissive[static_cast<std::size_t>(k)])));
            prop("BitMap", "color_glow_map", to.texture(mname + "_glow", glow, TextureKind::Color));
        }
        if (to.step) to.step();
        // the rest as the game's own hull material has it: dirt, fine detail, strengths
        for (auto p : hull_material.child("properties").children("property")) {
            const std::string key = p.attribute("name").value();
            if (key == "diffuse_map" || key == "normal_map" || key == "smooth_map" || key == "metal_map" || key == "color_glow_map") continue;
            if (key == "color_glowStr" && !glows) continue;
            props.append_copy(p);
        }
        if (glows && !props.find_child_by_attribute("property", "name", "color_glowStr")) prop("Float", "color_glowStr", "1.0");
    }
    return material_names;
}

ShipFiles import_ship(const EntityStore& store, const GameFs& fs, const std::string& mod, const GltfFile& model, const ShipTemplate& given,
                      const ShipImportOptions& o, const std::function<void(std::size_t, std::size_t)>& progress) {
    ShipTemplate like = pad_template(given, o);
    if (!simple_id(o.id)) throw MessageError({L("The id may only have a-z, 0-9 and _, and starts with a letter: %1"), {o.id}});
    if (mod.empty() || mod.find_first_of("/\\:") != mod.npos) throw Error("the mod's id cannot be part of a path: " + mod);
    if (like.ware.empty())
        throw MessageError({like.kind == OwnKind::Ship ? L("%1 is sold by no ware: choose a ship of the game as the template.") : L("%1 is sold by no ware: choose another template."), {like.macro}});
    const auto* kind = find_entity_kind(to_string(like.kind));
    const bool pad = like.kind == OwnKind::Pad, bare = bare_pad(like, o);
    const bool gate = like.kind == OwnKind::Gate, cockpit = has_no_ware(like.kind), small = cockpit && like.cls.starts_with("ship_");
    const bool around = like.around || (o.cockpit && like.has_cockpit);  // the hull lies in a component of its own (shell.h)
    if (!kind && !cockpit) throw Error(std::string("no entity kind ") + to_string(like.kind));
    std::size_t done = 0;
    const std::size_t all = 6 + model.materials.size() * 4;
    auto step = [&] {
        if (progress) progress(std::min(++done, all), all);
    };

    ShipFiles out;
    out.ware = own_ware_id(like, o.id);
    if (pad)  // (made for another size or like another one later on, it stays what the ships with it name)
        for (auto& s : project_ships(store.project_folder(), OwnKind::Pad))
            if (s.id == o.id) out.ware = s.ware, like.folder = s.folder;
    if (pad && ("_" + o.id).find(kPadCopy) != std::string::npos) throw MessageError({L("The id may not hold x4kit: that is what X4Kit calls its copies of a pad."), {}});
    out.kind = like.kind;
    out.folder = like.folder;
    out.macro = out.ware + "_macro";
    out.component = out.ware;
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    const std::string own = "extensions/" + normalize_path(mod) + "/";  // (as the game view names its files, whatever the id's spelling)

    const ShipFit fit = fit_ship(model, like, o);
    out.notes = fit.notes;
    step();
    const bool floors = std::find(fit.group_part.begin(), fit.group_part.end(), kFloorPart) != fit.group_part.end();
    const std::string floor = out.component + "_floor", floor_macro = floor + "_macro";
    pugi::xml_node own_macro;

    // what an earlier import of this id left
    std::optional<ProjectShip> earlier;
    for (auto& s : project_ships(store.project_folder(), like.kind))
        if (s.id == o.id) earlier = std::move(s);
    // Another template or size would leave half of the old one behind (its ware, the macro's values), and ships would name it. A pad
    // is made anew whole and keeps its ware; a bridge or room is, too, where it hangs by the same connection
    if (earlier && !pad) {
        const bool other = small ? earlier->component != like.component : !earlier->like.empty() && normalize_path(earlier->like) != normalize_path(like.ware);
        const auto hangs = [&](const std::string& macro) { return bridge_connection(store.game(), store.index(), macro); };
        if (earlier->ware != out.ware || (other && !gate && (!cockpit || small || hangs(out.macro) != hangs(like.macro))))
            throw MessageError({L("%1 was made from the template %2. For another one import the model under another id, or remove the import first."), {o.id, earlier->like}});
    }

    // the ware and its macro: a copy of the template's (the entity store gives it its own macro, index entry, name and
    // picture); a second import keeps them and replaces the rest
    const bool again = !cockpit && static_cast<bool>(store.read(*kind, out.ware, 44));
    if (again && !earlier) throw MessageError({L("There is a %1 already: choose another id."), {out.ware}});  // (a copy that got this name by hand)
    std::string name = o.name;
    if (cockpit && !small) {  // (no ware has it: a macro and its index entry alone)
        const auto from = store.index().macros.resolve(like.macro);
        if (!from) throw Error("its macro is missing: " + like.macro);
        const std::string path = own + macro_file(like.folder, out.ware);
        std::string named;  // a name of an earlier import
        if (store.exists(path)) named = macro_in(*store.document(path), out.macro).child("properties").child("identification").attribute("name").value();
        auto doc = std::make_unique<pugi::xml_document>();
        auto made = doc->append_child("macros").append_copy(macro_in(*store.document(from->path), like.macro));
        made.attribute("name").set_value(out.macro.c_str());
        made.child("component").attribute("ref").set_value(out.component.c_str());
        auto properties = made.child("properties") ? made.child("properties") : made.append_child("properties");
        auto ident = properties.child("identification") ? properties.child("identification") : properties.prepend_child("identification");
        if (!ident.attribute("name")) ident.append_attribute("name");
        // (all bridges of the game are called alike: the lists need a name to tell this one by)
        ident.attribute("name").set_value(write_project_text(out.documents, documents, mod, named, escape_text(name.empty() ? o.id : name), 44, &store.game()).c_str());
        out.documents[path] = std::move(doc);
        index_entry(editable_document(out.documents, documents, kMacros).document_element(), out.macro, path);
        if (like.cls == "room") write_rooms(out.documents, documents, like.macro, out.macro, o.factions);
    } else if (small) {
        out.macro.clear();
        out.made_from = like.component;
        const auto made_from = own_cockpits(store.project_folder());
        std::set<std::string> wanted(o.ships.begin(), o.ships.end());
        if (wanted.empty()) wanted.insert(like.macro);
        std::set<std::string> found, had;  // had: those the earlier import named
        if (earlier) had.insert(earlier->options.ships.begin(), earlier->options.ships.end());
        if (had.empty()) had.insert(like.macro);
        each_ship(store, {"s", "m"}, [&](auto& ship, auto& path, auto macro) {
            const std::string has = macro.child("component").attribute("ref").value();
            const auto was = made_from.find(has);
            const std::string game = was == made_from.end() ? has : was->second;
            // (a copy of a ship with it was never asked for by name: it keeps it, too)
            const bool gets = game == like.component && (wanted.contains(ship) || (earlier && has == out.component && !had.contains(ship)));
            if (gets) found.insert(ship);
            if (gets ? has == out.component : has != out.component) return;  // (one that had it and is no longer named gets the game's back)
            macro_in(editable_document(out.documents, documents, path), ship).child("component").attribute("ref").set_value((gets ? out.component : game).c_str());
        });
        for (auto& w : wanted)
            if (!found.contains(w)) throw MessageError({L("The ship %1 has another cockpit than the template: choose one with the same hull."), {w}});
    } else if (!again) {
        out.documents = store.duplicate(*kind, like.ware, out.ware, name, 44);
    }
    if (!cockpit) {
        // the macro file the copy got (or has): its component is the new one
        std::string macro_path;
        for (auto& [path, doc] : out.documents)
            if (path.ends_with("/" + out.macro + ".xml")) macro_path = path;
        if (macro_path.empty()) {
            const auto m = store.index().macros.resolve(out.macro);
            if (!m) throw Error("its macro is missing: " + out.macro);
            macro_path = m->path;
            auto doc = std::make_unique<pugi::xml_document>();
            doc->reset(*store.document(macro_path));
            out.documents[macro_path] = std::move(doc);
        }
        auto macro = out.documents[macro_path]->document_element().find_child_by_attribute("macro", "name", out.macro.c_str());
        macro.child("component").attribute("ref").set_value(out.component.c_str());
        own_macro = macro;
        // its own description, in the ware and the macro as the game's wares have it (docs/ENTITIES.md)
        if (!o.description.empty()) {
            auto& wares = editable_document(out.documents, documents, kind->file);
            auto ware = wares.document_element().find_child_by_attribute("ware", "id", out.ware.c_str());
            auto ident = macro.child("properties").child("identification");
            const std::string now = ware.attribute("description").value();
            const std::string like_description = wares.document_element().find_child_by_attribute("ware", "id", like.ware.c_str()).attribute("description").value();
            const std::string ref = write_project_text(out.documents, documents, mod, again && now != like_description ? now : "", escape_text(o.description), 44, &store.game());
            if (!ware.attribute("description")) ware.append_attribute("description");
            ware.attribute("description").set_value(ref.c_str());
            if (!ident.attribute("description")) ident.append_attribute("description");
            ident.attribute("description").set_value(ref.c_str());
        }
        if (like.kind == OwnKind::Weapon)  // (a second import may choose another one, or the template's again)
            if (auto b = macro.child("properties").child("bullet").attribute("class"))
                b.set_value((o.bullet.empty() ? like.bullet : weapon_bullet(fs, store.index(), o.bullet, like)).c_str());
        if (like.kind == OwnKind::Module) write_plans(out.documents, documents, like.macro, out, o.factions, out.notes);
        // a module's and a weapon's picture: menus look for "module_<macro>" and "upgrade_<macro>", 256 x 256
        if (!o.picture.empty() && like.kind != OwnKind::Ship) {
            const std::string file = picture_file(like.kind, out.ware), name_of = (like.kind == OwnKind::Module ? "module_" : "upgrade_") + out.macro;
            out.files.push_back({file + ".gz", ship_icon_file(decode_image(o.picture), 256)});
            auto root = editable_document(out.documents, documents, kIcons).document_element();
            while (auto old = root.find_child_by_attribute("icon", "name", name_of.c_str())) root.remove_child(old);
            auto icon = root.append_child("icon");
            icon.append_attribute("name") = name_of.c_str();
            icon.append_attribute("texture") = backslashes(own + file + ".tga").c_str();
            icon.append_attribute("height") = 256;
            icon.append_attribute("width") = 256;
        }
        // its picture: one icon of its own, which the macro names and the menus' picture by macro name shows as well
        if (!o.picture.empty() && like.kind == OwnKind::Ship) {
            const std::string file = picture_file(like.kind, out.ware);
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
    }
    step();

    // materials: one per material of the model, on the game's hull shader with its own pictures
    const auto library = store.document(kMaterials, false);
    if (library->document_element().find_child_by_attribute("collection", "name", out.ware.c_str()))
        throw MessageError({L("The game already has materials called %1: choose another id."), {out.ware}});
    auto& lib = editable_document(out.documents, documents, kMaterials);
    while (auto c = lib.document_element().find_child_by_attribute("collection", "name", out.ware.c_str())) lib.document_element().remove_child(c);
    pugi::xml_node collection;
    if (!o.invisible) {
        collection = lib.document_element().append_child("collection");  // (at the end: no other mod's entry becomes an anchor)
        collection.append_attribute("name") = out.ware.c_str();
    }
    const auto material_names = write_materials({collection, library->document_element(), model, out.ware, [&](const std::string& stem, const Image& img, TextureKind kind) {
        const std::string path = texture_folder(out.ware) + "/" + stem;
        out.files.push_back({path + ".gz", gzip(write_dds(img, kind, static_cast<std::uint32_t>(o.max_texture)))});
        return backslashes(own + path);
    }, step, out.notes}, fit.group_material);

    // the meshes: LOD 0 as fitted, three simpler ones; collision from LOD 0 and 1 as the game's files are made
    const std::string data = data_folder(like.folder, out.ware);
    const std::string hull_part = fit.parts.empty() ? "part_main" : fit.parts[0].name;  // of a ship
    std::vector<Bounds> seat_room;  // where the hull must not be solid
    if (like.kind == OwnKind::Ship && o.cockpit && like.has_cockpit) seat_room = cockpit_room(find_component(*fs.merge_xml(like.component_file).doc, like.component), like, fit);
    auto write_part = [&](const std::string& part, const Mesh& mesh, const std::vector<std::string>& materials, std::size_t pieces, bool simplify, bool exact = false) {
        std::vector<Mesh> lods = {mesh};
        if (simplify)
            for (float share : o.lods)
                if (share > 0 && share < 1 && mesh.indices.size() / 3 * share >= 64) lods.push_back(simplified(mesh, share));
        const std::string stem = data + "/" + part;
        for (std::size_t l = 0; l < lods.size(); ++l) out.files.push_back({stem + std::format("-lod{}.xmf", l), hull_xmf(lods[l], materials)});
        // (a floor is walked on as it is drawn: people by -collision.xmf, the player by -mesh.jcs, both from LOD 0)
        // (with the template's cockpit the hull is drawn whole, but nothing of it is solid where the pilot stands and climbs in)
        const auto joined = [&](const Mesh& m) {
            if (part != hull_part || seat_room.empty()) return welded(m);
            Mesh all;
            for (auto& g : outside_boxes(m, seat_room)) {
                const auto first = static_cast<std::uint32_t>(all.vertex_count());
                all.positions.insert(all.positions.end(), g.positions.begin(), g.positions.end());
                for (auto i : g.indices) all.indices.push_back(first + i);
            }
            return welded(all.indices.empty() ? m : all);
        };
        const Mesh c0 = joined(lods[0]), c1 = joined(lods.size() > 1 && !exact ? lods[1] : lods[0]);
        out.files.push_back({stem + "-collision.xmf", collision_xmf(c0)});
        if (lods.size() > 1 && !exact) out.files.push_back({stem + "-collision1.xmf", collision_xmf(c1)});
        // the hull it collides with: pieces, so that the space between wings and below a hull stays free
        const Mesh& rough = lods.size() > 2 ? lods[2] : lods.back();
        std::function<bool(const std::vector<float>&)> closes;
        const auto opening = std::find_if(like.zones.begin(), like.zones.end(), [](auto& z) { return z.kind == ShellZone::Kind::Opening; });
        if (opening != like.zones.end())  // (a frame is one ring: no piece of it may lie across where ships fly through)
            closes = [&](const std::vector<float>& points) {
                const Bounds& b = opening->box;
                for (int k = 0; k < 34; ++k) {  // a direction in which all of it lies beyond the opening
                    const float a = static_cast<float>(k) * 3.14159265f / 16;
                    const std::array<float, 3> d = k < 32 ? std::array<float, 3>{std::cos(a), std::sin(a), 0} : std::array<float, 3>{0, 0, k == 32 ? 1.0f : -1.0f};
                    float near = 1e30f, edge = 0;
                    for (std::size_t i = 0; i + 2 < points.size(); i += 3) {
                        float at = 0;
                        for (std::size_t c = 0; c < 3; ++c) at += d[c] * (points[i + c] - opening->place.pos[c]);
                        near = std::min(near, at);
                    }
                    for (std::size_t c = 0; c < 3; ++c) edge += std::abs(d[c]) * b.max[c];
                    if (near >= edge) return false;
                }
                return true;
            };
        std::vector<std::vector<float>> hulls;
        if (part == hull_part && !seat_room.empty())
            for (auto& g : outside_boxes(rough, seat_room))
                for (auto& h : convex_pieces(g.positions, g.indices, std::max<std::size_t>(2, pieces / 2))) try {
                        (void)write_hull_jcs({h});
                        hulls.push_back(std::move(h));
                    } catch (const Error&) {}  // a flat strip along the room: nothing to run into
        if (hulls.empty()) hulls = convex_pieces(rough.positions, rough.indices, pieces, closes);
        std::vector<std::uint8_t> shape;
        try {
            shape = write_hull_jcs(hulls);
        } catch (const Error&) {  // a flat piece (a sheet, a decal) has no volume: its box, a little thicker, stands in
            if (like.kind == OwnKind::Ship && simplify && part == hull_part) throw;
            Bounds box = bounds(mesh);
            const float thick = 0.01f + 0.01f * std::max({box.max[0] - box.min[0], box.max[1] - box.min[1], box.max[2] - box.min[2]});
            for (std::size_t k = 0; k < 3; ++k)
                if (box.max[k] - box.min[k] < thick) box.min[k] -= thick / 2, box.max[k] += thick / 2;
            shape = write_hull_jcs({box_mesh(box).positions});
        }
        const int version = std::atoi(fs.game_version().c_str());
        out.files.push_back({stem + "-hull.jcs", jcs_for(shape, version)});
        out.files.push_back({stem + "-mesh.jcs", jcs_for(write_mesh_jcs(c1.positions, c1.indices), version)});
        return lods.size();
    };
    struct Written {
        std::vector<std::string> materials;
        std::size_t lods = 1;
        Bounds box;
    };
    std::map<std::string, Written> parts;  // those that move, and a weapon's
    // what of a ship moves by itself: landing gear, canopy, hatches
    const auto moving = like.kind == OwnKind::Ship && !fit.parts.empty() ? kept_moving_parts(fit) : std::vector<WeaponPart>();
    Bounds hull_box = fit.bounds;
    std::vector<std::string> hull_materials = material_names;
    auto stand_in = [&](const std::string& name) {  // hidden, so that what hangs on it still moves
        Written w;
        w.box.min = {-0.05f, -0.05f, -0.05f}, w.box.max = {0.05f, 0.05f, 0.05f}, w.box.empty = false;
        w.materials = {material_names.front()};
        write_part(name, box_mesh(w.box), w.materials, 1, false);
        return parts.emplace(name, std::move(w)).first;
    };
    std::size_t lod_count = 1;
    const std::string hull = out.component + "_hull";
    if (like.kind == OwnKind::Weapon) {
        for (auto& p : fit.parts) {
            Written w;
            const Mesh m = part_mesh(fit, p, material_names, w.materials);
            if (m.indices.empty()) continue;
            w.box = bounds(m);
            w.lods = write_part(p.name, m, w.materials, 4, true);
            parts[p.name] = std::move(w);
        }
    } else {
        const std::size_t pieces = gate ? 96 : like.kind == OwnKind::Module || pad ? 24 : cockpit ? 16 : like.size == "s" ? 6 : like.size == "m" ? 10 : like.size == "l" ? 20 : 32;
        step();
        if (fit.hull.indices.empty()) {  // (a pad nobody sees)
        } else if (like.around && like.kind == OwnKind::Module) {
            hull_materials.clear();
            if (const Mesh still = part_mesh(fit, WeaponPart{kHullPart}, material_names, hull_materials); !still.indices.empty()) {
                hull_box = bounds(still);
                lod_count = write_part(hull_part, still, hull_materials, pieces, true);
            }
            Written w;
            if (const Mesh ground = part_mesh(fit, WeaponPart{kFloorPart}, material_names, w.materials); !ground.indices.empty()) {
                w.box = bounds(ground);
                w.lods = write_part(kFloorMesh, ground, w.materials, 24, true, true);
                parts[kFloorMesh] = std::move(w);
            }
        } else if (moving.empty()) {
            lod_count = write_part(hull_part, fit.hull, material_names, pieces, true);
        } else {
            hull_materials.clear();
            const Mesh still = part_mesh(fit, WeaponPart{hull_part}, material_names, hull_materials);
            if (still.indices.empty()) throw MessageError({L("Every piece of the model is a moving part: one at least has to be the hull."), {}});
            hull_box = bounds(still);
            lod_count = write_part(hull_part, still, hull_materials, pieces, true);
            for (auto& p : moving) {
                Written w;
                const Mesh m = part_mesh(fit, p, material_names, w.materials);
                if (m.indices.empty()) continue;
                w.box = bounds(m);
                w.lods = write_part(p.name, m, w.materials, 2, true);
                parts[p.name] = std::move(w);
            }
        }
        for (auto& [box_name, box] : like.boxes) write_part(box_name, box_mesh(box), {"p1effects.p1_lightcone_soft"}, 1, false);  // (what the game's own wear)
    }
    step();

    // the component, in a file of the mod's own, and its index entry
    const auto template_doc = store.document(like.component_file);
    auto comp_doc = std::make_unique<pugi::xml_document>();
    auto comps = comp_doc->append_child("components");
    auto comp = comps.append_copy(find_component(*template_doc, like.component));
    if (like.kind == OwnKind::Weapon) {
        comp.attribute("name").set_value(out.component.c_str());
        comp.child("source").attribute("geometry").set_value(backslashes(own + data).c_str());
        for (auto layer : comp.child("layers").children("layer")) layer.remove_child("lights");
        std::map<std::string, bool> filled;
        for (auto& [part_name, w] : parts) filled[part_name] = true;
        const auto kept = build_weapon_connections(comp, like, fit, filled);
        // how far it turns may have been changed since the last import (the weapon's page): that stays
        if (const auto was = store.index().components.resolve(out.component); again && was && was->exists) {
            const auto before = store.document(was->path);
            const auto old = find_component(*before, out.component);
            for (auto type : {"rotation_x", "rotation_y"}) {
                auto of = [&](const pugi::xml_node& c) { return c.find_node([&](pugi::xml_node n) { return std::string_view(n.name()) == "restriction" && std::string_view(n.attribute("type").value()) == type; }); };
                auto from = of(old), to = of(comp);
                if (!from || !to) continue;
                to.remove_child("limits");
                if (auto limits = from.child("limits")) to.append_copy(limits);
            }
        }
        for (auto& p : kept) {
            auto it = parts.find(p.name);
            if (it == parts.end()) it = stand_in(p.name);
            for (auto c : comp.child("connections").children("connection"))
                if (auto part = c.child("parts").find_child_by_attribute("part", "name", p.name.c_str())) fill_part(part, it->second.box, it->second.materials, it->second.lods);
        }
        const float before = like.bounds.max[2] - like.bounds.min[2], after = fit.bounds.max[2] - fit.bounds.min[2];
        if (const auto tracks = build_weapon_animations(like, kept, comp, before > 0 ? after / before : 1.0f); !tracks.empty()) out.files.push_back({data + ".ani", write_ani(tracks)});
    } else if (around) {
        if (bare) build_bare_pad(comp, like, out.component, fit.only_floors ? "" : hull);
        else if (like.around) build_shell(comp, like, shell_options(fit, like, o), out.component, fit.only_floors ? "" : hull);
        else build_with_cockpit(comp, like, fit, out.component, hull);
    } else {
        build_component(comp, like, fit, out.component, own + data, hull_materials, lod_count, hull_box, hull_part, moving);
        if (!moving.empty()) {
            std::set<std::string> filled;
            for (auto& [part_name, w] : parts) filled.insert(part_name);
            build_moving_connections(comp, find_component(*template_doc, like.component), moving, like.animations, filled);
            build_own_connections(comp, moving, fit.own, filled);
            for (auto& p : moving) {
                auto it = parts.find(p.name);
                if (it == parts.end()) it = stand_in(p.name);
                for (auto c : comp.child("connections").children("connection"))
                    if (auto part = c.child("parts").find_child_by_attribute("part", "name", p.name.c_str())) fill_part(part, it->second.box, it->second.materials, it->second.lods);
            }
            const float before = like.bounds.max[2] - like.bounds.min[2], after = fit.bounds.max[2] - fit.bounds.min[2];
            auto tracks = build_moving_animations(like.animations, moving, before > 0 ? after / before : 1.0f);
            for (auto& p : fit.own)
                if (std::any_of(moving.begin(), moving.end(), [&](auto& m) { return m.name == p.part; })) tracks.insert(tracks.end(), p.tracks.begin(), p.tracks.end());
            out.files.push_back({data + ".ani", write_ani(tracks)});
        }
    }
    const auto uses = earlier && !pad ? model_uses(store, like.folder, out.ware) : std::vector<ModelUse>();
    if (like.kind == OwnKind::Ship) {
        // what no trigger of the game plays, a mission script does; one of an earlier import goes when it is no longer needed
        float travel = 0, boost = 0;
        for (auto& p : fit.own) {
            if (p.when == MoveWhen::Travel) travel = std::max(travel, p.seconds);
            if (p.when == MoveWhen::Boost) boost = std::max(boost, p.seconds);
        }
        std::vector<std::string> on_it = {out.macro};
        for (auto& u : uses)
            if (u.macro) on_it.push_back(u.name);
        const std::string path = own + script_file(out.ware), text = movement_script(out.ware, on_it, travel, boost);
        if (!text.empty()) {
            auto doc = std::make_unique<pugi::xml_document>();
            doc->load_buffer(text.data(), text.size(), pugi::parse_default | pugi::parse_comments | pugi::parse_declaration);
            out.documents[path] = std::move(doc);
        } else if (store.exists(path)) {
            out.documents[path] = nullptr;
        }
    }
    const std::string comp_path = own + like.folder + "/" + out.component + ".xml";
    if (like.kind == OwnKind::Ship) {
        out.places = mounts_of(comp);
        if (earlier && around)  // (fit_ship leaves the points of such a template alone; those moved on the ship's page are meant)
            for (auto c : comp.child("connections").children("connection")) {
                const auto to = o.points.find(c.attribute("name").value());
                if (to == o.points.end() || !is_mount(c) || !earlier->options.points.contains(to->first)) continue;
                auto place = to->second;
                if (place.rot == std::array<float, 4>{0, 0, 0, 1}) place.rot = out.places.at(to->first).rot;
                if (place.rot == std::array<float, 4>{0, 0, 0, -1}) place.rot = {0, 0, 0, 1};
                c.remove_attribute("parent");
                place_connection(c, place);
            }
        if (earlier && !o.reset_places && store.exists(comp_path)) keep_places(comp, find_component(*store.document(comp_path), out.component));
    }
    out.documents[comp_path] = std::move(comp_doc);
    auto index = editable_document(out.documents, documents, kComponents).document_element();
    index_entry(index, out.component, comp_path);
    const std::string hull_path = own + hull_file(like.folder, out.component);
    const bool has_hull = around && !fit.only_floors;
    index_entry(index, hull, has_hull ? hull_path : "");
    if (pad) {  // the bay of a bare one, or what an earlier import left of it
        const std::string bay = out.component + "_bay", bay_macro = bay + "_macro", at = own + bay_file(like.folder, out.component), macro_at = own + bay_macro_file(like.folder, out.component);
        index_entry(index, bay, bare ? at : "");
        index_entry(editable_document(out.documents, documents, kMacros).document_element(), bay_macro, bare ? macro_at : "");
        if (bare) {
            const auto& b = like.bays[0];
            auto bay_doc = std::make_unique<pugi::xml_document>(), macro_doc = std::make_unique<pugi::xml_document>();
            auto copy = bay_doc->append_child("components").append_copy(find_component(*store.document(b.component_file), b.component));
            Bounds plate;
            plate.min = {-0.02f, -0.02f, -0.02f}, plate.max = {0.02f, 0.02f, 0.02f}, plate.empty = false;
            const std::vector<std::string> of_the_game = {"generic.generic_p1_hulltexture"};
            write_part("part_bay", box_mesh(plate), of_the_game, 1, false);
            fill_part(build_bare_bay(copy, like, fit, bay, backslashes(own + data)), plate, of_the_game, 1);
            build_bare_bay_macro(macro_doc->append_child("macros").append_copy(macro_in(*store.document(b.macro_file), b.macro)), bay_macro, bay, o.invisible);
            out.documents[at] = std::move(bay_doc), out.documents[macro_at] = std::move(macro_doc);
            auto held = macro_in(*out.documents[own + macro_file(like.folder, out.ware)], out.macro).child("connections");
            for (auto c = held.first_child(); c;) {
                const auto next = c.next_sibling();
                if (b.connection == c.attribute("ref").value()) c.child("macro").attribute("ref").set_value(bay_macro.c_str());
                else held.remove_child(c);
                c = next;
            }
        } else {
            for (auto& p : {at, macro_at})
                if (store.exists(p)) out.documents[p] = nullptr;
        }
        if (earlier) {
            // the ships with it hang it by the template's connection, which another one may call otherwise
            const std::string was = dockarea_joint(store.game(), store.index(), out.macro);
            const std::string joint = comp.child("connections").find_child([](pugi::xml_node c) { return tags_of_connection(c).contains("component"); }).attribute("name").value();
            if (!was.empty() && !joint.empty() && was != joint)
                each_ship(store, {}, [&](auto& ship, auto& path, auto macro) {
                    for (auto c : macro.child("connections").children("connection"))
                        if (pad_original(c.child("macro").attribute("ref").value()) == out.macro)
                            macro_in(editable_document(out.documents, documents, path), ship).child("connections").find_child_by_attribute("connection", "ref", c.attribute("ref").value())
                                .child("macro").attribute("connection").set_value(joint.c_str());
                });
            if (!renew_ways(out.documents, store, documents, own, macro_in(*out.documents[own + macro_file(like.folder, out.ware)], out.macro), comp))
                out.notes.push_back({L("The pad has fewer landing places than before: the ways you gave ships to the others are gone."), {}});
        }
    }
    if (like.around && like.kind == OwnKind::Module) {  // the room of an own floor, or what an earlier import left of one
        hang_floor(comp, own_macro, floors ? floor : "");
        const std::string room = own + floor_file(like.folder, out.component), room_macro = own + floor_macro_file(like.folder, out.component);
        index_entry(index, floor, floors ? room : "");
        if (floors || store.exists(room_macro)) index_entry(editable_document(out.documents, documents, kMacros).document_element(), floor_macro, floors ? room_macro : "");
        if (floors) {
            const auto& w = parts.at(kFloorMesh);
            auto room_doc = std::make_unique<pugi::xml_document>(), macro_doc = std::make_unique<pugi::xml_document>();
            auto part = floor_component(room_doc->append_child("components"), floor, backslashes(own + data), fit.people);
            part.append_attribute("name") = kFloorMesh;
            fill_part(part, w.box, w.materials, w.lods);
            auto m = macro_doc->append_child("macros").append_child("macro");
            m.append_attribute("name") = floor_macro.c_str(), m.append_attribute("class") = "room";
            m.append_child("component").append_attribute("ref") = floor.c_str();
            out.documents[room] = std::move(room_doc), out.documents[room_macro] = std::move(macro_doc);
        } else {
            for (auto& p : {room, room_macro})
                if (store.exists(p)) out.documents[p] = nullptr;
        }
    }
    if (has_hull) {
        auto hull_doc = std::make_unique<pugi::xml_document>();
        fill_part(hull_component(hull_doc->append_child("components"), hull, backslashes(own + data)), hull_box, hull_materials, lod_count);
        out.documents[hull_path] = std::move(hull_doc);
    } else if (store.exists(hull_path)) {
        out.documents[hull_path] = nullptr;
    }
    follow_model(out.documents, documents, uses, comp, hull_part, !has_hull, !floors);
    step();
    return out;
}

std::vector<std::string> write_ship(const GameFs& base, const std::filesystem::path& project, const ShipFiles& files, const ProjectShip& notes) {
    // the meshes and textures stand ready before the first patch names them, and all of it takes effect together
    FileSet set;
    std::vector<std::string> written;
    for (auto& [path, bytes] : files.files) {
        set.write(in_folder(project, safe_relative(path)), bytes);
        written.push_back(path);
    }
    auto note = notes;
    note.kind = files.kind, note.folder = files.folder, note.component = files.made_from, note.places = files.places;
    set.write(notes_folder(project, files.kind) / utf8_path(notes.id + ".json"), to_json(note).dump(2) + "\n");
    std::vector<std::string> patched;
    for (auto& w : write_project_files(base, project, files.documents, &set))
        if (w.ops) patched.push_back(w.path);
    written.insert(written.begin(), patched.begin(), patched.end());
    std::error_code ec;
    note.written = component_sum(project, files.folder, files.component);  // (known only now: the notes once more)
    write_file(notes_folder(project, files.kind) / utf8_path(notes.id + ".json"), to_json(note).dump(2) + "\n");
    // what an earlier import of this ship wrote, and this one does not
    std::set<std::string> now;
    for (auto& [path, bytes] : files.files) now.insert(path);
    if (const auto ani = data_folder(files.folder, files.ware) + ".ani"; !now.contains(ani)) std::filesystem::remove(in_folder(project, utf8_path(ani)), ec);
    for (const auto& folder : {in_folder(project, utf8_path(data_folder(files.folder, files.ware))), in_folder(project, utf8_path(texture_folder(files.ware)))})
        for (auto& e : std::filesystem::directory_iterator(folder, ec)) {
            const auto rel = e.path().lexically_relative(project).generic_u8string();
            if (!now.contains(std::string(rel.begin(), rel.end()))) std::filesystem::remove(e.path(), ec);
        }
    return written;
}

void remove_ship(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, const std::string& id, OwnKind of, int lang) {
    if (!simple_id(id)) throw Error("bad id");
    std::string ware, folder, component, like;
    for (auto& s : project_ships(project, of))
        if (s.id == id) ware = s.ware, folder = s.folder, component = s.component, like = s.like;
    if (ware.empty())
        throw MessageError({of == OwnKind::Ship ? L("The mod has no imported ship %1.") : of == OwnKind::Module ? L("The mod has no imported module %1.") : of == OwnKind::Weapon ? L("The mod has no imported weapon %1.") : of == OwnKind::Pad ? L("The mod has no landing pad %1 of its own.") : of == OwnKind::Gate ? L("The mod has no gate model %1 of its own.") : L("The mod has no imported cockpit %1."), {id}});
    const auto* kind = find_entity_kind(to_string(of));
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    EditedFiles files;
    if (of != OwnKind::Pad) {  // copies would be left without their model
        auto uses = model_uses(store, folder, ware);
        if (of == OwnKind::Cockpit) std::erase_if(uses, [](auto& u) { return u.direct; });  // (those get the game's back below)
        if (!uses.empty()) throw MessageError({L("The model is still in use: %1. Remove those first."), {names_of(uses)}});
    }
    if (kind && store.read(*kind, ware, 44)) files = store.remove(*kind, ware);
    const std::string own = "extensions/" + normalize_path(store.project_dir()) + "/";
    if (of == OwnKind::Pad) {
        std::string on;
        each_ship(store, {}, [&](auto& ship, auto&, auto macro) {
            for (auto c : macro.child("connections").children("connection"))
                if (pad_original(c.child("macro").attribute("ref").value()) == ware + "_macro") {
                    on += (on.empty() ? "" : ", ") + ship;
                    break;
                }
        });
        if (!on.empty()) throw MessageError({L("This landing pad is still on these ships: %1. Take it off there first."), {on}});
        if (!load_pad(store.game(), store.index(), ware + "_macro").macro.empty()) files = store.edit_pad(ware + "_macro", {});  // (the copies that hold its ways)
        auto macros = editable_document(files, documents, kMacros).document_element();
        for (const auto& [name, file] : {std::pair(ware + "_macro", macro_file(folder, ware)), {ware + "_bay_macro", bay_macro_file(folder, ware)}}) {
            index_entry(macros, name, "");
            if (store.exists(own + file)) files[own + file] = nullptr;
        }
        if (store.exists(own + bay_file(folder, ware))) files[own + bay_file(folder, ware)] = nullptr;
    }
    if (of == OwnKind::Gate) {
        const std::string macro = ware + "_macro";
        std::string on;
        for (auto& h : highways_that_look_like(store, macro, lang)) on += (on.empty() ? "" : ", ") + h;
        if (!on.empty()) throw MessageError({L("Highways still have this model: %1. Choose another model for them first."), {on}});
        for (auto& g : gates_that_look_like(store, macro, lang)) on += (on.empty() ? "" : ", ") + g;
        if (!on.empty()) throw MessageError({L("Gates on the map still have this model: %1. Choose another model for them first."), {on}});
        drop_highway_looks(store, files);  // (left over from a highway that is gone, they would still name it)
        index_entry(editable_document(files, documents, kMacros).document_element(), macro, "");
        if (store.exists(own + macro_file(folder, ware))) files[own + macro_file(folder, ware)] = nullptr;
    }
    if (of == OwnKind::Cockpit && !component.empty()) {  // the ships that have it get the game's back
        each_ship(store, {"s", "m"}, [&](auto& ship, auto& path, auto macro) {
            if (ware == macro.child("component").attribute("ref").value())
                macro_in(editable_document(files, documents, path), ship).child("component").attribute("ref").set_value(component.c_str());
        });
    } else if (of == OwnKind::Cockpit) {
        const std::string macro_name = ware + "_macro";
        if (ware.starts_with("bridge_")) {
            each_ship(store, {"m", "l", "xl"}, [&](auto& ship, auto& path, auto macro) {
                if (macro_name != bridge_of(macro).attribute("ref").value()) return;
                // the one the game has there; a ship of the mod's own: the template's
                std::string back = like;
                if (base.opens(path)) back = bridge_of(macro_in(*store.document(path, false), ship)).attribute("ref").value();
                auto b = bridge_of(macro_in(editable_document(files, documents, path), ship));
                b.attribute("ref").set_value(back.c_str());
                b.attribute("connection").set_value(bridge_connection(store.game(), store.index(), back).c_str());
            });
        } else if (store.exists(kRoomGroups)) {
            write_rooms(files, documents, like, macro_name, false);
        }
        index_entry(editable_document(files, documents, kMacros).document_element(), macro_name, "");
        files[own + macro_file(folder, ware)] = nullptr;
    }
    if (!store.document(kMaterials, false)->document_element().find_child_by_attribute("collection", "name", ware.c_str())) {
        auto& lib = editable_document(files, documents, kMaterials);
        while (auto c = lib.document_element().find_child_by_attribute("collection", "name", ware.c_str())) lib.document_element().remove_child(c);
    }
    auto index = editable_document(files, documents, kComponents).document_element();
    index_entry(index, ware, "");
    index_entry(index, ware + "_hull", "");
    if (of == OwnKind::Pad) index_entry(index, ware + "_bay", "");
    if (of == OwnKind::Ship && store.exists(own + script_file(ware))) files[own + script_file(ware)] = nullptr;
    if (store.exists(own + hull_file(folder, ware))) files[own + hull_file(folder, ware)] = nullptr;
    if (store.exists(own + floor_macro_file(folder, ware))) {
        index_entry(index, ware + "_floor", "");
        index_entry(editable_document(files, documents, kMacros).document_element(), ware + "_floor_macro", "");
        files[own + floor_file(folder, ware)] = nullptr, files[own + floor_macro_file(folder, ware)] = nullptr;
    }
    if (store.document(kIcons)->document_element().find_child_by_attribute("icon", "name", ware.c_str())) {
        auto& icons = editable_document(files, documents, kIcons);
        while (auto i = icons.document_element().find_child_by_attribute("icon", "name", ware.c_str())) icons.document_element().remove_child(i);
    }
    if (of == OwnKind::Module) {
        auto groups = editable_document(files, documents, kModuleGroups).document_element();
        while (auto g = groups.find_child_by_attribute("group", "name", ware.c_str())) groups.remove_child(g);
        auto plans = editable_document(files, documents, kModules).document_element();
        while (auto m = plans.find_child_by_attribute("module", "group", ware.c_str())) plans.remove_child(m);
    }
    std::error_code ec;
    const auto picture = picture_file(of, ware);
    std::filesystem::remove(in_folder(project, utf8_path(picture + ".gz")), ec);
    for (auto p : {picture.substr(0, picture.rfind('/')), std::string("assets/textures/ui")}) std::filesystem::remove(project / p, ec);
    files[own + folder + "/" + ware + ".xml"] = nullptr;
    for (auto& [path, doc] : store.unused_texts(files)) files[path] = std::move(doc);
    write_project_files(base, project, files);
    for (auto& f : {data_folder(folder, ware), texture_folder(ware)}) std::filesystem::remove_all(in_folder(project, utf8_path(f)), ec);
    std::filesystem::remove(in_folder(project, utf8_path(data_folder(folder, ware) + ".ani")), ec);
    std::filesystem::remove(notes_folder(project, of) / utf8_path(id + ".json"), ec);
    // (the folders above, only when empty)
    std::filesystem::remove(project / "assets/textures", ec);
    std::filesystem::remove(in_folder(project, utf8_path(folder + "/macros")), ec);
    std::filesystem::remove(project / "md", ec);
    for (std::string p = folder; !p.empty(); p = p.substr(0, p.find('/') == p.npos ? 0 : p.rfind('/'))) std::filesystem::remove(in_folder(project, utf8_path(p)), ec);
    std::filesystem::remove(notes_folder(project, of), ec);
    std::filesystem::remove(project / ".x4kit", ec);
}

std::vector<std::uint8_t> ship_icon_file(const Image& picture, std::uint32_t size) {
    // uncompressed 32 bits, one level: as assets/textures/ui/shipicon/*.gz are, and some of stationmodules and upgrades
    const Image img = resample(picture, size, size);
    std::vector<std::uint8_t> dds;
    auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) dds.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    dds.insert(dds.end(), {'D', 'D', 'S', ' '});
    u32(124), u32(0x100f), u32(size), u32(size), u32(size * 4), u32(0), u32(1);
    for (int i = 0; i < 11; ++i) u32(0);
    u32(32), u32(0x41), u32(0), u32(32), u32(0xff0000), u32(0xff00), u32(0xff), u32(0xff000000);
    u32(0x1000), u32(0), u32(0), u32(0), u32(0);
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) dds.insert(dds.end(), {img.rgba[i + 2], img.rgba[i + 1], img.rgba[i], img.rgba[i + 3]});
    return gzip(dds);
}

}  // namespace x4

namespace x4 {

std::vector<ProjectChange> with_ship_changes(const std::filesystem::path& project, const std::string& mod, std::vector<ProjectChange> changes) {
    const auto mine = project_models(project);
    if (mine.empty()) return changes;
    // what an imported ship is made of is the ship: its files and its entries in the shared libraries go under its row
    std::vector<std::string> own;
    for (auto& s : mine) {
        const std::string root = "extensions/" + normalize_path(mod) + "/";
        for (const auto& p : {data_folder(s.folder, s.ware) + "/", data_folder(s.folder, s.ware) + ".ani", texture_folder(s.ware) + "/",
                              picture_file(s.kind, s.ware) + ".", script_file(s.ware), s.folder + "/" + s.ware + ".xml", hull_file(s.folder, s.ware),
                              floor_file(s.folder, s.ware), floor_macro_file(s.folder, s.ware), bay_file(s.folder, s.ware), bay_macro_file(s.folder, s.ware),
                              has_no_ware(s.kind) ? macro_file(s.folder, s.ware) : s.folder + "/" + s.ware + ".xml"})
            own.push_back(root + p);
    }
    const bool rooms = std::any_of(mine.begin(), mine.end(), [](auto& s) { return s.ware.starts_with("room_own_"); });
    const auto shared = [&](auto& c) { return (rooms && c.path == kRoomGroups) || c.path == "index/components.xml" || c.path == kMaterials || c.path == kIcons || c.path == kModuleGroups; };
    const bool only_ships = std::none_of(changes.begin(), changes.end(), [&](auto& c) {
        return c.kind.empty() && shared(c) &&
               std::none_of(mine.begin(), mine.end(), [&](auto& s) { return c.target.find(s.ware) != std::string::npos; }) && !c.target.empty();
    });
    std::erase_if(changes, [&](auto& c) {
        // (the plans by which the factions build an own module: <ware>, <ware>_2 ...)
        if (c.kind == "moduleplan")
            return std::any_of(mine.begin(), mine.end(), [&](auto& s) {
                if (s.kind != OwnKind::Module || !c.id.starts_with(s.ware)) return false;
                const auto rest = c.id.substr(s.ware.size());
                return rest.empty() || (rest.size() > 1 && rest[0] == '_' && rest.find_first_not_of("0123456789", 1) == rest.npos);
            });
        if (!c.kind.empty()) return false;
        if (c.path == kMacros && std::any_of(mine.begin(), mine.end(), [&](auto& s) { return c.target.find(s.ware + "_floor_macro") != std::string::npos; })) return true;
        if ((c.path == kMacros || c.path == kRoomGroups) &&
            std::any_of(mine.begin(), mine.end(), [&](auto& s) { return has_no_ware(s.kind) && c.target.find(s.ware) != std::string::npos; }))
            return true;
        if (std::any_of(own.begin(), own.end(), [&](auto& p) { return c.path.starts_with(p); })) return true;
        return only_ships && shared(c);
    });
    for (auto& s : mine)
        for (auto& c : changes)
            if (c.kind == to_string(s.kind) && c.id == s.ware && c.field.empty()) c.where = "imported";  // (the editor offers "read again")
    for (auto& s : mine)
        if (has_no_ware(s.kind)) {  // (no entity kind lists it)
            ProjectChange c;
            c.kind = to_string(s.kind), c.id = s.ware, c.name = s.options.name.empty() ? s.id : s.options.name;
            c.path = "extensions/" + normalize_path(mod) + "/" + s.folder + "/" + s.ware + ".xml", c.action = "added", c.where = "imported";
            changes.push_back(std::move(c));
        }
    return changes;
}

}  // namespace x4
