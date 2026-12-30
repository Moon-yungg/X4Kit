// Own ships, the geometric half: a template ship's hull and points, a model fitted to it, and a game ship out to glTF
// (x4/ship.h, docs/SHIPS.md)
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>

#include "own_motion.h"
#include "pad.h"
#include "shell.h"
#include "weapon_parts.h"
#include "x4/edited.h"
#include "x4/entity_kind.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/map_edit.h"
#include "x4/material.h"
#include "x4/model.h"
#include "x4/ship.h"
#include "x4/texture.h"

namespace x4 {
namespace {

using V3 = std::array<float, 3>;

V3 sub(V3 a, V3 b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 add(V3 a, V3 b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 mul(V3 a, float s) { return {a[0] * s, a[1] * s, a[2] * s}; }
float dot(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(V3 a, V3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float length(V3 a) { return std::sqrt(dot(a, a)); }

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool has_tag(std::string_view tags, std::string_view tag) {
    std::size_t at = 0;
    while (at < tags.size()) {
        const auto end = std::min(tags.find(' ', at), tags.size());
        if (tags.substr(at, end - at) == tag) return true;
        at = end + 1;
    }
    return false;
}

ShipPointKind kind_of(std::string_view name, std::string_view tags) {
    if (has_tag(tags, "engine")) return ShipPointKind::Engine;
    if (has_tag(tags, "turret")) return ShipPointKind::Turret;
    if (has_tag(tags, "weapon")) return ShipPointKind::Weapon;
    if (has_tag(tags, "shield")) return ShipPointKind::Shield;
    if (has_tag(tags, "cockpit")) return ShipPointKind::Cockpit;
    if (has_tag(tags, "player") || has_tag(tags, "playercontrol")) return ShipPointKind::Camera;
    if (has_tag(tags, "storage")) return ShipPointKind::Storage;
    // where ships dock on it or it docks: outside or in its skin (a bay for drones inside is "dockingbay": not one)
    if (has_tag(tags, "dockpos") || has_tag(tags, "launchtube") || has_tag(tags, "dockarea") || tags.find("dock_") != std::string_view::npos) return ShipPointKind::Dock;
    if (name.starts_with("trail:")) return ShipPointKind::Exhaust;
    return ShipPointKind::Other;
}
ShipPointKind kind_of(std::string_view name, std::string_view tags, OwnKind of) {
    if (of == OwnKind::Module && has_tag(tags, "snap")) return ShipPointKind::Snap;
    if (of == OwnKind::Module && has_tag(tags, "cargobay")) return ShipPointKind::Storage;
    if (of == OwnKind::Module && (has_tag(tags, "dockingbay") || name.find("launchtube") != std::string_view::npos)) return ShipPointKind::Dock;
    if (of == OwnKind::Weapon && (has_tag(tags, "laser") || has_tag(tags, "rocket"))) return ShipPointKind::Muzzle;
    return kind_of(name, tags);
}

// points that sit on the hull's skin and follow it; the others are inside and keep their share of the hull's box
bool on_skin(ShipPointKind k) {
    return k == ShipPointKind::Engine || k == ShipPointKind::Weapon || k == ShipPointKind::Turret || k == ShipPointKind::Exhaust ||
           k == ShipPointKind::Dock;
}
bool on_skin(const ShipPoint& p, OwnKind of) {
    if (of == OwnKind::Ship) return on_skin(p.kind);
    if (p.kind == ShipPointKind::Muzzle || p.kind == ShipPointKind::Shield) return true;
    // (a module's data leaks, mission boards and advertising hang on its walls)
    for (auto tag : {"info", "mission", "adspot", "adsign"})
        if (has_tag(p.tags, tag)) return true;
    return on_skin(p.kind);
}

// (the mast of a highway stands beside the road, a ring round it)
bool goes_round(const Bounds& b, const ShellZone& opening) {
    const auto& at = opening.place.pos;
    return b.min[0] < at[0] + opening.box.min[0] && b.max[0] > at[0] + opening.box.max[0] && b.min[1] < at[1] + opening.box.min[1] && b.max[1] > at[1] + opening.box.max[1];
}

// what the size of a model is taken by: a ship and a gun by their length, a module and a turret by their longest side
float extent(const Bounds& b, const ShipTemplate& like) {
    if (like.kind == OwnKind::Gate) return std::max(b.max[0] - b.min[0], b.max[1] - b.min[1]);  // (its width: accelerators are up to 9 km long, a ring for one is not)
    if (like.kind == OwnKind::Ship || like.cls == "weapon" || like.cls == "missilelauncher") return b.max[2] - b.min[2];
    return std::max({b.max[0] - b.min[0], b.max[1] - b.min[1], b.max[2] - b.min[2]});
}

// the kinds of module an own model can become, with the word the game's wares have for them (docs/MODELS.md, "Which modules")
const std::map<std::string, const char*, std::less<>> kModules = {
    {"production", "prod"}, {"storage", "stor"}, {"habitation", "hab"}, {"connectionmodule", "conn"}, {"defencemodule", "def"},
    {"pier", "pier"}, {"radar", "radar"}, {"welfaremodule", "welfare"},
    {"buildmodule", "build"}, {"dockarea", "dock"}, {"processingmodule", "proc"}};
// those that work by their own moving parts, or where people walk: only their skin gives way (shell.h)
const std::set<std::string, std::less<>> kAround = {"buildmodule", "dockarea", "processingmodule"};

// (docks that only the online ventures' ships use, with discs their ships leave through hanging on the skin)
bool for_ventures(const std::string& macro) { return lower(macro).find("_venturer_") != std::string::npos; }

bool below_reference(const GltfFile& model, std::size_t node) {
    int up = static_cast<int>(node);
    for (std::size_t depth = 0; up >= 0 && depth < 256; ++depth, up = model.nodes[static_cast<std::size_t>(up)].parent)
        if (model.nodes[static_cast<std::size_t>(up)].name.starts_with(kReferenceNode)) return true;  // (a program may put ".001" behind it)
    return false;
}

// the ware or macro `name`: its macro, and the ware's id when one sells it
std::string macro_of_ware(const GameFs& fs, std::string_view name, std::string* ware = nullptr) {
    const auto wares = fs.merge_xml("libraries/wares.xml");
    const std::string wanted = lower(std::string(name));
    for (auto w : wares.doc->document_element().children("ware"))
        if (lower(w.attribute("id").value()) == wanted || lower(w.child("component").attribute("ref").value()) == wanted) {
            if (ware) *ware = w.attribute("id").value();
            return w.child("component").attribute("ref").value();
        }
    return std::string(name);
}

bool has_seat(const pugi::xml_node& component) {
    return static_cast<bool>(component.select_node("connections/connection[contains(@tags, 'pilot')]")) && !cockpit_parts(component).empty();
}
const std::set<std::string, std::less<>> kWeapons = {"weapon", "missilelauncher", "turret", "missileturret"};

std::string weapon_size(const pugi::xml_node& component) {
    // (a mod may leave "component" out: then any connection that is not one of its parts)
    for (const bool tagged : {true, false})
    for (auto c : component.child("connections").children("connection")) {
        const std::string tags = c.attribute("tags").value();
        if (tagged ? !has_tag(tags, "component") : has_tag(tags, "part")) continue;
        for (auto [tag, size] : {std::pair{"extralarge", "xl"}, {"large", "l"}, {"medium", "m"}, {"small", "s"}})
            if (has_tag(tags, tag)) return size;
    }
    return {};
}

// how far along `d` from `p` the mesh's last face lies (before p: negative)
std::optional<float> last_hit(const Mesh& m, V3 p, V3 d) {
    std::optional<float> best;
    for (std::size_t t = 0; t + 2 < m.indices.size(); t += 3) {  // Moeller, Trumbore
        auto v = [&](std::size_t k) { const float* q = &m.positions[m.indices[t + k] * 3]; return V3{q[0], q[1], q[2]}; };
        const V3 a = v(0), e1 = sub(v(1), a), e2 = sub(v(2), a), h = cross(d, e2);
        const float det = dot(e1, h);
        if (std::abs(det) < 1e-12f) continue;
        const V3 s = sub(p, a), q = cross(s, e1);
        const float u = dot(s, h) / det, w = dot(d, q) / det, x = dot(e2, q) / det;
        if (u < -1e-4f || w < -1e-4f || u + w > 1.0001f) continue;
        if (!best || x > *best) best = x;
    }
    return best;
}

void append(Mesh& to, const Mesh& m, const Transform& t) {
    const auto base = static_cast<std::uint32_t>(to.vertex_count());
    for (std::size_t i = 0; i < m.vertex_count(); ++i) {
        const auto p = t.apply({m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]});
        to.positions.insert(to.positions.end(), p.begin(), p.end());
    }
    const auto first = static_cast<std::uint32_t>(to.indices.size());
    for (auto i : m.indices) to.indices.push_back(base + i);
    to.groups.push_back({"", first, static_cast<std::uint32_t>(m.indices.size())});
}

// signed volume of a closed mesh as written (the sign says which way its faces look)
double signed_volume(const Mesh& m) {
    double v = 0;
    for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        const float* a = &m.positions[m.indices[i] * 3];
        const float* b = &m.positions[m.indices[i + 1] * 3];
        const float* c = &m.positions[m.indices[i + 2] * 3];
        v += (double(a[0]) * (double(b[1]) * c[2] - double(b[2]) * c[1]) + double(a[1]) * (double(b[2]) * c[0] - double(b[0]) * c[2]) +
              double(a[2]) * (double(b[0]) * c[1] - double(b[1]) * c[0])) / 6;
    }
    return v;
}

// the nearest point of a mesh's surface (brute force over a cell grid of triangles)
struct Surface {
    const Mesh& m;
    std::map<std::array<int, 3>, std::vector<std::uint32_t>> cells;
    float cell = 1;
    std::array<float, 3> lo{};
    explicit Surface(const Mesh& mesh) : m(mesh) {
        const auto b = bounds(mesh);
        lo = b.min;
        const float span = std::max({b.max[0] - b.min[0], b.max[1] - b.min[1], b.max[2] - b.min[2], 1e-3f});
        cell = span / 24;
        for (std::uint32_t t = 0; t + 2 < m.indices.size(); t += 3) {
            std::array<int, 3> a{}, z{};
            for (int k = 0; k < 3; ++k) {
                float mn = 1e30f, mx = -1e30f;
                for (int v = 0; v < 3; ++v) mn = std::min(mn, m.positions[m.indices[t + v] * 3 + k]), mx = std::max(mx, m.positions[m.indices[t + v] * 3 + k]);
                a[k] = static_cast<int>(std::floor((mn - lo[k]) / cell)), z[k] = static_cast<int>(std::floor((mx - lo[k]) / cell));
            }
            for (int x = a[0]; x <= z[0]; ++x)
                for (int y = a[1]; y <= z[1]; ++y)
                    for (int w = a[2]; w <= z[2]; ++w) cells[{x, y, w}].push_back(t);
        }
    }
    static V3 closest(V3 p, V3 a, V3 b, V3 c) {  // Ericson, Real-Time Collision Detection 5.1.5
        const V3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
        const float d1 = dot(ab, ap), d2 = dot(ac, ap);
        if (d1 <= 0 && d2 <= 0) return a;
        const V3 bp = sub(p, b);
        const float d3 = dot(ab, bp), d4 = dot(ac, bp);
        if (d3 >= 0 && d4 <= d3) return b;
        const float vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0) return add(a, mul(ab, d1 / (d1 - d3)));
        const V3 cp = sub(p, c);
        const float d5 = dot(ab, cp), d6 = dot(ac, cp);
        if (d6 >= 0 && d5 <= d6) return c;
        const float vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0) return add(a, mul(ac, d2 / (d2 - d6)));
        const float va = d3 * d6 - d5 * d4;
        if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return add(b, mul(sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
        const float denom = 1 / (va + vb + vc);
        return add(a, add(mul(ab, vb * denom), mul(ac, vc * denom)));
    }
    V3 nearest(V3 p) const {
        V3 best = p;
        float best_d = 1e30f;
        std::array<int, 3> c{};
        for (int k = 0; k < 3; ++k) c[static_cast<std::size_t>(k)] = static_cast<int>(std::floor((p[static_cast<std::size_t>(k)] - lo[static_cast<std::size_t>(k)]) / cell));
        for (int r = 0; r < 26 && best_d > 1e29f; ++r) {  // grow the search until something is found, then one ring more
            for (int x = c[0] - r; x <= c[0] + r; ++x)
                for (int y = c[1] - r; y <= c[1] + r; ++y)
                    for (int z = c[2] - r; z <= c[2] + r; ++z) {
                        if (std::max({std::abs(x - c[0]), std::abs(y - c[1]), std::abs(z - c[2])}) != r) continue;
                        auto it = cells.find({x, y, z});
                        if (it == cells.end()) continue;
                        for (auto t : it->second) {
                            auto v = [&](int k) { const float* q = &m.positions[m.indices[t + static_cast<std::uint32_t>(k)] * 3]; return V3{q[0], q[1], q[2]}; };
                            const V3 q = closest(p, v(0), v(1), v(2));
                            const float d = length(sub(q, p));
                            if (d < best_d) best_d = d, best = q;
                        }
                    }
        }
        return best;
    }
};

}  // namespace

Transform ship_point_from_model(std::array<float, 3> m, const ShipFit& fit, const ShipImportOptions& o) {
    auto unit = [](Axis a) -> V3 {
        const int i = static_cast<int>(a);
        V3 v{};
        v[static_cast<std::size_t>(i / 2)] = i % 2 ? -1.0f : 1.0f;
        return v;
    };
    const V3 F = unit(o.forward), U = unit(o.up), R = cross(F, U);
    Transform t;
    t.pos = add(mul(V3{dot(m, R), dot(m, U), dot(m, F)}, fit.scale), fit.move);
    return t;
}

std::vector<std::string> place_named_points(const GltfFile& model, const ShipTemplate& like, ShipImportOptions& o) {
    std::vector<std::string> out;
    if (like.around && !bare_pad(like, o)) return out;  // (what it is joined by stays where the template has it)
    std::set<std::string> names;
    for (auto& p : like.points) names.insert(p.name);
    ShipFit fit;  // (only where the model lies counts, read when the first is found)
    // (a ship's: as it flies, see own_motion.h)
    const auto global = like.kind == OwnKind::Ship ? read_own_motions(model, o).global : gltf_global(model);
    auto place = [&](const std::string& point, const GltfMatrix& g) {
        if (o.points.contains(point)) return;
        if (out.empty()) {
            auto probe = o;
            probe.points.clear();
            fit = fit_ship(model, like, probe);
        }
        o.points[point] = ship_point_from_model({g[12], g[13], g[14]}, fit, o);
        out.push_back(point);
    };
    for (std::size_t n = 0; n < model.nodes.size(); ++n) {
        const auto& node = model.nodes[n];
        if (node.mesh < 0 && names.contains(node.name)) place(node.name, global[n]);
        // a piece turns about its own origin; one whose origin is the file's has none that means anything
        const auto part = weapon_part_named(like.parts, node.name);
        if (!part.empty() && names.contains("part:" + part) && (std::abs(global[n][12]) + std::abs(global[n][13]) + std::abs(global[n][14]) > 1e-6f)) place("part:" + part, global[n]);
    }
    return out;
}

GltfFile export_ship(const GameFs& fs, const AssetIndex& index, std::string_view name, OwnKind kind, const std::map<std::string, std::string>& made_from, bool whole) {
    const ShipTemplate t = read_ship_template(fs, index, name, kind, made_from);
    whole = whole && kind == OwnKind::Pad;
    ModelOptions with;
    with.connected = whole;
    if (whole) with.loadout = "none";
    const Model model = load_model(fs, index, made_from.empty() || kind == OwnKind::Pad ? t.macro : t.component, with);
    const auto effects = effect_materials(fs);
    const auto library = MaterialLibrary::load(fs);
    GltfFile g;
    g.generator = "X4Kit";
    std::map<std::string, int> materials, pictures;
    auto material = [&](const std::string& mat) {
        auto [it, fresh] = materials.try_emplace(lower(mat), static_cast<int>(g.materials.size()));
        if (!fresh) return it->second;
        GltfMaterial m;
        m.name = mat;
        m.metallic = 0, m.roughness = 0.5f;
        if (const Material* lm = library.find(mat)) {
            const std::string file = texture_file(fs, lm->map("diffuse_map"));
            if (!file.empty()) {
                auto [p, new_picture] = pictures.try_emplace(file, static_cast<int>(g.images.size()));
                if (new_picture) {
                    GltfImage img;
                    img.name = file.substr(file.rfind('/') + 1);
                    try {
                        const auto* vf = fs.find(file);
                        img.bytes = write_png(shrink(read_texture(fs.read(vf->base ? *vf->base : vf->patches.back())), 1024));
                    } catch (const Error&) {  // (a picture the reader does not take: the material keeps its colour)
                    }
                    g.images.push_back(std::move(img));
                }
                m.base_image = p->second;
            }
        }
        g.materials.push_back(std::move(m));
        return it->second;
    };
    // game space to glTF: the ship's right is +x in the game and -x in glTF (x4/ship.h, Axis); a mirror, so the order of
    // the triangles stays
    // a weapon: the game's many parts gathered to those a new one keeps, each turning about its own origin
    std::map<std::string, Transform> pose;
    std::map<std::string, std::size_t> gathered;  // WeaponPart -> its mesh
    std::map<std::string, std::string> parent_of;
    const bool jointed = !t.parts.empty();  // a weapon, or a ship with parts that move
    if (jointed) pose = kind == OwnKind::Weapon ? weapon_pose(model, t.animations) : weapon_pose(model, t.animations, rest_pose);
    for (auto& p : model.parts)
        if (p.slot.empty()) parent_of[p.name] = p.parent;
    auto weapon_part = [&](std::string part) -> const WeaponPart& {
        for (int depth = 0; depth < 32 && !part.empty(); ++depth, part = parent_of[part])
            for (auto& w : t.parts)
                if (w.name == part) return w;
        return t.parts.front();
    };
    std::set<std::string> replaced;  // of an `around` template
    for (auto& p : t.shell)
        if (t.around && p.fate != ShellFate::Keep) replaced.insert(p.name);
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const auto& p = model.parts[i];
        const Mesh& m = model.meshes[i];
        if (t.around && !whole && !replaced.contains(p.name)) continue;
        if ((!p.slot.empty() && !whole) || (kind != OwnKind::Weapon && !p.ref.empty()) || p.invisible || m.indices.empty() || is_effect(m, effects)) continue;
        Transform placed = p.world;
        std::string part;
        if (const auto& w = jointed ? weapon_part(p.name) : WeaponPart{}; jointed && (kind == OwnKind::Weapon || w.role != WeaponPart::Role::Still)) {
            part = w.name;
            placed = Transform{w.place.pos, {0, 0, 0, 1}}.inverse() * pose.at(p.name) * p.pivot;  // (moved to its origin, not turned)
        }
        GltfMesh gm;
        gm.name = part.empty() ? p.name : part;
        auto groups = m.groups;
        if (groups.empty()) groups.push_back({"", 0, static_cast<std::uint32_t>(m.indices.size())});
        for (auto& grp : groups) {
            if (is_effect(grp, effects)) continue;
            GltfPrimitive prim;
            std::map<std::uint32_t, std::uint32_t> used;
            for (std::uint32_t k = grp.first; k < grp.first + grp.count && k < m.indices.size(); ++k) {
                const auto v = m.indices[k];
                auto [it, fresh] = used.try_emplace(v, static_cast<std::uint32_t>(prim.vertex_count()));
                if (fresh) {
                    const auto w = placed.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
                    prim.positions.insert(prim.positions.end(), {-w[0], w[1], w[2]});
                    if (m.normals.size() == m.positions.size()) {
                        const auto n = placed.rotate({m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]});
                        prim.normals.insert(prim.normals.end(), {-n[0], n[1], n[2]});
                    }
                    if (m.uvs.size() == m.vertex_count() * 2) prim.uvs.insert(prim.uvs.end(), {m.uvs[v * 2], m.uvs[v * 2 + 1]});
                }
                prim.indices.push_back(it->second);
            }
            prim.material = material(grp.material);
            gm.primitives.push_back(std::move(prim));
        }
        if (gm.primitives.empty()) continue;
        if (auto it = gathered.find(part); !part.empty() && it != gathered.end()) {
            for (auto& prim : gm.primitives) g.meshes[it->second].primitives.push_back(std::move(prim));
            continue;
        }
        GltfNode node;
        node.name = gm.name;
        if (!part.empty()) {
            const auto& at = weapon_part(p.name).place.pos;
            node.translation = {-at[0], at[1], at[2]};
            gathered[part] = g.meshes.size();
        }
        node.mesh = static_cast<int>(g.meshes.size());
        g.meshes.push_back(std::move(gm));
        g.nodes.push_back(std::move(node));
    }
    int below = -1;
    if (t.around && !whole) {  // what stays, to build round: an import leaves it out
        GltfNode root;
        root.name = kReferenceNode;
        below = static_cast<int>(g.nodes.size());
        g.nodes.push_back(root);
        GltfFile stays = shell_view(fs, index, t);
        std::map<int, int> taken;  // (landing places of one shape share their meshes)
        for (auto& n : stays.nodes) {
            if (n.name.starts_with("part:") && replaced.contains(n.name.substr(5))) continue;
            const auto [it, fresh] = taken.try_emplace(n.mesh, static_cast<int>(g.meshes.size()));
            if (fresh) {
                g.meshes.push_back(std::move(stays.meshes[static_cast<std::size_t>(n.mesh)]));
                for (auto& prim : g.meshes.back().primitives) prim.material += static_cast<int>(g.materials.size());
            }
            n.parent = below, n.mesh = it->second;
            g.nodes.push_back(n);
        }
        g.materials.insert(g.materials.end(), stays.materials.begin(), stays.materials.end());
    }
    for (auto& p : t.points) {
        if (p.name.starts_with("trail:") || p.kind == ShipPointKind::Joint) continue;  // (no connection: an import reads them by order)
        GltfNode node;
        node.name = p.name;
        node.parent = below;
        node.translation = {-p.place.pos[0], p.place.pos[1], p.place.pos[2]};
        node.rotation = {p.place.rot[0], -p.place.rot[1], -p.place.rot[2], p.place.rot[3]};
        g.nodes.push_back(std::move(node));
    }
    return g;
}

const char* to_string(ShipPointKind k) {
    static const char* n[] = {"engine", "weapon", "turret", "shield", "dock", "cockpit", "camera", "exhaust", "storage", "other", "snap", "muzzle", "joint"};
    return n[static_cast<int>(k)];
}

const char* to_string(OwnKind k) {
    static const char* n[] = {"ship", "module", "weapon", "cockpit", "pad", "gatemodel"};
    return n[static_cast<int>(k)];
}
OwnKind parse_own_kind(std::string_view s) {
    for (auto k : {OwnKind::Ship, OwnKind::Module, OwnKind::Weapon, OwnKind::Cockpit, OwnKind::Pad, OwnKind::Gate})
        if (s == to_string(k)) return k;
    throw Error("a model becomes a ship, module, weapon, cockpit, pad or gatemodel: " + std::string(s));
}

Axis parse_axis(std::string_view s) {
    std::string t = lower(std::string(s));
    if (!t.empty() && t[0] != '+' && t[0] != '-') t = "+" + t;
    static const std::map<std::string, Axis> m = {{"+x", Axis::PlusX}, {"-x", Axis::MinusX}, {"+y", Axis::PlusY},
                                                  {"-y", Axis::MinusY}, {"+z", Axis::PlusZ}, {"-z", Axis::MinusZ}};
    auto it = m.find(t);
    if (it == m.end()) throw Error("an axis is +x, -x, +y, -y, +z or -z: " + std::string(s));
    return it->second;
}

const char* to_string(Axis a) {
    static const char* n[] = {"+x", "-x", "+y", "-y", "+z", "-z"};
    return n[static_cast<int>(a)];
}

std::array<float, 4> looking_along(Axis a) {
    constexpr float h = 0.70710678f;
    switch (a) {
        case Axis::PlusX: return {0, h, 0, h};
        case Axis::MinusX: return {0, -h, 0, h};
        case Axis::PlusY: return {-h, 0, 0, h};
        case Axis::MinusY: return {h, 0, 0, h};
        case Axis::MinusZ: return {0, 1, 0, 0};
        default: return {0, 0, 0, -1};  // (no turn, but not {0,0,0,1}, which fit_ship takes for "the template's")
    }
}

static std::vector<ShipChoice> other_templates(const GameFs& fs, const AssetIndex& index, OwnKind kind) {
    std::vector<ShipChoice> out;
    const auto wares = fs.merge_xml("libraries/wares.xml");
    for (auto w : wares.doc->document_element().children("ware")) {
        const std::string id = w.attribute("id").value(), name = w.child("component").attribute("ref").value();
        if (name.empty() || is_own_ware(id)) continue;
        if (kind == OwnKind::Module ? !has_tag(w.attribute("tags").value(), "module") : !is_equipment(w, "weapon") && !is_equipment(w, "turret")) continue;
        const auto m = find_macro(fs, index, name);
        if (!m || !m->component || !m->component->exists) continue;
        ShipChoice c{id, name, "", w.attribute("name").value(), m->info.cls};
        if (kind == OwnKind::Module) {
            const auto known = kModules.find(c.cls);
            if (known == kModules.end() || for_ventures(name)) continue;
            c.size = known->second;
            const auto doc = read_index_file(fs, m->component->path);  // (a landmark is made of others' parts alone)
            if (!find_component(*doc, m->info.component).select_node("connections/connection/parts/part[not(@ref)]")) continue;
        } else {
            if (!kWeapons.contains(c.cls)) continue;
            const auto doc = read_index_file(fs, m->component->path);
            const auto comp = find_component(*doc, m->info.component);
            c.size = weapon_size(comp);
            if (c.size.empty() || comp.select_node("connections/connection[contains(@tags, 'spacesuit')]")) continue;
            if (!comp.select_node("connections/connection/parts/part")) continue;  // (a main gun that is part of its ship's hull)
            const auto macros = read_index_file(fs, m->match.path);
            for (auto x : macros->document_element().children("macro"))
                if (lower(x.attribute("name").value()) == lower(name)) c.bullet = x.child("properties").child("bullet").attribute("class").value();
        }
        out.push_back(std::move(c));
    }
    static const std::map<std::string, int> order = {{"s", 0}, {"m", 1}, {"l", 2}, {"xl", 3}};
    auto rank = [&](const ShipChoice& c) { return order.contains(c.size) ? order.at(c.size) : 0; };
    std::sort(out.begin(), out.end(), [&](auto& a, auto& b) { return std::tuple(a.cls, rank(a), a.ware) < std::tuple(b.cls, rank(b), b.ware); });
    return out;
}

// bridges, the rooms stations choose from (a room no group names is one a dock or a story holds by its macro) and the
// small ships with a pilot's seat
static std::vector<ShipChoice> cockpit_templates(const GameFs& fs, const AssetIndex& index) {
    std::vector<ShipChoice> out;
    auto add = [&](const std::string& ware, const std::string& name, std::string text) {
        const auto m = find_macro(fs, index, name);
        if (!m || !m->component || !m->component->exists) return;
        ShipChoice c{ware, m->info.name, "", std::move(text), m->info.cls};
        const auto doc = read_index_file(fs, m->component->path);
        const auto comp = find_component(*doc, m->info.component);
        if (c.cls == "cockpit") c.size = m->info.name.find("_xl_") != std::string::npos ? "xl" : "l";
        else if (c.cls == "room") c.size = "int";
        else if ((c.cls == "ship_s" || c.cls == "ship_m") && has_seat(comp)) c.size = c.cls.substr(5);
        else return;
        if (!comp.select_node("connections/connection/parts/part[not(@ref)]")) return;
        if (c.name.empty()) {
            const auto macros = read_index_file(fs, m->match.path);
            for (auto x : macros->document_element().children("macro"))
                if (lower(x.attribute("name").value()) == lower(name)) c.name = x.child("properties").child("identification").attribute("name").value();
        }
        out.push_back(std::move(c));
    };
    for (auto& e : index.macros.entries())
        if (!e.wildcard && e.exists && lower(e.name).starts_with("bridge_") && !is_own_ware(lower(e.name))) add(e.name, e.name, "");
    std::set<std::string> rooms;
    if (fs.find("libraries/roomgroups.xml")) {
        const auto groups = fs.merge_xml("libraries/roomgroups.xml");
        for (auto s : groups.doc->select_nodes("/groups/group/select"))
            if (const std::string room = s.node().attribute("macro").value(); !is_own_ware(room) && rooms.insert(room).second) add(room, room, "");
    }
    for (auto& s : ship_templates(fs, index, OwnKind::Ship))
        if ((s.size == "s" || s.size == "m") && !is_own_ware(s.ware)) add(s.ware, s.macro, s.name);
    static const std::map<std::string, int> order = {{"s", 0}, {"m", 1}, {"l", 2}, {"xl", 3}, {"int", 4}};
    std::sort(out.begin(), out.end(), [&](auto& a, auto& b) { return std::pair(order.at(a.size), a.ware) < std::pair(order.at(b.size), b.ware); });
    return out;
}

// the pads the ships have; own ones of this or another mod are none
static std::vector<ShipChoice> pad_templates(const GameFs& fs, const AssetIndex& index) {
    std::vector<ShipChoice> out;
    for (auto& p : load_pads(fs, index)) {
        if (p.own) continue;
        const bool m = std::any_of(p.bays.begin(), p.bays.end(), [](auto& b) { return has_tag(b.size, "dock_m"); });
        out.push_back({p.macro, p.macro, m ? "m" : "s", p.name, "dockarea"});
    }
    return out;
}

// what stands on a highway by the class of its object: the word its size and an own one's id have
static const std::map<std::string, const char*, std::less<>> kHighwayParts = {{"adsignobject", "highwaysign"}, {"highwayentrygate", "highwayentry"}, {"highwayexitgate", "highwayexit"}};

// the gates a map can have (gate_models), and what stands on highways; their names are the editor's words, since the game calls all gates alike
static std::vector<ShipChoice> gate_templates(const GameFs& fs, const AssetIndex& index) {
    std::vector<ShipChoice> out;
    for (auto& g : gate_models())
        if (const auto m = find_macro(fs, index, g.macro); m && m->component && m->component->exists) out.push_back({m->info.name, m->info.name, g.accelerator ? "accelerator" : "gate", g.label, m->info.cls});
    for (auto& h : highway_models())
        if (const auto m = find_macro(fs, index, h.macro); m && m->component && m->component->exists) out.push_back({m->info.name, m->info.name, kHighwayParts.at(m->info.cls), h.label, m->info.cls});
    return out;
}

std::string weapon_bullet(const GameFs& fs, const AssetIndex& index, std::string_view name, const ShipTemplate& like) {
    auto properties = [&](std::string macro, std::string* cls) {
        const auto wares = fs.merge_xml("libraries/wares.xml");
        for (auto w : wares.doc->document_element().children("ware"))
            if (lower(w.attribute("id").value()) == lower(macro)) macro = w.child("component").attribute("ref").value();
        const auto m = find_macro(fs, index, macro);
        if (!m) throw MessageError({L("There is no projectile %1."), {std::string(name)}});
        *cls = m->info.cls;
        if (m->info.cls == "bullet") return m->info.name;
        const auto doc = read_index_file(fs, m->match.path);
        for (auto x : doc->document_element().children("macro"))
            if (lower(x.attribute("name").value()) == lower(macro)) return std::string(x.child("properties").child("bullet").attribute("class").value());
        return std::string();
    };
    std::string cls, bullet = properties(std::string(name), &cls);
    if (bullet.empty()) throw MessageError({L("There is no projectile %1."), {std::string(name)}});
    // a launcher's "bullet" is a missile's tube and needs its ammunition and storage: the two do not mix
    const bool theirs = cls == "missilelauncher" || cls == "missileturret", ours = like.cls == "missilelauncher" || like.cls == "missileturret";
    if (cls != "bullet" && theirs != ours) throw MessageError({L("%1 and the template do not fire the same kind: one fires missiles, the other does not."), {std::string(name)}});
    return bullet;
}

OwnKind own_kind_of(const GameFs& fs, const AssetIndex& index, std::string_view name) {
    std::string macro(name);
    const auto wares = fs.merge_xml("libraries/wares.xml");
    if (auto w = wares.doc->document_element().find_child_by_attribute("ware", "id", macro.c_str())) macro = w.child("component").attribute("ref").value();
    const auto m = find_macro(fs, index, macro);
    if (!m || m->info.cls.starts_with("ship_")) return OwnKind::Ship;
    if (m->info.cls == "cockpit" || m->info.cls == "room") return OwnKind::Cockpit;
    if (m->info.cls == "gate" || kHighwayParts.contains(m->info.cls)) return OwnKind::Gate;
    if (m->info.cls == "dockarea" && !wares.doc->document_element().find_child([&](pugi::xml_node w) { return lower(w.child("component").attribute("ref").value()) == lower(macro); })) return OwnKind::Pad;
    return kWeapons.contains(m->info.cls) || m->info.cls == "bomblauncher" || m->info.cls == "mine" ? OwnKind::Weapon : OwnKind::Module;
}

std::string own_ware_id(const ShipTemplate& like, std::string_view id) {
    if (like.kind == OwnKind::Cockpit) return (like.cls == "cockpit" ? "bridge_own_" : like.cls == "room" ? "room_own_" : "cockpit_own_") + like.size + "_" + std::string(id);
    if (like.kind == OwnKind::Gate) return like.size + "_own_" + std::string(id);
    const char* what = like.kind == OwnKind::Pad ? "pad" : like.kind == OwnKind::Ship ? "ship" : like.kind == OwnKind::Module ? "module" : like.cls.ends_with("turret") ? "turret" : "weapon";
    return std::string(what) + "_own_" + like.size + "_" + std::string(id);
}
bool is_own_ware(std::string_view ware) {
    for (auto p : {"ship_own_", "module_own_", "weapon_own_", "turret_own_", "bridge_own_", "cockpit_own_", "room_own_", "pad_own_", "gate_own_", "accelerator_own_", "highwaysign_own_", "highwayentry_own_", "highwayexit_own_"})
        if (ware.starts_with(p)) return true;
    return false;
}

std::vector<ShipChoice> ship_templates(const GameFs& fs, const AssetIndex& index, OwnKind kind) {
    if (kind == OwnKind::Cockpit) return cockpit_templates(fs, index);
    if (kind == OwnKind::Pad) return pad_templates(fs, index);
    if (kind == OwnKind::Gate) return gate_templates(fs, index);
    if (kind != OwnKind::Ship) return other_templates(fs, index, kind);
    std::vector<ShipChoice> out;
    const auto wares = fs.merge_xml("libraries/wares.xml");
    for (auto w : wares.doc->document_element().children("ware")) {
        if (!has_tag(w.attribute("tags").value(), "ship")) continue;
        const std::string macro = w.child("component").attribute("ref").value();
        if (macro.empty()) continue;
        const auto m = index.macros.resolve(macro);
        if (!m || !m->exists) continue;
        std::string size;
        for (const char* s : {"size_xl", "size_l", "size_m", "size_s"})
            if (m->path.find(std::string(s) + "/") != std::string::npos) size = s + 5;
        if (size.empty()) continue;
        out.push_back({w.attribute("id").value(), macro, size, w.attribute("name").value()});
    }
    static const std::map<std::string, int> order = {{"s", 0}, {"m", 1}, {"l", 2}, {"xl", 3}};
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return std::pair(order.at(a.size), a.ware) < std::pair(order.at(b.size), b.ware); });
    return out;
}

