// Characters: the game's macros and materials, and an actor out to glTF (x4/character.h). The way in is
// character_rig.cpp (bones, pose, actor) and character_project.cpp (the mod's files). docs/CHARACTERS.md
#include "x4/character.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <set>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/icons.h"
#include "x4/image.h"
#include "x4/material.h"

namespace x4 {
namespace {

std::string lower(std::string_view v) {
    std::string s(v);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

pugi::xml_node find_macro_node(const pugi::xml_node& root, std::string_view name) {
    for (auto m : root.children("macro"))
        if (lower(m.attribute("name").value()) == lower(name)) return m;
    return {};
}

}  // namespace

std::optional<CharacterMacro> read_character_macro(const pugi::xml_document& macros, std::string_view name) {
    const auto root = macros.document_element();
    auto m = find_macro_node(root, name);
    if (!m) return std::nullopt;
    CharacterMacro out;
    out.name = m.attribute("name").value();
    out.base = m.attribute("ref").value();
    // each part comes from the first macro along `ref` that has it (research: the game's merge rule is not known)
    for (int depth = 0; m && depth < 8; ++depth) {
        if (out.cls.empty()) out.cls = m.attribute("class").value();
        if (out.component.empty()) out.component = m.child("component").attribute("ref").value();
        const auto p = m.child("properties");
        if (auto i = p.child("identification"); out.race.empty() && i) {
            out.race = i.attribute("race").value();
            out.female = i.attribute("female").as_bool();
        }
        if (out.models.empty())
            for (auto e : p.child("models").children("model")) {
                CharacterModel c;
                c.slot = e.attribute("type").value();
                if (auto r = e.attribute("ref")) c.refs.push_back(r.value());
                for (auto s : e.children())
                    if (auto r = s.attribute("ref")) c.refs.push_back(r.value());
                if (!c.slot.empty() && !c.refs.empty()) out.models.push_back(std::move(c));
            }
        const std::string_view ref = m.attribute("ref").value();
        m = ref.empty() ? pugi::xml_node() : find_macro_node(root, ref);
    }
    return out;
}

std::string character_model_path(std::string_view ref) {
    std::string p = normalize_path(ref);
    return p.empty() || p.ends_with(".xac") ? p : p + ".xac";
}

std::map<std::string, GameMaterial> read_material_library(const pugi::xml_document& library) {
    std::map<std::string, GameMaterial> out;
    for (auto c : library.document_element().children("collection"))
        for (auto m : c.children("material")) {
            GameMaterial g;
            g.name = std::string(c.attribute("name").value()) + "." + m.attribute("name").value();
            const std::string blend = lower(m.attribute("blendmode").value());
            g.two_sided = blend == "twosided";
            g.alpha = blend.starts_with("alpha");
            g.cornea = lower(m.attribute("shader").value()).find("cornea") != std::string::npos;
            for (auto p : m.child("properties").children("property")) {
                const std::string n = lower(p.attribute("name").value());
                const auto v = p.attribute("value");
                if (n == "diffuse_map") g.diffuse = v.value();
                else if (n == "normal_map") g.normal = v.value();
                else if (n == "smooth_map") g.smooth = v.value();
                else if (n == "metal_map") g.metal = v.value();
                else if (n == "color_glow_map") g.glow = v.value();
                else if (n == "smoothness") g.smoothness = v.as_float();
                else if (n == "metallness" || n == "metalness") g.metalness = v.as_float();
            }
            out.emplace(g.name, std::move(g));
        }
    return out;
}

// ---- out ----

GltfFile export_character(const XacActor& actor, const std::map<std::string, GameMaterial>& library,
                          const std::function<std::optional<Image>(const std::string&)>& texture) {
    GltfFile g;
    g.generator = "X4Kit";
    const auto global = xac_global(actor);

    // the trees of nodes that carry weights, whole: end points and helper bones are of use in the other program, and an
    // import finds every bone again. The other trees only hold mesh objects
    const auto root = xac_roots(actor);
    std::set<std::uint32_t> trees;
    for (auto& s : actor.skins)
        for (auto& w : s.table)
            if (w.weight > 0) trees.insert(root[w.bone]);
    // a part without weights that hangs on a bone (a Teladi's headgear) needs that bone, or it stays behind when the head moves
    for (auto& m : actor.meshes)
        if (!m.collision && actor.nodes[m.node].parent >= 0 && xac_rigid(actor, m)) trees.insert(root[m.node]);
    std::vector<int> joint(actor.nodes.size(), -1);
    GltfSkin skin;
    skin.name = "skeleton";
    // glTF bones are rigid here: 3ds Max helpers carry scales and mirrorings that other programs trip over, and the
    // bind pose of the mesh does not depend on them
    struct Rigid {
        std::array<std::array<double, 3>, 3> r{};  // columns, already mirrored into glTF's space
        std::array<double, 3> t{};
    };
    std::vector<Rigid> rigid(actor.nodes.size());
    for (std::size_t i = 0; i < actor.nodes.size(); ++i) {
        const auto& m = global[i];
        std::array<std::array<double, 3>, 3> c{};
        auto dot = [](auto& a, auto& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
        for (int k = 0; k < 3; ++k)
            for (int j = 0; j < 3; ++j) c[k][j] = m[k * 4 + j];
        auto unit = [&](std::array<double, 3>& v, std::array<double, 3> other) {
            const double l = std::sqrt(dot(v, v));
            if (l < 1e-9) v = other;
            else for (auto& x : v) x /= l;
        };
        unit(c[0], {1, 0, 0});
        const double d = dot(c[0], c[1]);
        for (int j = 0; j < 3; ++j) c[1][j] -= d * c[0][j];
        unit(c[1], std::abs(c[0][1]) < 0.9 ? std::array<double, 3>{0, 1, 0} : std::array<double, 3>{0, 0, 1});
        c[2] = {c[0][1] * c[1][2] - c[0][2] * c[1][1], c[0][2] * c[1][0] - c[0][0] * c[1][2], c[0][0] * c[1][1] - c[0][1] * c[1][0]};
        // mirrored along z on both sides (M R M): still a rotation
        Rigid& o = rigid[i];
        for (int k = 0; k < 3; ++k)
            for (int j = 0; j < 3; ++j) o.r[k][j] = c[k][j] * (k == 2 ? -1 : 1) * (j == 2 ? -1 : 1);
        o.t = {m[12] * 0.01, m[13] * 0.01, m[14] * -0.01};
        if (!trees.contains(root[i])) continue;
        joint[i] = static_cast<int>(g.nodes.size());
        g.nodes.emplace_back().name = actor.nodes[i].name;
        skin.joints.push_back(static_cast<std::uint32_t>(joint[i]));
        // the inverse of a rotation and a translation
        GltfMatrix inv{};
        for (int k = 0; k < 3; ++k)
            for (int j = 0; j < 3; ++j) inv[k * 4 + j] = static_cast<float>(o.r[j][k]);
        for (int j = 0; j < 3; ++j) inv[12 + j] = static_cast<float>(-dot(o.r[j], o.t));
        inv[15] = 1;
        skin.inverse_bind.push_back(inv);
    }
    for (std::size_t i = 0; i < actor.nodes.size(); ++i) {
        if (joint[i] < 0) continue;
        GltfNode& n = g.nodes[static_cast<std::size_t>(joint[i])];
        Rigid l = rigid[i];
        if (const int p = actor.nodes[i].parent; p >= 0) {
            n.parent = joint[static_cast<std::size_t>(p)];
            const Rigid& up = rigid[static_cast<std::size_t>(p)];
            auto down = [&](const std::array<double, 3>& v) {
                std::array<double, 3> o{};
                for (int k = 0; k < 3; ++k) o[k] = up.r[k][0] * v[0] + up.r[k][1] * v[1] + up.r[k][2] * v[2];
                return o;
            };
            for (auto& c : l.r) c = down(c);
            l.t = down({l.t[0] - up.t[0], l.t[1] - up.t[1], l.t[2] - up.t[2]});
        }
        // the rotation as a quaternion, by its largest part
        auto r = [&](int row, int col) { return l.r[col][row]; };
        std::array<double, 4> q{};
        const double trace = r(0, 0) + r(1, 1) + r(2, 2);
        if (trace > 0) {
            q = {r(2, 1) - r(1, 2), r(0, 2) - r(2, 0), r(1, 0) - r(0, 1), 1 + trace};
        } else {
            const int a = r(0, 0) >= r(1, 1) && r(0, 0) >= r(2, 2) ? 0 : r(1, 1) >= r(2, 2) ? 1 : 2, b = (a + 1) % 3, c = (a + 2) % 3;
            q[a] = 1 + r(a, a) - r(b, b) - r(c, c);
            q[b] = r(a, b) + r(b, a);
            q[c] = r(a, c) + r(c, a);
            q[3] = r(c, b) - r(b, c);
        }
        const double len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (int k = 0; k < 4; ++k) n.rotation[k] = static_cast<float>(q[k] / len);
        for (int k = 0; k < 3; ++k) n.translation[k] = static_cast<float>(l.t[k]);
    }

    std::map<std::string, int> pictures;
    auto add_image = [&](const std::string& name, const Image& img) {
        g.images.push_back({name, write_png(img)});
        return static_cast<int>(g.images.size()) - 1;
    };
    auto picture = [&](const std::string& path) {
        if (path.empty() || !texture) return -1;
        if (auto it = pictures.find(path); it != pictures.end()) return it->second;
        const auto img = texture(path);
        return pictures[path] = img ? add_image(path.substr(path.find_last_of("\\/") + 1), *img) : -1;
    };
    std::map<std::uint32_t, int> materials;
    auto material = [&](std::uint32_t index) {
        if (auto it = materials.find(index); it != materials.end()) return it->second;
        GltfMaterial m;
        m.name = actor.materials[index].name;
        m.metallic = 0;
        m.roughness = 0.5f;
        if (auto it = library.find(m.name); it != library.end()) {
            const GameMaterial& gm = it->second;
            m.base_image = picture(gm.diffuse);
            m.normal_image = picture(gm.normal);
            m.emissive_image = picture(gm.glow);
            if (m.emissive_image >= 0) m.emissive = {1, 1, 1};
            m.double_sided = gm.two_sided;
            m.alpha = gm.alpha;
            if (gm.cornea) {  // see-through, smooth: the eye under it shows, a highlight on it
                m.blend = true;
                m.base_color = {1, 1, 1, 0.04f};
                m.roughness = 0.05f;
                m.metallic = 0;
                m.base_image = -1;
            }
            m.roughness = 1 - std::clamp(gm.smoothness, 0.0f, 1.0f);
            m.metallic = std::clamp(gm.metalness, 0.0f, 1.0f);
            // smoothness and metalness, two pictures in the game, are one in glTF: green is 1 - smoothness, blue metalness
            const auto smooth = texture && !gm.smooth.empty() ? texture(gm.smooth) : std::nullopt;
            const auto metal = texture && !gm.metal.empty() ? texture(gm.metal) : std::nullopt;
            if (smooth || metal) {
                const Image& size = smooth ? *smooth : *metal;
                Image both{size.width, size.height, std::vector<std::uint8_t>(size.rgba.size(), 255)};
                const Image metal_fit = metal ? resample(*metal, size.width, size.height) : Image{};
                for (std::size_t i = 0; i < both.rgba.size(); i += 4) {
                    if (smooth) both.rgba[i + 1] = static_cast<std::uint8_t>(255 - std::lround(smooth->rgba[i] * std::clamp(gm.smoothness, 0.0f, 1.0f)));
                    if (metal) both.rgba[i + 2] = metal_fit.rgba[i];
                }
                if (smooth) m.roughness = 1;
                m.metal_rough_image = add_image(m.name + "_rough_metal", both);
            }
        } else if (m.name.find('.') != m.name.npos) {
            g.notes.push_back({L("The material %1 is not in the game's library."), {m.name}});
        }
        g.materials.push_back(std::move(m));
        return materials[index] = static_cast<int>(g.materials.size()) - 1;
    };

    for (auto& m : actor.meshes) {
        if (m.collision) continue;
        const XacSkin* weights = nullptr;
        for (auto& s : actor.skins)
            if (s.node == m.node && !s.collision) weights = &s;
        auto floats = [&](std::uint32_t type, std::size_t comps) {
            std::vector<float> v;
            if (auto* a = m.attribute(type); a && a->size == comps * 4) {
                v.resize(std::size_t(m.vertex_count) * comps);
                std::memcpy(v.data(), a->data.data(), a->data.size());
            }
            return v;
        };
        auto pos = floats(kXacPosition, 3), normal = floats(kXacNormal, 3), tangent = floats(kXacTangent, 4);
        const auto uv = floats(kXacUv, 2);
        // a mesh without weights sits in its node's space (a jetpack, hair); here it is put in place and tied to the bone
        // its node hangs on
        int bone = -1;
        if (xac_rigid(actor, m)) {
            weights = nullptr;
            for (int i = actor.nodes[m.node].parent; i >= 0 && bone < 0; i = actor.nodes[static_cast<std::size_t>(i)].parent)
                bone = joint[static_cast<std::size_t>(i)];
            const XacMatrix& at = global[m.node];
            auto turn = [&](std::vector<float>& v, std::size_t stride, float w) {
                for (std::size_t i = 0; i + 2 < v.size(); i += stride) {
                    const float x = v[i], y = v[i + 1], z = v[i + 2];
                    for (std::size_t k = 0; k < 3; ++k) v[i + k] = at[k] * x + at[4 + k] * y + at[8 + k] * z + at[12 + k] * w;
                }
            };
            turn(pos, 3, 1);
            turn(normal, 3, 0);
            turn(tangent, 4, 0);
        }
        const auto* original = m.attribute(kXacInfluenceRange);
        if (pos.empty()) throw Error("xac: mesh has no float3 position layer");
        GltfMesh mesh;
        mesh.name = actor.nodes[m.node].name;
        // the face shapes that move this mesh, by render vertex
        struct Moved {
            const XacMorphTarget* target;
            const XacDeform* deform;
        };
        std::vector<Moved> shapes;
        for (auto& set : actor.morphs)
            for (auto& t : set.targets)
                for (auto& d : t.deforms)
                    if (d.node == m.node && !d.vertices.empty() && std::none_of(shapes.begin(), shapes.end(), [&](auto& x) { return x.target == &t; })) {
                        if (*std::max_element(d.vertices.begin(), d.vertices.end()) >= m.vertex_count) throw Error("xac: a morph target moves a vertex the mesh lacks");
                        if (d.positions.size() != d.vertices.size() * 3 || d.normals.size() != d.positions.size() || d.tangents.size() != d.positions.size())
                            throw Error("xac: a morph target's tables differ in length");
                        shapes.push_back({&t, &d});
                        mesh.targets.push_back(t.name);
                    }
        for (auto& s : m.submeshes) {
            GltfPrimitive p;
            p.material = material(s.material);
            const std::size_t first = s.vertex_start, n = s.vertex_count;
            for (std::size_t i = first; i < first + n; ++i) {
                p.positions.insert(p.positions.end(), {pos[i * 3] * 0.01f, pos[i * 3 + 1] * 0.01f, pos[i * 3 + 2] * -0.01f});
                if (!normal.empty()) {
                    // glTF wants unit length; a few of the game's are not
                    const float x = normal[i * 3], y = normal[i * 3 + 1], z = normal[i * 3 + 2], l = std::sqrt(x * x + y * y + z * z);
                    if (l > 1e-6f) p.normals.insert(p.normals.end(), {x / l, y / l, -z / l});
                    else p.normals.insert(p.normals.end(), {0, 1, 0});
                }
                if (!tangent.empty()) {
                    const float x = tangent[i * 4], y = tangent[i * 4 + 1], z = tangent[i * 4 + 2], l = std::sqrt(x * x + y * y + z * z);
                    const float w = tangent[i * 4 + 3] < 0 ? -1.0f : 1.0f;
                    if (l > 1e-6f) p.tangents.insert(p.tangents.end(), {x / l, y / l, -z / l, w});
                    else p.tangents.insert(p.tangents.end(), {1, 0, 0, w});
                }
                if (!uv.empty()) p.uvs.insert(p.uvs.end(), {uv[i * 2], uv[i * 2 + 1]});
                if (bone >= 0) {
                    p.influences = 4;
                    p.joints.insert(p.joints.end(), {static_cast<std::uint16_t>(bone), 0, 0, 0});
                    p.weights.insert(p.weights.end(), {1, 0, 0, 0});
                }
                if (!weights || !original || original->size != 4) continue;
                p.influences = 4;
                std::uint32_t range = 0;
                std::memcpy(&range, original->data.data() + i * 4, 4);
                if (range >= weights->range_table.size()) throw Error("xac: a vertex names no skin range");
                std::vector<XacInfluence> w(weights->table.begin() + weights->range_table[range].first,
                                            weights->table.begin() + weights->range_table[range].first + weights->range_table[range].count);
                std::stable_sort(w.begin(), w.end(), [](auto& a, auto& b) { return a.weight > b.weight; });
                std::array<std::uint16_t, 4> j{};
                std::array<float, 4> f{};
                float sum = 0;
                for (std::size_t k = 0; k < w.size() && k < 4; ++k)
                    if (w[k].weight > 0) {
                        j[k] = static_cast<std::uint16_t>(joint[w[k].bone]);
                        sum += f[k] = w[k].weight;
                    }
                if (sum > 0) for (auto& x : f) x /= sum;
                p.joints.insert(p.joints.end(), j.begin(), j.end());
                p.weights.insert(p.weights.end(), f.begin(), f.end());
            }
            for (auto& [target, d] : shapes) {
                GltfTarget t;
                const float step = (d->max - d->min) / 65535;
                // (a file may list vertices in any order; glTF's sparse data may not)
                std::vector<std::pair<std::uint32_t, std::size_t>> here;
                for (std::size_t i = 0; i < d->vertices.size(); ++i)
                    if (d->vertices[i] >= first && d->vertices[i] < first + n) here.push_back({static_cast<std::uint32_t>(d->vertices[i] - first), i});
                std::stable_sort(here.begin(), here.end(), [](auto& a, auto& b) { return a.first < b.first; });
                here.erase(std::unique(here.begin(), here.end(), [](auto& a, auto& b) { return a.first == b.first; }), here.end());
                for (auto& [vertex, i] : here) {
                    t.vertices.push_back(vertex);
                    auto turn = [&](const std::vector<std::uint8_t>& b, int k) { return (b[i * 3 + static_cast<std::size_t>(k)] - 125.5f) / 127.5f * (k == 2 ? -1 : 1); };
                    for (int k = 0; k < 3; ++k) {
                        t.positions.push_back((d->min + d->positions[i * 3 + static_cast<std::size_t>(k)] * step) * (k == 2 ? -0.01f : 0.01f));
                        if (!normal.empty()) t.normals.push_back(turn(d->normals, k));
                        if (!tangent.empty()) t.tangents.push_back(turn(d->tangents, k));
                    }
                }
                p.targets.push_back(std::move(t));
            }
            p.indices = s.indices;
            for (std::size_t i = 0; i + 2 < p.indices.size(); i += 3) std::swap(p.indices[i + 1], p.indices[i + 2]);
            if (!p.indices.empty()) mesh.primitives.push_back(std::move(p));
        }
        if (mesh.primitives.empty()) continue;
        GltfNode node;
        node.name = mesh.name;
        node.mesh = static_cast<int>(g.meshes.size());
        if (mesh.primitives[0].influences && !skin.joints.empty()) node.skin = 0;
        g.meshes.push_back(std::move(mesh));
        g.nodes.push_back(std::move(node));
    }
    if (g.meshes.empty()) throw Error("the actor has no meshes");
    if (!skin.joints.empty()) g.skins.push_back(std::move(skin));
    else g.notes.push_back({L("It has no bone weights: a rigid part."), {}});
    // `local` too, so that the result can be used without a trip through a file
    for (auto& n : g.nodes) {
        const auto [x, y, z, w] = n.rotation;
        n.local = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
                   2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
                   2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0,
                   n.translation[0], n.translation[1], n.translation[2], 1};
    }
    return g;
}

// ---- from a game folder ----

XacActor load_actor(const GameFs& fs, const pugi::xml_document& macros, const std::string& spec, const std::string& slot,
                    std::string& where, std::size_t* choices) {
    std::string path = character_model_path(spec);
    if (choices) *choices = 1;
    if (!fs.find(path)) {
        const auto m = read_character_macro(macros, spec);
        if (!m) throw MessageError({L("There is no NPC %1."), {spec}});
        const CharacterModel* model = nullptr;
        for (const std::string& want : slot.empty() ? std::vector<std::string>{"torso", "head"} : std::vector<std::string>{slot})
            for (auto& x : m->models)
                if (!model && x.slot == want) model = &x;
        path.clear();
        if (model)
            for (auto& r : model->refs)
                if (path.empty() && r != "none") path = character_model_path(r);
        if (path.empty()) throw MessageError({L("%1 has no model of its own there."), {m->name}});
        if (choices) *choices = model->refs.size();
    }
    where = path;
    // a mod may also bring a file at a path of the game's own tree
    if (!fs.find(path) && path.starts_with("extensions/"))
        if (auto p = path.find('/', 11); p != path.npos && fs.find(path.substr(p + 1))) path = path.substr(p + 1);
    if (!fs.find(path)) throw MessageError({L("The model file %1 is missing."), {path}});
    return read_xac(read_whole(fs, path));
}

XacActor load_skeleton(const GameFs& fs, const pugi::xml_document& macros, const std::string& macro) {
    std::string where;
    const auto m = read_character_macro(macros, macro);
    const bool head = m && std::any_of(m->models.begin(), m->models.end(), [](auto& x) {
        return x.slot == "head" && std::any_of(x.refs.begin(), x.refs.end(), [](auto& r) { return r != "none"; });
    });
    return load_actor(fs, macros, macro, head ? "head" : "", where);
}

CharacterFace character_face(const GameFs& fs, const pugi::xml_document& macros, std::string_view macro) {
    CharacterFace out;
    const auto own = read_character_macro(macros, macro);
    if (!own) return out;
    std::vector<std::string> heads;
    auto add = [&](const CharacterMacro& m) {
        for (auto& x : m.models)
            if (x.slot == "head")
                for (auto& r : x.refs)
                    if (r != "none") heads.push_back(character_model_path(r));
    };
    add(*own);
    for (auto m : macros.document_element().children("macro"))
        if (auto other = read_character_macro(macros, m.attribute("name").value()); other && other->component == own->component) add(*other);
    std::set<std::string> seen, names;
    std::uint32_t sounds = 0;
    for (auto& path : heads) {
        if (!seen.insert(path).second || !fs.find(path)) continue;
        XacActor a;
        try {
            a = read_xac(read_whole(fs, path));
        } catch (const Error&) {
            continue;  // (another mod's broken file)
        }
        for (auto& s : game_shapes(a)) {
            if (s.phonemes && (sounds & s.phonemes) == s.phonemes) continue;
            if (!names.insert(s.name).second) continue;
            sounds |= s.phonemes;
            out.shapes.push_back(std::move(s));
        }
        if (!out.head && !a.morphs.empty()) out.head = std::move(a);
    }
    return out;
}

std::map<std::string, GameMaterial> load_materials(const GameFs& fs) {
    std::map<std::string, GameMaterial> out;
    for (auto path : {"libraries/material_library.xml", "libraries/material_library_1.xml"})
        if (fs.find(path)) out.merge(read_material_library(*fs.merge_xml(path).doc));
    return out;
}

std::set<std::string> egosoft_materials(const GameFs& fs) {
    std::set<std::string> out;
    for (auto path : {"libraries/material_library.xml", "libraries/material_library_1.xml"}) {
        const auto* vf = fs.find(path);
        if (!vf) continue;
        std::vector<const FileRef*> files;
        if (vf->base) files.push_back(&*vf->base);
        for (auto& p : vf->patches) files.push_back(&p);
        for (auto* f : files) {
            if (!f->owner.empty() && !f->owner.starts_with("ego_dlc_")) continue;
            const auto doc = parse_xml(fs.read(*f), path);
            for (auto c : doc->select_nodes("//collection"))
                for (auto m : c.node().children("material"))
                    out.insert(std::string(c.node().attribute("name").value()) + "." + m.attribute("name").value());
        }
    }
    return out;
}

std::function<std::optional<Image>(const std::string&)> texture_reader(const GameFs& fs) {
    return [&fs](const std::string& path) -> std::optional<Image> {
        const auto file = texture_file(fs, path);
        if (file.empty()) return std::nullopt;
        return read_texture(read_whole(fs, file));
    };
}

GltfFile preview_character(const CharacterImport& import, const GltfFile& model, const std::map<std::string, GameMaterial>& materials,
                           const std::function<std::optional<Image>(const std::string&)>& texture, std::uint32_t max_side) {
    auto g = export_character(import.actor, materials, texture);
    g.notes.clear();
    std::map<int, int> pictures;  // of the model -> of the preview
    auto picture = [&](int from) {
        if (from < 0 || model.images[static_cast<std::size_t>(from)].bytes.empty()) return -1;
        auto [it, fresh] = pictures.try_emplace(from, -1);
        if (!fresh) return it->second;
        GltfImage img = model.images[static_cast<std::size_t>(from)];
        try {
            if (const Image px = decode_image(img.bytes); std::max(px.width, px.height) > max_side) img.bytes = write_png(shrink(px, max_side));
        } catch (const Error&) {
            return -1;  // (the import says which picture is damaged)
        }
        g.images.push_back(std::move(img));
        return it->second = static_cast<int>(g.images.size()) - 1;
    };
    for (auto& m : g.materials)
        for (auto& im : import.materials) {
            if (im.name != m.name || im.from_game || im.source < 0) continue;
            m = model.materials[static_cast<std::size_t>(im.source)];
            m.name = im.name;
            for (int* p : {&m.base_image, &m.metal_rough_image, &m.normal_image, &m.emissive_image}) *p = picture(*p);
        }
    return g;
}

}  // namespace x4
