// Own ships, the geometric half: a template ship's hull and points, a model fitted to it, and a game ship out to glTF
// (x4/ship.h, docs/SHIPS.md)
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <set>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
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

// points that sit on the hull's skin and follow it; the others are inside and keep their share of the hull's box
bool on_skin(ShipPointKind k) {
    return k == ShipPointKind::Engine || k == ShipPointKind::Weapon || k == ShipPointKind::Turret || k == ShipPointKind::Exhaust ||
           k == ShipPointKind::Dock;
}

Transform offset_of(const pugi::xml_node& c) {
    Transform t;
    const auto o = c.child("offset");
    if (auto p = o.child("position")) t.pos = {p.attribute("x").as_float(), p.attribute("y").as_float(), p.attribute("z").as_float()};
    if (auto q = o.child("quaternion"))
        t.rot = {q.attribute("qx").as_float(), q.attribute("qy").as_float(), q.attribute("qz").as_float(), q.attribute("qw").as_float(1)};
    return t;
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

GltfFile export_ship(const GameFs& fs, const AssetIndex& index, std::string_view name) {
    const ShipTemplate t = read_ship_template(fs, index, name);
    const Model model = load_model(fs, index, t.macro);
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
                        img.bytes = write_png(shrink(read_texture(fs.read(vf->patches.empty() ? *vf->base : vf->patches.back())), 1024));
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
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const auto& p = model.parts[i];
        const Mesh& m = model.meshes[i];
        if (!p.slot.empty() || !p.ref.empty() || p.invisible || m.indices.empty() || is_effect(m, effects)) continue;
        GltfMesh gm;
        gm.name = p.name;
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
                    const auto w = p.world.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
                    prim.positions.insert(prim.positions.end(), {-w[0], w[1], w[2]});
                    if (m.normals.size() == m.positions.size()) {
                        const auto n = p.world.rotate({m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]});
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
        GltfNode node;
        node.name = p.name;
        node.mesh = static_cast<int>(g.meshes.size());
        g.meshes.push_back(std::move(gm));
        g.nodes.push_back(std::move(node));
    }
    for (auto& p : t.points) {
        if (p.name.starts_with("trail:")) continue;  // (no connection: an import reads them by order)
        GltfNode node;
        node.name = p.name;
        node.translation = {-p.place.pos[0], p.place.pos[1], p.place.pos[2]};
        node.rotation = {p.place.rot[0], -p.place.rot[1], -p.place.rot[2], p.place.rot[3]};
        g.nodes.push_back(std::move(node));
    }
    return g;
}