ShipTemplate read_ship_template(const GameFs& fs, const AssetIndex& index, std::string_view name, OwnKind kind,
                                const std::map<std::string, std::string>& made_from) {
    ShipTemplate t;
    t.kind = kind;
    const std::string macro = macro_of_ware(fs, name, &t.ware);
    std::string why;
    const auto m = find_macro(fs, index, macro, &why);
    const bool ship = kind == OwnKind::Ship, module = kind == OwnKind::Module, weapon = kind == OwnKind::Weapon, inside = kind == OwnKind::Cockpit, pad = kind == OwnKind::Pad, gate = kind == OwnKind::Gate;
    if (!m) throw MessageError({gate ? L("There is no gate %1.") : pad ? L("There is no landing pad %1.") : ship ? L("There is no ship %1.") : module ? L("There is no station module %1.") : weapon ? L("There is no weapon %1.") : L("There is no bridge, cockpit or room %1."), {std::string(name)}});
    t.macro = m->info.name;
    t.cls = m->info.cls;
    if (pad && t.cls != "dockarea") throw MessageError({L("%1 is no landing pad."), {std::string(name)}});
    const auto on_highway = kHighwayParts.find(t.cls);
    if (gate && t.cls != "gate" && on_highway == kHighwayParts.end()) throw MessageError({L("%1 is no gate."), {std::string(name)}});
    if (ship && !t.cls.starts_with("ship_")) throw MessageError({L("%1 is no ship."), {std::string(name)}});
    if (module && (!kModules.contains(t.cls) || for_ventures(t.macro))) {
        if (t.cls == "ventureplatform" || for_ventures(t.macro)) throw MessageError({L("%1 cannot be a template: it is made for the game's online ventures."), {std::string(name)}});
        throw MessageError({L("%1 is no station module."), {std::string(name)}});
    }
    if (weapon && !kWeapons.contains(t.cls)) throw MessageError({L("%1 is no weapon or turret a model can replace."), {std::string(name)}});
    const bool small = t.cls == "ship_s" || t.cls == "ship_m";
    if (inside && t.cls != "cockpit" && t.cls != "room" && !small) throw MessageError({L("%1 is no bridge, no room and no small ship with a cockpit."), {std::string(name)}});
    t.size = ship || (inside && small) ? t.cls.substr(5) : module ? kModules.find(t.cls)->second : t.cls == "room" ? "int" : inside ? (lower(t.macro).find("_xl_") != std::string::npos ? "xl" : "l") : "";
    t.component = m->info.component;
    t.around = inside || pad || gate || (module && kAround.contains(t.cls));
    if (gate && on_highway != kHighwayParts.end()) t.size = on_highway->second;
    else if (gate) {
        const auto macros = read_index_file(fs, m->match.path);
        for (auto x : macros->document_element().children("macro"))
            if (lower(x.attribute("name").value()) == lower(t.macro)) t.size = x.child("properties").child("gate").attribute("accelerator").as_bool() ? "accelerator" : "gate";
    }
    if ((pad || gate || (inside && !small)) && t.ware.empty()) t.ware = t.macro;  // (what the notes and lists call it by)
    if (!m->component || !m->component->exists) throw MessageError({ship ? L("The ship %1 has no model.") : L("%1 has no model."), {std::string(name)}});
    t.component_file = m->component->path;
    if (const auto it = made_from.find(t.component); it != made_from.end())
        if (const auto c = index.components.resolve(it->second); c && c->exists) t.component = it->second, t.component_file = c->path;
    if (ship) {
        t.folder = "assets/units/size_" + t.size;
    } else {
        t.folder = t.component_file.substr(0, t.component_file.rfind('/'));
        if (t.folder.starts_with("extensions/")) t.folder = t.folder.substr(std::min(t.folder.size(), t.folder.find('/', 11) + 1));
    }

    // the hull: visible own parts of the component, not those of other components (chairs, thrusters, airlocks), no light
    const Model model = load_model(fs, index, made_from.empty() ? t.macro : t.component);
    const auto effects = effect_materials(fs);
    const auto doc = fs.merge_xml(t.component_file);
    const auto comp = find_component(*doc.doc, t.component);
    t.has_cockpit = ship && small && has_seat(comp);
    if (inside && small && !has_seat(comp)) throw MessageError({L("%1 has no cockpit of its own."), {std::string(name)}});
    if (t.around || t.has_cockpit) {
        std::set<std::string> moved;
        for (auto& track : weapon_animations(fs, model))
            if (std::any_of(track.keys.begin(), track.keys.end(), [](auto& k) { return k.size() > 1; })) moved.insert(track.part);
        t.shell = shell_parts(comp, model, effects, t.cls, moved);
    }
    if (t.around && module) {  // (what an own floor has to join)
        ModelOptions with;
        with.collision = with.connected = true, with.loadout = "none";
        t.walk = walk_pieces(load_model(fs, index, t.macro, with));
        t.walk_rules = walk_rules(fs);
    }
    std::set<std::string> stays;  // of an `around` template: not replaced
    for (auto& p : t.shell)
        if (p.fate == ShellFate::Keep) stays.insert(p.name);
    // a weapon as it stands when it is ready to fire: turrets rest folded in (docs/MODELS.md). Some turrets are made of
    // another component's parts (the Split ones), which count as their own
    std::map<std::string, Transform> pose;
    if (weapon) {
        t.animations = weapon_animations(fs, model);
        pose = weapon_pose(model, t.animations);
    }
    std::set<std::string> seen;  // a ship's own parts that are drawn
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const auto& p = model.parts[i];
        // (the room a pier marks for the ships at its arms: written again with it, as the box it is)
        if (t.cls == "pier" && p.slot.empty() && p.ref.empty() && p.invisible && p.name.starts_with("bounding_box") && !model.meshes[i].indices.empty())
            t.boxes.push_back({p.name, bounds(model.meshes[i])});
        if (!p.slot.empty() || (!weapon && !p.ref.empty()) || p.invisible || model.meshes[i].indices.empty() || is_effect(model.meshes[i], effects)) continue;
        if (t.around && stays.contains(p.name)) continue;
        seen.insert(p.name);
        Mesh solid = model.meshes[i];
        std::vector<std::uint32_t> keep;
        for (auto& g : solid.groups)
            if (!is_effect(g, effects)) keep.insert(keep.end(), solid.indices.begin() + g.first, solid.indices.begin() + g.first + g.count);
        if (!solid.groups.empty()) solid.indices = keep;
        append(t.hull, solid, weapon ? pose.at(p.name) * p.pivot : p.world);
    }
    t.bounds = bounds(t.hull);
    if (pad) {
        ModelOptions with;
        with.connected = true, with.loadout = "none";
        const Model all = load_model(fs, index, t.macro, with);
        for (std::size_t i = 0; i < all.parts.size(); ++i) {
            if (all.parts[i].invisible || is_effect(all.meshes[i], effects)) continue;
            const Mesh& part = all.meshes[i];
            t.whole_triangles += part.indices.size() / 3;
            for (std::size_t v = 0; v < part.vertex_count(); ++v) {
                const auto w = all.parts[i].world.apply({part.positions[v * 3], part.positions[v * 3 + 1], part.positions[v * 3 + 2]});
                t.whole.add(w.data());
            }
        }
        if (t.bounds.empty) t.bounds = t.whole;  // (many draw nothing but their platforms)
        read_pad_bays(fs, index, comp, t);
        if (t.bays.empty()) throw MessageError({L("%1 is no landing pad."), {std::string(name)}});
        const bool m_size = std::any_of(t.bays.begin(), t.bays.end(), [](auto& b) { return b.sizes.contains("dock_m"); });
        t.size = m_size ? "m" : "s";
    }
    if (t.bounds.empty && !pad) throw MessageError({ship ? L("The ship %1 has no hull to replace.") : L("%1 has no hull to replace."), {std::string(name)}});

    // the points: every connection with a place, placed through its parents
    std::map<std::string, Transform> part_world;
    for (auto& p : model.parts)
        if (p.slot.empty()) part_world[p.name] = weapon ? pose.at(p.name) : p.world * p.pivot.inverse();
    if (weapon) {
        t.size = weapon_size(comp);
        if (t.size.empty() || comp.select_node("connections/connection[contains(@tags, 'spacesuit')]"))
            throw MessageError({L("%1 is no weapon or turret a model can replace."), {std::string(name)}});
        t.parts = weapon_parts(comp, model, pose);
        const auto macros = read_index_file(fs, m->match.path);
        for (auto x : macros->document_element().children("macro"))
            if (lower(x.attribute("name").value()) == lower(t.macro)) t.bullet = x.child("properties").child("bullet").attribute("class").value();
    }
    t.points_stay = t.cls == "pier" || t.around;
    for (auto c : comp.child("connections").children("connection")) {
        const std::string tags = c.attribute("tags").value();
        // (the component's own places: where it is, what it holds, the space it flies in)
        if (!c.child("offset") || c.child("parts") || has_tag(tags, "part") || has_tag(tags, "position") || has_tag(tags, "contents") ||
            (has_tag(tags, "ship") && has_tag(tags, t.cls)))
            continue;
        if (!ship && (std::string_view(c.attribute("name").value()) == "space" || has_tag(tags, "component") || has_tag(tags, "deprecated"))) continue;  // (what it hangs on a ship by)
        // (a pier's landing places lie at its arms, which stay)
        if (t.points_stay && (has_tag(tags, "dockingbay") || has_tag(tags, "exclusionzone"))) continue;
        // (all of an `around` template's stay: shown is only where the next module joins)
        if (t.around && (!module || !has_tag(tags, "snap"))) continue;
        ShipPoint pt;
        pt.name = c.attribute("name").value();
        pt.tags = tags;
        pt.group = c.attribute("group").value();
        pt.kind = kind_of(pt.name, tags, kind);
        const std::string parent = c.attribute("parent").value();
        const auto pw = part_world.find(parent);
        pt.place = parent.empty() || pw == part_world.end() ? read_offset(c) : pw->second * read_offset(c);
        t.points.push_back(std::move(pt));
    }
    if (ship) {
        t.animations = weapon_animations(fs, model);
        t.parts = moving_parts(comp, weapon_pose(model, t.animations, rest_pose), t.animations, seen);
    }
    for (std::size_t i = 1; i < t.parts.size(); ++i) {  // (the still part turns about nothing)
        ShipPoint pt;
        pt.name = "part:" + t.parts[i].name;
        pt.tags = to_string(t.parts[i].role);
        pt.kind = ShipPointKind::Joint;
        pt.place = t.parts[i].place;
        t.points.push_back(std::move(pt));
    }
    if (t.around || t.has_cockpit) t.zones = shell_zones(fs, index, comp, t.macro, t);
    std::size_t trail = 0;
    for (auto layer : t.around ? pugi::xml_node().children("layer") : comp.child("layers").children("layer"))
        for (auto e : layer.child("trailemitters").children("emitter")) {
            ShipPoint pt;
            pt.name = std::format("trail:{}", trail++);
            pt.tags = e.attribute("type").value();
            pt.kind = ShipPointKind::Exhaust;
            pt.place = read_offset(e);
            t.points.push_back(std::move(pt));
        }
    // partners on the other side: the same kind at the mirrored place (within 1 % of the ship's length: modellers do not
    // place them to the millimetre, the Argon fighter's engines are 6 cm apart)
    const float tolerance = std::max(0.05f, 0.01f * extent(t.bounds, t));
    for (auto& a : t.points)
        for (auto& b : t.points)
            if (&a != &b && a.kind == b.kind && a.kind != ShipPointKind::Joint && b.partner.empty() && a.partner.empty() && std::abs(a.place.pos[0]) > tolerance &&
                std::abs(a.place.pos[0] + b.place.pos[0]) < tolerance && std::abs(a.place.pos[1] - b.place.pos[1]) < tolerance &&
                std::abs(a.place.pos[2] - b.place.pos[2]) < tolerance) {
                a.partner = b.name, b.partner = a.name;
                a.mirrored = b.mirrored = true;
            }
    return t;
}