const char* to_string(ShipPointKind k) {
    static const char* n[] = {"engine", "weapon", "turret", "shield", "dock", "cockpit", "camera", "exhaust", "storage", "other"};
    return n[static_cast<int>(k)];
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

std::vector<ShipChoice> ship_templates(const GameFs& fs, const AssetIndex& index) {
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

ShipTemplate read_ship_template(const GameFs& fs, const AssetIndex& index, std::string_view name) {
    ShipTemplate t;
    std::string macro(name);
    const auto wares = fs.merge_xml("libraries/wares.xml");
    for (auto w : wares.doc->document_element().children("ware"))
        if (lower(w.attribute("id").value()) == lower(std::string(name)) || lower(w.child("component").attribute("ref").value()) == lower(std::string(name))) {
            t.ware = w.attribute("id").value();
            macro = w.child("component").attribute("ref").value();
            break;
        }
    std::string why;
    const auto m = find_macro(fs, index, macro, &why);
    if (!m) throw MessageError({L("There is no ship %1."), {std::string(name)}});
    t.macro = m->info.name;
    t.cls = m->info.cls;
    if (!t.cls.starts_with("ship_")) throw MessageError({L("%1 is no ship."), {std::string(name)}});
    t.size = t.cls.substr(5);
    t.component = m->info.component;
    if (!m->component || !m->component->exists) throw MessageError({L("The ship %1 has no model."), {std::string(name)}});
    t.component_file = m->component->path;

    // the hull: visible own parts of the component, not those of other components (chairs, thrusters, airlocks), no light
    const Model model = load_model(fs, index, t.macro);
    const auto effects = effect_materials(fs);
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const auto& p = model.parts[i];
        if (!p.slot.empty() || !p.ref.empty() || p.invisible || model.meshes[i].indices.empty() || is_effect(model.meshes[i], effects)) continue;
        Mesh solid = model.meshes[i];
        std::vector<std::uint32_t> keep;
        for (auto& g : solid.groups)
            if (!is_effect(g, effects)) keep.insert(keep.end(), solid.indices.begin() + g.first, solid.indices.begin() + g.first + g.count);
        if (!solid.groups.empty()) solid.indices = keep;
        append(t.hull, solid, p.world);
    }
    t.bounds = bounds(t.hull);
    if (t.bounds.empty) throw MessageError({L("The ship %1 has no hull to replace."), {std::string(name)}});

    // the points: every connection with a place, placed through its parents
    const auto doc = fs.merge_xml(t.component_file);
    const auto comp = find_component(*doc.doc, t.component);
    std::map<std::string, Transform> part_world;
    for (auto& p : model.parts)
        if (p.slot.empty()) part_world[p.name] = p.world;
    for (auto c : comp.child("connections").children("connection")) {
        const std::string tags = c.attribute("tags").value();
        // (the component's own places: where it is, what it holds, the space it flies in)
        if (!c.child("offset") || c.child("parts") || has_tag(tags, "part") || has_tag(tags, "position") || has_tag(tags, "contents") ||
            (has_tag(tags, "ship") && has_tag(tags, t.cls)))
            continue;
        ShipPoint pt;
        pt.name = c.attribute("name").value();
        pt.tags = tags;
        pt.group = c.attribute("group").value();
        pt.kind = kind_of(pt.name, tags);
        const std::string parent = c.attribute("parent").value();
        const auto pw = part_world.find(parent);
        pt.place = parent.empty() || pw == part_world.end() ? offset_of(c) : pw->second * offset_of(c);
        t.points.push_back(std::move(pt));
    }
    std::size_t trail = 0;
    for (auto layer : comp.child("layers").children("layer"))
        for (auto e : layer.child("trailemitters").children("emitter")) {
            ShipPoint pt;
            pt.name = std::format("trail:{}", trail++);
            pt.tags = e.attribute("type").value();
            pt.kind = ShipPointKind::Exhaust;
            pt.place = offset_of(e);
            t.points.push_back(std::move(pt));
        }
    // partners on the other side: the same kind at the mirrored place (within 1 % of the ship's length: modellers do not
    // place them to the millimetre, the Argon fighter's engines are 6 cm apart)
    const float tolerance = std::max(0.05f, 0.01f * (t.bounds.max[2] - t.bounds.min[2]));
    for (auto& a : t.points)
        for (auto& b : t.points)
            if (&a != &b && a.kind == b.kind && b.partner.empty() && a.partner.empty() && std::abs(a.place.pos[0]) > tolerance &&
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
    if (std::abs(dot(F, U)) > 0.5f) throw MessageError({L("Front and top of the model cannot lie on one axis."), {}});
    // the ship's right in the file's right-handed space; game = (right, up, front) is a mirror, which is exactly the
    // change to the game's left-handed space, so the triangles keep their order (docs/SHIPS.md, "Axes")
    const V3 R = cross(F, U);

    ShipFit fit;
    fit.notes = model.notes;
    const auto global = gltf_global(model);
    std::map<int, std::size_t> group_of;  // material -> hull group
    std::vector<std::vector<std::uint32_t>> group_indices;
    for (std::size_t n = 0; n < model.nodes.size(); ++n) {
        if (model.nodes[n].mesh < 0 || model.nodes[n].mesh >= static_cast<int>(model.meshes.size())) continue;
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
                    V3 nn = {cof[0] * nx + cof[3] * ny + cof[6] * nz, cof[1] * nx + cof[4] * ny + cof[7] * nz, cof[2] * nx + cof[5] * ny + cof[8] * nz};
                    const float l = length(nn);
                    if (l > 1e-12f) nn = mul(nn, 1 / l);
                    fit.hull.normals.insert(fit.hull.normals.end(), {dot(nn, R), dot(nn, U), dot(nn, F)});
                }
                if (p.uvs.size() == p.vertex_count() * 2) fit.hull.uvs.insert(fit.hull.uvs.end(), {p.uvs[v * 2], p.uvs[v * 2 + 1]});
            }
            // a primitive without normals or texture coordinates leaves the hull's lists ragged: filled below
            if (fit.hull.normals.size() != fit.hull.positions.size()) fit.hull.normals.resize(fit.hull.positions.size(), 0);
            if (fit.hull.uvs.size() != fit.hull.vertex_count() * 2) fit.hull.uvs.resize(fit.hull.vertex_count() * 2, 0);
            auto [it, fresh] = group_of.try_emplace(p.material, group_indices.size());
            if (fresh) group_indices.emplace_back(), fit.group_material.push_back(p.material);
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
            // the game's front faces wind clockwise in its left-handed space: their normal is (b - a) x (c - a)
            const V3 nrm = cross(sub(P(1), P(0)), sub(P(2), P(0)));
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
    const float length_file = std::max(b.max[2] - b.min[2], 1e-6f), length_like = like.bounds.max[2] - like.bounds.min[2];
    fit.scale = (o.fit ? length_like / length_file : 1.0f) * std::clamp(o.scale, 0.001f, 1000.0f);
    V3 move{};
    const V3 mid = {(b.min[0] + b.max[0]) / 2, (b.min[1] + b.max[1]) / 2, (b.min[2] + b.max[2]) / 2};
    const V3 like_mid = {(like.bounds.min[0] + like.bounds.max[0]) / 2, (like.bounds.min[1] + like.bounds.max[1]) / 2, (like.bounds.min[2] + like.bounds.max[2]) / 2};
    if (o.centre) move = sub(like_mid, mul(mid, fit.scale));
    move = add(move, o.offset);
    fit.move = move;
    for (std::size_t v = 0; v < fit.hull.vertex_count(); ++v)
        for (int k = 0; k < 3; ++k) fit.hull.positions[v * 3 + static_cast<std::size_t>(k)] = fit.hull.positions[v * 3 + static_cast<std::size_t>(k)] * fit.scale + move[static_cast<std::size_t>(k)];
    fit.bounds = bounds(fit.hull);

    // the points: the template's share of its hull's box, those on the skin moved onto the new skin
    const Surface skin(fit.hull), like_skin(like.hull);
    const Bounds& lb = like.bounds;
    for (auto p : like.points) {
        V3 q{};
        for (int k = 0; k < 3; ++k) {
            const auto K = static_cast<std::size_t>(k);
            const float span = lb.max[K] - lb.min[K];
            const float share = span > 1e-4f ? (p.place.pos[K] - lb.min[K]) / span : 0.5f;
            q[K] = fit.bounds.min[K] + share * (fit.bounds.max[K] - fit.bounds.min[K]);
        }
        if (on_skin(p.kind)) {
            // onto the new skin; a point the template had off its skin (exhausts behind it, a docking point below) keeps
            // that distance, grown with the ship
            const V3 off = sub(p.place.pos, like_skin.nearest(p.place.pos));
            q = add(skin.nearest(q), mul(off, length_like > 0 ? (fit.bounds.max[2] - fit.bounds.min[2]) / length_like : 1.0f));
        }
        p.place.pos = q;
        if (auto it = o.points.find(p.name); it != o.points.end()) p.place = it->second;
        fit.points.push_back(std::move(p));
    }

    // checks in words
    const bool engine = std::any_of(fit.points.begin(), fit.points.end(), [](auto& p) { return p.kind == ShipPointKind::Engine; });
    if (!engine) fit.checks.push_back({L("There is no engine point: the ship could not fly."), {}});
    const double own = signed_volume(fit.hull), theirs = signed_volume(like.hull);
    if (own * theirs < 0 && std::abs(own) > 1e-6 * std::abs(theirs)) fit.checks.push_back({L("The model is inside out: its faces look inwards. Flip the normals in your 3D program, or turn it round with front and top."), {}});
    const std::size_t budget = std::max<std::size_t>(like.hull.indices.size() / 3 * 4, 20000);
    if (fit.triangles > budget)
        fit.checks.push_back({L("Too many triangles for this size: %1, the template's hull has %2. The game may slow down when many are in sight."),
                              {std::to_string(fit.triangles), std::to_string(like.hull.indices.size() / 3)}});
    bool uv = false;
    for (float x : fit.hull.uvs) uv |= x != 0;
    bool pictures = false;
    for (auto& m : model.materials) pictures |= m.base_image >= 0 || m.normal_image >= 0;
    if (pictures && !uv) fit.checks.push_back({L("The model has pictures but no texture coordinates: it shows one colour."), {}});
    const float len = fit.bounds.max[2] - fit.bounds.min[2];
    for (auto& p : fit.points) {
        if (p.kind != ShipPointKind::Engine && p.kind != ShipPointKind::Weapon && p.kind != ShipPointKind::Turret) continue;
        float out = 0;
        for (int k = 0; k < 3; ++k) {
            const auto K = static_cast<std::size_t>(k);
            out = std::max({out, fit.bounds.min[K] - p.place.pos[K], p.place.pos[K] - fit.bounds.max[K]});
        }
        if (out > 0.25f * len) fit.checks.push_back({L("The point %1 lies far outside the hull."), {p.name}});
    }
    if (!o.fit && (len > 3 * length_like || len * 3 < length_like))
        fit.checks.push_back({L("The model is %1 m long, the template %2 m: check the size."), {std::format("{:.1f}", len), std::format("{:.1f}", length_like)}});
    return fit;
}

}  // namespace x4