ShipFit fit_ship(const GltfFile& model, const ShipTemplate& like, const ShipImportOptions& o) {
    auto unit = [](Axis a) -> V3 {
        switch (a) {
        case Axis::PlusX: return {1, 0, 0};
        case Axis::MinusX: return {-1, 0, 0};
        case Axis::PlusY: return {0, 1, 0};
        case Axis::MinusY: return {0, -1, 0};
        case Axis::PlusZ: return {0, 0, 1};
        default: return {0, 0, -1};
        }
    };
    const V3 F = unit(o.forward), U = unit(o.up);
    if (o.invisible && like.kind == OwnKind::Pad) {  // (no model: only where ships land)
        ShipFit none;
        settle_pad(none, like, o);
        none.bounds = like.whole;
        none.only_floors = true;
        return none;
    }
    if (std::abs(dot(F, U)) > 0.5f) throw MessageError({L("Front and top of the model cannot lie on one axis."), {}});
    // the ship's right in the file's right-handed space; game = (right, up, front) is a mirror, which is exactly the
    // change to the game's left-handed space, so the triangles keep their order (docs/SHIPS.md, "Axes")
    const V3 R = cross(F, U);

    ShipFit fit;
    fit.notes = model.notes;
    const bool one_piece = o.cockpit && like.has_cockpit, moves = like.kind == OwnKind::Ship && !one_piece;
    const auto moving = moves ? read_own_motions(model, o) : OwnMotions{};
    const auto global = moves ? moving.global : gltf_global(model);
    if (one_piece && (!o.clips.empty() || !o.poses.empty())) fit.checks.push_back({L("With the template's cockpit the hull is one piece: no part of your own can move."), {}});
    fit.clips = moving.clips;
    for (auto& m : moving.checks) fit.checks.push_back(m);
    // the pieces: which part each node with a mesh belongs to. (With the template's cockpit the hull is a component of its own, in one part)
    std::vector<std::string> part_of(model.nodes.size());
    if ((!like.parts.empty() && !one_piece) || moves) {
        fit.parts = like.parts;
        if (fit.parts.empty()) fit.parts.push_back(WeaponPart{"part_main"});  // (a ship nothing of which moves so far)
        std::vector<char> by_name(model.nodes.size(), 0);
        bool any = false;
        for (std::size_t n = 0; n < model.nodes.size(); ++n) {
            if (model.nodes[n].mesh < 0) continue;
            if (moves && moving.part_at[n] >= 0) {
                part_of[n] = moving.parts[static_cast<std::size_t>(moving.part_at[n])].name;
                continue;
            }
            if (auto it = o.pieces.find(model.nodes[n].name); it != o.pieces.end()) part_of[n] = weapon_part_named(like.parts, it->second);
            int up = static_cast<int>(n);
            for (int depth = 0; part_of[n].empty() && up >= 0 && depth < 256; ++depth, up = model.nodes[static_cast<std::size_t>(up)].parent) {
                if (moves && moving.part_at[static_cast<std::size_t>(up)] >= 0) {
                    part_of[n] = moving.parts[static_cast<std::size_t>(moving.part_at[static_cast<std::size_t>(up)])].name;
                    break;
                }
                part_of[n] = weapon_part_named(like.parts, model.nodes[static_cast<std::size_t>(up)].name);
                by_name[n] = !part_of[n].empty();
            }
            any |= by_name[n] != 0;
        }
        // no piece is named like a part: the whole model moves as one, a turret's only sideways (its base is part of it)
        const auto wanted = like.cls.ends_with("turret") ? WeaponPart::Role::Turns : WeaponPart::Role::Tilts;
        std::string rest = fit.parts[0].name;
        if (!any && like.kind == OwnKind::Weapon)
            for (auto& p : like.parts)
                if (p.role == wanted) rest = p.name;
        std::map<std::string, std::size_t> listed;
        for (std::size_t n = 0; n < model.nodes.size(); ++n) {
            if (model.nodes[n].mesh < 0 || model.nodes[n].mesh >= static_cast<int>(model.meshes.size())) continue;
            if (part_of[n].empty()) part_of[n] = rest;
            auto [it, fresh] = listed.try_emplace(model.nodes[n].name, fit.pieces.size());
            if (fresh) fit.pieces.push_back({model.nodes[n].name, part_of[n]});
            for (auto& p : model.meshes[static_cast<std::size_t>(model.nodes[n].mesh)].primitives) fit.pieces[it->second].triangles += p.indices.size() / 3;
        }
    }
    if (like.around && like.kind == OwnKind::Module) {  // which pieces are floors, and where people stand
        std::map<std::string, std::size_t> listed;
        fit.only_floors = true;
        for (std::size_t n = 0; n < model.nodes.size(); ++n) {
            const auto& node = model.nodes[n];
            if (below_reference(model, n)) continue;
            if (node.mesh < 0) {
                const auto name = lower(node.name);
                if (!name.starts_with("npc_stand") && !name.starts_with("npc_sit")) continue;
                const auto& g = global[n];
                const auto turned = [&](const V3& v) { return V3{g[0] * v[0] + g[4] * v[1] + g[8] * v[2], g[1] * v[0] + g[5] * v[1] + g[9] * v[2], g[2] * v[0] + g[6] * v[1] + g[10] * v[2]}; };
                const V3 d = turned(F);  // (an empty that is not turned looks where the model does)
                const float yaw = std::atan2(dot(d, R), dot(d, F));
                fit.people.push_back({node.name, name.starts_with("npc_sit"), {{dot({g[12], g[13], g[14]}, R), dot({g[12], g[13], g[14]}, U), dot({g[12], g[13], g[14]}, F)},
                                                                               {0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}}});
                continue;
            }
            if (node.mesh >= static_cast<int>(model.meshes.size())) continue;
            if (auto it = o.pieces.find(node.name); it != o.pieces.end() && (it->second == kFloorPart || it->second == kHullPart)) part_of[n] = it->second;
            int up = static_cast<int>(n);
            for (int depth = 0; part_of[n].empty() && up >= 0 && depth < 256; ++depth, up = model.nodes[static_cast<std::size_t>(up)].parent)
                if (floor_name(model.nodes[static_cast<std::size_t>(up)].name)) part_of[n] = kFloorPart;
            if (part_of[n].empty()) part_of[n] = kHullPart;
            auto [it, fresh] = listed.try_emplace(node.name, fit.pieces.size());
            if (fresh) fit.pieces.push_back({node.name, part_of[n]});
            std::size_t triangles = 0;
            for (auto& p : model.meshes[static_cast<std::size_t>(node.mesh)].primitives) triangles += p.indices.size() / 3;
            fit.pieces[it->second].triangles += triangles;
            if (triangles && part_of[n] != kFloorPart) fit.only_floors = false;
        }
        // a floor alone is made for the template's own dock: size and place are the file's
        if (fit.only_floors) fit.on_template = true;
    }
    std::map<std::pair<std::string, int>, std::size_t> group_of;  // part, material -> hull group
    std::vector<std::vector<std::uint32_t>> group_indices;
    for (std::size_t n = 0; n < model.nodes.size(); ++n) {
        if (model.nodes[n].mesh < 0 || model.nodes[n].mesh >= static_cast<int>(model.meshes.size())) continue;
        if (like.around && below_reference(model, n)) {
            fit.on_template = true;
            continue;
        }
        const auto& g = global[n];
        // normals: the inverse transpose of the upper 3 x 3
        const float a = g[0], b = g[4], c = g[8], d = g[1], e = g[5], f = g[9], h = g[2], i = g[6], k = g[10];
        const std::array<float, 9> cof = {e * k - f * i, -(d * k - f * h), d * i - e * h, -(b * k - c * i), a * k - c * h,
                                          -(a * i - b * h), b * f - c * e, -(a * f - c * d), a * e - b * d};
        const bool flip = (a * cof[0] + b * cof[1] + c * cof[2]) < 0;  // a mirrored node turns its triangles inside out
        for (auto& p : model.meshes[static_cast<std::size_t>(model.nodes[n].mesh)].primitives) {
            const auto base = static_cast<std::uint32_t>(fit.hull.vertex_count());
            for (std::size_t v = 0; v < p.vertex_count(); ++v) {
                const float x = p.positions[v * 3], y = p.positions[v * 3 + 1], z = p.positions[v * 3 + 2];
                const V3 w = {g[0] * x + g[4] * y + g[8] * z + g[12], g[1] * x + g[5] * y + g[9] * z + g[13], g[2] * x + g[6] * y + g[10] * z + g[14]};
                fit.hull.positions.insert(fit.hull.positions.end(), {dot(w, R), dot(w, U), dot(w, F)});
                if (p.normals.size() == p.positions.size()) {
                    const float nx = p.normals[v * 3], ny = p.normals[v * 3 + 1], nz = p.normals[v * 3 + 2];
                    V3 nn = {cof[0] * nx + cof[1] * ny + cof[2] * nz, cof[3] * nx + cof[4] * ny + cof[5] * nz, cof[6] * nx + cof[7] * ny + cof[8] * nz};
                    const float l = length(nn);
                    if (l > 1e-12f) nn = mul(nn, (flip ? -1 : 1) / l);
                    fit.hull.normals.insert(fit.hull.normals.end(), {dot(nn, R), dot(nn, U), dot(nn, F)});
                }
                if (p.uvs.size() == p.vertex_count() * 2) fit.hull.uvs.insert(fit.hull.uvs.end(), {p.uvs[v * 2], p.uvs[v * 2 + 1]});
            }
            // a model of X4 brings the tint and the places for paint in its points; beside it others are white without paint
            if (p.masks.size() == p.vertex_count() * 4 && p.colors.size() == p.masks.size()) {
                fit.hull.colors.resize(std::size_t(base) * 4, 255), fit.hull.masks.resize(std::size_t(base) * 4, 0);
                fit.hull.colors.insert(fit.hull.colors.end(), p.colors.begin(), p.colors.end());
                fit.hull.masks.insert(fit.hull.masks.end(), p.masks.begin(), p.masks.end());
            } else if (!fit.hull.colors.empty()) {
                fit.hull.colors.resize(fit.hull.vertex_count() * 4, 255), fit.hull.masks.resize(fit.hull.vertex_count() * 4, 0);
            }
            // a primitive without normals or texture coordinates leaves the hull's lists ragged: filled below
            if (fit.hull.normals.size() != fit.hull.positions.size()) fit.hull.normals.resize(fit.hull.positions.size(), 0);
            if (fit.hull.uvs.size() != fit.hull.vertex_count() * 2) fit.hull.uvs.resize(fit.hull.vertex_count() * 2, 0);
            auto [it, fresh] = group_of.try_emplace({part_of[n], p.material}, group_indices.size());
            if (fresh) group_indices.emplace_back(), fit.group_material.push_back(p.material), fit.group_part.push_back(part_of[n]);
            auto& out = group_indices[it->second];
            for (std::size_t t = 0; t + 2 < p.indices.size(); t += 3) {
                const std::uint32_t q[3] = {base + p.indices[t], base + p.indices[t + 1], base + p.indices[t + 2]};
                if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) continue;
                if (flip) out.insert(out.end(), {q[0], q[2], q[1]});
                else out.insert(out.end(), {q[0], q[1], q[2]});
            }
        }
    }
    for (std::size_t gi = 0; gi < group_indices.size(); ++gi) {
        const auto first = static_cast<std::uint32_t>(fit.hull.indices.size());
        fit.hull.indices.insert(fit.hull.indices.end(), group_indices[gi].begin(), group_indices[gi].end());
        const int m = fit.group_material[gi];
        fit.hull.groups.push_back({m >= 0 && m < static_cast<int>(model.materials.size()) ? model.materials[static_cast<std::size_t>(m)].name : "", first,
                                   static_cast<std::uint32_t>(group_indices[gi].size())});
    }
    fit.triangles = fit.hull.indices.size() / 3;
    if (!fit.triangles) throw MessageError({L("The model has no triangles."), {}});

    // normals the file did not have: the faces' own, averaged where corners share a place
    {
        std::vector<char> missing(fit.hull.vertex_count(), 0);
        for (std::size_t v = 0; v < missing.size(); ++v)
            missing[v] = fit.hull.normals[v * 3] == 0 && fit.hull.normals[v * 3 + 1] == 0 && fit.hull.normals[v * 3 + 2] == 0;
        std::map<std::array<float, 3>, V3> sum;
        for (std::size_t t = 0; t + 2 < fit.hull.indices.size(); t += 3) {
            auto P = [&](int k) { const float* q = &fit.hull.positions[fit.hull.indices[t + static_cast<std::size_t>(k)] * 3]; return V3{q[0], q[1], q[2]}; };
            // the corners keep the file's order while the model is mirrored into the game's left-handed space: there the
            // outside is (c - a) x (b - a)
            const V3 nrm = cross(sub(P(2), P(0)), sub(P(1), P(0)));
            for (int k = 0; k < 3; ++k)
                if (missing[fit.hull.indices[t + static_cast<std::size_t>(k)]]) sum[P(k)] = add(sum[P(k)], nrm);
        }
        for (std::size_t v = 0; v < missing.size(); ++v) {
            if (!missing[v]) continue;
            V3 n = sum[{fit.hull.positions[v * 3], fit.hull.positions[v * 3 + 1], fit.hull.positions[v * 3 + 2]}];
            const float l = length(n);
            n = l > 0 ? mul(n, 1 / l) : V3{0, 1, 0};
            std::copy(n.begin(), n.end(), fit.hull.normals.begin() + static_cast<std::ptrdiff_t>(v * 3));
        }
    }

    // size and place
    Bounds b = bounds(fit.hull);
    const bool bare = bare_pad(like, o);
    const Bounds& lb = bare ? like.whole : like.bounds;
    if (like.kind == OwnKind::Pad && lb.empty) fit.on_template = true;  // (built like a pad nobody sees: nothing to be as large as)
    const float length_file = std::max(extent(b, like), 1e-6f), length_like = extent(lb, like);
    fit.scale = (o.fit && !fit.on_template ? length_like / length_file : 1.0f) * std::clamp(o.scale, 0.001f, 1000.0f);
    V3 move{};
    const V3 mid = {(b.min[0] + b.max[0]) / 2, (b.min[1] + b.max[1]) / 2, (b.min[2] + b.max[2]) / 2};
    V3 like_mid = {(lb.min[0] + lb.max[0]) / 2, (lb.min[1] + lb.max[1]) / 2, (lb.min[2] + lb.max[2]) / 2};
    for (auto& z : like.zones)  // (an accelerator reaches kilometres to one side of where ships vanish: a ring belongs round that)
        if (z.kind == ShellZone::Kind::Opening && goes_round(lb, z)) like_mid = z.place.pos;
    if (o.centre && !fit.on_template) move = sub(like_mid, mul(mid, fit.scale));
    // (the ground of a pad's own platform where the template's lies: that is what is set down on a ship's hull)
    if (o.centre && !fit.on_template && bare)
        if (const auto ground = pad_ground(fit.hull, like, fit.scale, move)) move[1] += like.points[0].place.pos[1] - *ground;
    if (o.centre && like.cls.ends_with("turret")) {
        move[1] = like.bounds.min[1] - b.min[1] * fit.scale;  // (it stands on the hull)
        // a turret of several pieces stands with its foot, not with the middle of foot and barrel, where the template turns
        for (auto role : {WeaponPart::Role::Still, WeaponPart::Role::Turns}) {
            Bounds foot;
            for (std::size_t g = 0; g < fit.hull.groups.size(); ++g) {
                const auto part = std::find_if(like.parts.begin(), like.parts.end(), [&](auto& p) { return p.name == fit.group_part[g]; });
                if (part == like.parts.end() || part->role != role) continue;
                for (std::uint32_t k = 0; k < fit.hull.groups[g].count; ++k) foot.add(&fit.hull.positions[fit.hull.indices[fit.hull.groups[g].first + k] * 3]);
            }
            const auto turns = std::find_if(like.parts.begin(), like.parts.end(), [](auto& p) { return p.role == WeaponPart::Role::Turns; });
            const bool several = std::any_of(fit.group_part.begin(), fit.group_part.end(), [&](auto& p) { return p != fit.group_part.front(); });
            if (foot.empty || turns == like.parts.end() || !several) continue;
            for (std::size_t k : {0u, 2u}) move[k] = turns->place.pos[k] - (foot.min[k] + foot.max[k]) / 2 * fit.scale;
            break;
        }
    }
    move = add(move, o.offset);
    fit.move = move;
    for (std::size_t v = 0; v < fit.hull.vertex_count(); ++v)
        for (int k = 0; k < 3; ++k) fit.hull.positions[v * 3 + static_cast<std::size_t>(k)] = fit.hull.positions[v * 3 + static_cast<std::size_t>(k)] * fit.scale + move[static_cast<std::size_t>(k)];
    fit.bounds = bounds(fit.hull);
    for (auto& p : fit.people) p.place.pos = add(mul(p.place.pos, fit.scale), move);

    // the points: the template's share of its hull's box, those on the skin moved onto the new skin
    const Surface skin(fit.hull), like_skin(like.hull);
    if (bare) settle_pad(fit, like, o);
    for (auto p : bare ? std::vector<ShipPoint>() : like.points) {
        V3 q{};
        for (int k = 0; k < 3; ++k) {
            const auto K = static_cast<std::size_t>(k);
            const float span = lb.max[K] - lb.min[K];
            const float share = span > 1e-4f ? (p.place.pos[K] - lb.min[K]) / span : 0.5f;
            q[K] = fit.bounds.min[K] + share * (fit.bounds.max[K] - fit.bounds.min[K]);
        }
        const float grown = length_like > 0 ? extent(fit.bounds, like) / length_like : 1.0f;
        if (like.points_stay) {
            q = p.place.pos;
        } else if (p.kind == ShipPointKind::Snap) {
            // the other module joins where this one ends: out along the point's own direction (+z) to the last face, so
            // that it keeps its line; as far behind or before it as the template has it
            const V3 out = p.place.rotate({0, 0, 1});
            const auto theirs = last_hit(like.hull, p.place.pos, out), ours = last_hit(fit.hull, q, out);
            if (ours) q = add(q, mul(out, *ours - (theirs ? *theirs * grown : 0.0f)));
            else if (theirs) fit.checks.push_back({L("The connection point %1 does not meet the model: the next module would hang beside it. Move it to where the model ends."), {p.name}});
        } else if (on_skin(p, like.kind)) {
            // onto the new skin; a point the template had off its skin (exhausts behind it, a docking point below) keeps
            // that distance, grown with the ship
            const V3 off = sub(p.place.pos, like_skin.nearest(p.place.pos));
            q = add(skin.nearest(q), mul(off, grown));
        }
        p.place.pos = q;
        if (auto it = o.points.find(p.name); it != o.points.end() && !like.around) {
            const auto turned = p.place.rot;
            p.place = it->second;
            // a place without a direction of its own keeps the template's: which way a turret stands and where the next
            // module joins (0 0 0 -1 is the same as none, and means it)
            if (p.place.rot == std::array<float, 4>{0, 0, 0, 1}) p.place.rot = turned;
        }
        if (p.kind == ShipPointKind::Joint)
            for (auto& part : fit.parts)
                if ("part:" + part.name == p.name) part.place = p.place;
        fit.points.push_back(std::move(p));
    }
    if (one_piece) {  // the ladder stays the template's, so where people stand at it goes with the cockpit; its foot stands on the ground
        const auto point = [](std::vector<ShipPoint>& of, ShipPointKind k) { return std::find_if(of.begin(), of.end(), [&](auto& p) { return p.kind == k; }); };
        auto theirs = like.points;
        const auto was = point(theirs, ShipPointKind::Cockpit), now = point(fit.points, ShipPointKind::Cockpit);
        const auto ground = std::find_if(fit.points.begin(), fit.points.end(), [](auto& p) { return p.name == "con_dockpos"; });
        if (was != theirs.end() && now != fit.points.end())
            for (auto& p : fit.points) {
                if (!on_ladder(p.tags) || o.points.contains(p.name)) continue;
                for (auto& q : theirs)
                    if (q.name == p.name) p.place.pos = add(q.place.pos, sub(now->place.pos, was->place.pos));
                if (p.tags.find("ladder_bottom") != std::string::npos && ground != fit.points.end()) p.place.pos[1] = ground->place.pos[1];
            }
    }
    if (moves && !moving.parts.empty()) {
        place_own_motions(moving, model, o, fit);
        // a point whose empty hangs below a moving object goes along with it: guns on a wing
        for (auto& p : fit.points)
            for (std::size_t n = 0; n < model.nodes.size() && p.on.empty(); ++n)
                if (model.nodes[n].mesh < 0 && model.nodes[n].name == p.name)
                    for (int up = model.nodes[n].parent; up >= 0 && p.on.empty(); up = model.nodes[static_cast<std::size_t>(up)].parent)
                        if (moving.part_at[static_cast<std::size_t>(up)] >= 0) p.on = moving.parts[static_cast<std::size_t>(moving.part_at[static_cast<std::size_t>(up)])].name;
    }
    if (like.kind == OwnKind::Ship) {  // (joints of parts the model does not have say nothing)
        const auto kept = fit.parts.empty() ? std::vector<WeaponPart>() : kept_moving_parts(fit);
        std::erase_if(fit.points, [&](auto& p) { return p.kind == ShipPointKind::Joint && std::none_of(kept.begin(), kept.end(), [&](auto& k) { return "part:" + k.name == p.name; }); });
        if (!fit.parts.empty() && std::find(fit.group_part.begin(), fit.group_part.end(), fit.parts[0].name) == fit.group_part.end())
            fit.checks.push_back({L("Every piece of the model is a moving part: one at least has to be the hull."), {}});
    }

    // checks in words
    const bool engine = std::any_of(fit.points.begin(), fit.points.end(), [](auto& p) { return p.kind == ShipPointKind::Engine; });
    if (!engine && like.kind == OwnKind::Ship) fit.checks.push_back({L("There is no engine point: the ship could not fly."), {}});
    if (like.kind == OwnKind::Module && std::none_of(fit.points.begin(), fit.points.end(), [](auto& p) { return p.kind == ShipPointKind::Snap; }))
        fit.checks.push_back({L("The template has no connection point: no other module could be joined to this one."), {}});
    if (like.kind == OwnKind::Weapon && like.cls.ends_with("turret")) {
        const bool gun = std::any_of(fit.pieces.begin(), fit.pieces.end(), [&](auto& p) {
            return std::any_of(fit.parts.begin(), fit.parts.end(), [&](auto& w) { return w.name == p.part && (w.role == WeaponPart::Role::Tilts || w.role == WeaponPart::Role::Recoils); });
        });
        if (!gun) fit.checks.push_back({L("No piece of the model is the gun: it would turn to its target, but not tilt up and down. Choose a part for each piece, or name the pieces in your 3D program like the parts."), {}});
    }
    const double own = signed_volume(fit.hull), theirs = signed_volume(like.hull);
    // (a yard's skin is no closed body, so its volume says nothing: the model's own sign does, the game's bodies have a negative one)
    const double body = (fit.bounds.max[0] - fit.bounds.min[0]) * double(fit.bounds.max[1] - fit.bounds.min[1]) * (fit.bounds.max[2] - fit.bounds.min[2]);
    if (like.around ? (like.kind == OwnKind::Module || like.kind == OwnKind::Pad || like.kind == OwnKind::Gate) && own > 0.02 * body : own * theirs < 0 && std::abs(own) > 1e-6 * std::abs(theirs)) fit.checks.push_back({L("The model is inside out: its faces look inwards. Flip the normals in your 3D program, or turn it round with front and top."), {}});
    const std::size_t theirs_count = std::max(like.hull.indices.size() / 3, like.whole_triangles), budget = std::max<std::size_t>(theirs_count * 4, 20000);
    if (fit.triangles > budget)
        fit.checks.push_back({L("Too many triangles for this size: %1, the template's hull has %2. The game may slow down when many are in sight."),
                              {std::to_string(fit.triangles), std::to_string(theirs_count)}});
    bool uv = false;
    for (float x : fit.hull.uvs) uv |= x != 0;
    bool pictures = false;
    for (auto& m : model.materials) pictures |= m.base_image >= 0 || m.normal_image >= 0;
    if (pictures && !uv) fit.checks.push_back({L("The model has pictures but no texture coordinates: it shows one colour."), {}});
    const float len = extent(fit.bounds, like);
    for (auto& p : fit.points) {
        if (p.kind != ShipPointKind::Engine && p.kind != ShipPointKind::Weapon && p.kind != ShipPointKind::Turret && p.kind != ShipPointKind::Snap && p.kind != ShipPointKind::Muzzle) continue;
        if (like.points_stay) continue;
        float out = 0;
        for (int k = 0; k < 3; ++k) {
            const auto K = static_cast<std::size_t>(k);
            out = std::max({out, fit.bounds.min[K] - p.place.pos[K], p.place.pos[K] - fit.bounds.max[K]});
        }
        if (out > 0.25f * len) fit.checks.push_back({L("The point %1 lies far outside the hull."), {p.name}});
    }
    if ((!o.fit || fit.on_template) && !fit.only_floors && (len > 3 * length_like || len * 3 < length_like))
        fit.checks.push_back({like.kind == OwnKind::Gate ? L("The model is %1 m wide, the template %2 m: check the size.") : L("The model is %1 m long, the template %2 m: check the size."), {std::format("{:.1f}", len), std::format("{:.1f}", length_like)}});
    if (like.around || (o.cockpit && like.has_cockpit))
        for (auto& m : shell_checks(fit, like, o)) fit.checks.push_back(std::move(m));
    for (auto& m : floor_checks(fit, like, o)) fit.checks.push_back(std::move(m));
    return fit;
}

}  // namespace x4
