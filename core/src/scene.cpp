// Model files of any supported format into one glTF-shaped scene (x4/scene.h). FBX and OBJ go through ufbx (chosen over
// Assimp by the evidence in docs/formats/models_in.md); glTF through X4Kit's own reader. Input is hostile: sizes are
// capped before allocating, every other file is read only from the model's folder unless the user allows more
#include "x4/scene.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <unordered_map>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <ufbx.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "x4/edited.h"  // L()
#include "x4/error.h"
#include "x4/message.h"
#include "scene_x4.h"

namespace x4 {
namespace {

constexpr std::uint64_t kMaxFile = 2ull << 30;
constexpr std::size_t kMaxVertices = 4'000'000, kMaxTriangles = 4'000'000;
constexpr std::uint64_t kMaxPictures = 1ull << 30;

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

std::vector<std::uint8_t> read_capped(const std::filesystem::path& p, std::uint64_t limit) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (ec) throw MessageError({L("The file %1 cannot be read."), {utf8(p.filename())}});
    if (size > limit) throw MessageError({L("The file %1 is larger than 2 GB."), {utf8(p.filename())}});
    std::ifstream f(p, std::ios::binary);
    std::vector<std::uint8_t> b(static_cast<std::size_t>(size));
    if (!f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()))) throw MessageError({L("The file %1 cannot be read."), {utf8(p.filename())}});
    return b;
}

// a path as a model names it: '\' and '/' alike, "%20" in URIs decoded, Blender's leading "//" dropped
std::string clean_name(std::string s, bool uri) {
    if (uri) {
        std::string out;
        for (std::size_t i = 0; i < s.size(); ++i) {
            auto hex = [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) ? (c <= '9' ? c - '0' : (std::tolower(c) - 'a' + 10)) : -1; };
            if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
                out += static_cast<char>(hex(s[i + 1]) * 16 + hex(s[i + 2]));
                i += 2;
            } else {
                out += s[i];
            }
        }
        s = std::move(out);
    }
    std::replace(s.begin(), s.end(), '\\', '/');
    if (s.starts_with("//")) s.erase(0, 2);
    return s;
}

bool inside(const std::filesystem::path& folder, const std::filesystem::path& p) {
    std::error_code ec;
    const auto a = std::filesystem::weakly_canonical(folder, ec), b = std::filesystem::weakly_canonical(p, ec);
    const auto rel = b.lexically_relative(a);
    return !rel.empty() && *rel.begin() != "..";
}

// what the model may read beside itself: files below its folder, others only when allowed
struct Files {
    std::filesystem::path folder;
    bool allow_outside = false;
    std::vector<Message>* notes = nullptr;
    std::uint64_t pictures = 0;
    std::vector<std::filesystem::path> listed;  // the folder's files, for finding a picture by its name alone
    bool scanned = false;

    void note(Message m) {
        if (notes && std::none_of(notes->begin(), notes->end(), [&](auto& n) { return n.str() == m.str(); })) notes->push_back(std::move(m));
    }
    const std::vector<std::filesystem::path>& all() {
        if (scanned) return listed;
        scanned = true;
        std::error_code ec;
        std::filesystem::recursive_directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, ec), end;
        for (std::size_t seen = 0; !ec && it != end && seen < 20000; it.increment(ec), ++seen) {
            if (it.depth() > 6) it.disable_recursion_pending();
            else if (it->is_regular_file(ec)) listed.push_back(it->path());
        }
        std::sort(listed.begin(), listed.end());
        return listed;
    }
    // the file `name` stands for, or empty (and a note) when it is nowhere it may be read
    std::filesystem::path find(const std::string& raw, bool uri) {
        const std::string name = clean_name(raw, uri);
        if (name.empty() || name.find('\0') != name.npos) return {};
        std::error_code ec;
        const std::filesystem::path given(std::u8string(name.begin(), name.end()));
        const auto here = given.is_absolute() ? given : folder / given;
        if (std::filesystem::is_regular_file(here, ec)) {
            if (inside(folder, here) || allow_outside) return here;
            note({L("The model names %1, which lies outside its folder: allow it to be read, or copy it beside the model."), {name}});
            return {};
        }
        // exported on another computer: the same file name below the model's folder
        const auto want = lower(utf8(given.filename()));
        for (auto& p : all())
            if (lower(utf8(p.filename())) == want) return p;
        note({L("The picture or file %1 is not there."), {name}});
        return {};
    }
    std::vector<std::uint8_t> picture(const std::filesystem::path& p) {
        auto b = read_capped(p, 256u << 20);
        if ((pictures += b.size()) > kMaxPictures) throw MessageError({L("The model's pictures are larger than 1 GB together."), {}});
        return b;
    }
};

// ---- glTF ----

GltfFile read_gltf_file(std::span<const std::uint8_t> bytes, Files* files, bool clips) {
    if (!files) return read_gltf(bytes, clips);
    return read_gltf(bytes, [&](const std::string& uri) -> std::vector<std::uint8_t> {
        const auto p = files->find(uri, true);
        if (p.empty()) throw MessageError({L("The model's file %1 cannot be read."), {clean_name(uri, true)}});
        const bool picture = std::filesystem::path(p).extension() != ".bin";
        return picture ? files->picture(p) : read_capped(p, kMaxFile);
    }, clips);
}

// ---- FBX and OBJ through ufbx ----

GltfMatrix to_gltf(const ufbx_matrix& m) {
    return {static_cast<float>(m.cols[0].x), static_cast<float>(m.cols[0].y), static_cast<float>(m.cols[0].z), 0,
            static_cast<float>(m.cols[1].x), static_cast<float>(m.cols[1].y), static_cast<float>(m.cols[1].z), 0,
            static_cast<float>(m.cols[2].x), static_cast<float>(m.cols[2].y), static_cast<float>(m.cols[2].z), 0,
            static_cast<float>(m.cols[3].x), static_cast<float>(m.cols[3].y), static_cast<float>(m.cols[3].z), 1};
}

float finite(ufbx_real v) {
    const float f = static_cast<float>(v);
    if (!std::isfinite(f)) throw MessageError({L("The model holds numbers that are not finite."), {}});
    return f;
}

struct UfbxScene {
    ufbx_scene* scene = nullptr;
    ~UfbxScene() { ufbx_free_scene(scene); }
};

struct Converter {
    const ufbx_scene& s;
    Files* files;
    GltfFile out;
    std::map<const ufbx_texture*, int> images;
    std::size_t vertices = 0, triangles = 0;

    void note(Message m) {
        if (std::none_of(out.notes.begin(), out.notes.end(), [&](auto& n) { return n.str() == m.str(); })) out.notes.push_back(std::move(m));
    }

    int image(const ufbx_texture* t) {
        if (!t) return -1;
        if (t->type != UFBX_TEXTURE_FILE && t->file_textures.count) t = t->file_textures.data[0];  // a layered texture: its first picture
        if (auto it = images.find(t); it != images.end()) return it->second;
        GltfImage img;
        img.name = std::string(t->relative_filename.data, t->relative_filename.length);
        if (img.name.empty()) img.name = std::string(t->filename.data, t->filename.length);
        if (t->content.size) {
            if (t->content.size > (256u << 20)) throw MessageError({L("A picture in the model is larger than 256 MB."), {}});
            const auto* p = static_cast<const std::uint8_t*>(t->content.data);
            img.bytes.assign(p, p + t->content.size);
            if (files && (files->pictures += img.bytes.size()) > kMaxPictures) throw MessageError({L("The model's pictures are larger than 1 GB together."), {}});
        } else if (files) {
            for (const ufbx_string* name : {&t->relative_filename, &t->filename, &t->absolute_filename}) {
                if (!name->length) continue;
                std::vector<Message> quiet;
                auto* keep = files->notes;
                files->notes = &quiet;
                const auto p = files->find(std::string(name->data, name->length), false);
                files->notes = keep;
                if (!p.empty()) {
                    img.bytes = files->picture(p);
                    break;
                }
                if (name == &t->absolute_filename || !t->absolute_filename.length)
                    for (auto& m : quiet) note(m);
            }
        } else if (!img.name.empty()) {
            note({L("The picture %1 is a file of its own and is left out."), {img.name}});
        }
        const int at = static_cast<int>(out.images.size());
        out.images.push_back(std::move(img));
        images[t] = at;
        return at;
    }

    void material(const ufbx_material& m) {
        GltfMaterial r;
        r.name = std::string(m.name.data, m.name.length);
        const auto& p = m.pbr;
        if (p.base_color.has_value) {
            const float f = p.base_factor.has_value ? finite(p.base_factor.value_real) : 1.0f;
            for (int i = 0; i < 3; ++i) r.base_color[static_cast<std::size_t>(i)] = std::clamp(finite(p.base_color.value_vec4.v[i]) * f, 0.0f, 1.0f);
        }
        r.base_image = image(p.base_color.texture);
        r.roughness = p.roughness.has_value ? std::clamp(finite(p.roughness.value_real), 0.0f, 1.0f) : 0.5f;
        r.metallic = p.metalness.has_value ? std::clamp(finite(p.metalness.value_real), 0.0f, 1.0f) : 0.0f;
        r.roughness_image = image(p.roughness.texture);
        if (r.roughness_image < 0 && p.glossiness.texture) note({L("Material %1 has a glossiness picture; it is used as the opposite of roughness."), {r.name}});
        r.metallic_image = image(p.metalness.texture);
        r.normal_image = image(p.normal_map.texture);
        r.occlusion_image = image(p.ambient_occlusion.texture);
        r.emissive_image = image(p.emission_color.texture);
        if (p.emission_color.has_value) {
            const float f = p.emission_factor.has_value ? finite(p.emission_factor.value_real) : 1.0f;
            for (int i = 0; i < 3; ++i) r.emissive[static_cast<std::size_t>(i)] = std::clamp(finite(p.emission_color.value_vec4.v[i]) * f, 0.0f, 1.0f);
        }
        if (r.emissive_image >= 0 && r.emissive == std::array<float, 3>{}) r.emissive = {1, 1, 1};
        const float opacity = p.opacity.has_value ? finite(p.opacity.value_real) : 1.0f;
        // Blender 2.7x writes "d 0" into every MTL (fully transparent): a value of 0 alone says nothing
        r.alpha = (opacity > 0.001f && opacity < 0.999f) || p.opacity.texture;
        out.materials.push_back(std::move(r));
    }

    // one glTF mesh for a mesh as one node shows it, its geometry placed in that node's space
    void mesh(const ufbx_mesh& m, const ufbx_node& node, int node_index) {
        GltfMesh gm;
        gm.name = std::string(node.name.data, node.name.length);
        if (m.blend_deformers.count) note({L("Shape keys are not taken over from FBX files yet: %1"), {gm.name}});
        const ufbx_matrix g2n = node.geometry_to_node;
        const ufbx_matrix normal_m = ufbx_matrix_for_normals(&g2n);
        const ufbx_skin_deformer* skin = m.skin_deformers.count ? m.skin_deformers.data[0] : nullptr;
        // the materials of this mesh: ufbx's list for the mesh, else one without
        const std::size_t groups = std::max<std::size_t>(m.materials.count, 1);
        std::vector<GltfPrimitive> prims(groups);
        std::vector<std::unordered_map<std::string, std::uint32_t>> seen(groups);
        std::vector<std::uint32_t> tri(m.max_face_triangles * 3);
        const bool normals = m.vertex_normal.exists, uvs = m.vertex_uv.exists, colors = m.vertex_color.exists;
        const bool uvs1 = m.uv_sets.count > 1 && m.uv_sets.data[1].vertex_uv.exists;
        std::uint32_t influences = 0;
        if (skin) influences = static_cast<std::uint32_t>(std::min<std::size_t>((skin->max_weights_per_vertex + 3) / 4 * 4, 8));
        for (std::size_t f = 0; f < m.faces.count; ++f) {
            const ufbx_face face = m.faces.data[f];
            if (face.num_indices < 3) continue;
            const std::size_t g = m.face_material.count && m.materials.count ? std::min<std::size_t>(m.face_material.data[f], groups - 1) : 0;
            auto& p = prims[g];
            const std::uint32_t n = ufbx_triangulate_face(tri.data(), tri.size(), &m, face);
            if ((triangles += n) > kMaxTriangles) throw MessageError({L("The model has more than 4 million triangles."), {}});
            for (std::uint32_t k = 0; k < n * 3; ++k) {
                const std::uint32_t ix = tri[k];
                const ufbx_vec3 pos = ufbx_transform_position(&g2n, ufbx_get_vertex_vec3(&m.vertex_position, ix));
                float v[16]{};
                v[0] = finite(pos.x), v[1] = finite(pos.y), v[2] = finite(pos.z);
                if (normals) {
                    ufbx_vec3 nr = ufbx_transform_direction(&normal_m, ufbx_get_vertex_vec3(&m.vertex_normal, ix));
                    const double len = std::sqrt(nr.x * nr.x + nr.y * nr.y + nr.z * nr.z);
                    if (len > 1e-12) nr.x /= len, nr.y /= len, nr.z /= len;
                    v[3] = finite(nr.x), v[4] = finite(nr.y), v[5] = finite(nr.z);
                }
                if (uvs) {
                    const ufbx_vec2 t = ufbx_get_vertex_vec2(&m.vertex_uv, ix);
                    v[6] = finite(t.x), v[7] = 1 - finite(t.y);  // FBX and OBJ count v up, glTF down
                }
                if (uvs1) {
                    const ufbx_vec2 t = ufbx_get_vertex_vec2(&m.uv_sets.data[1].vertex_uv, ix);
                    v[8] = finite(t.x), v[9] = 1 - finite(t.y);
                }
                if (colors) {
                    const ufbx_vec4 c = ufbx_get_vertex_vec4(&m.vertex_color, ix);
                    for (int i = 0; i < 4; ++i) v[10 + i] = std::clamp(finite(c.v[i]), 0.0f, 1.0f);
                }
                const std::uint32_t vertex = m.vertex_indices.data[ix];
                std::string key(reinterpret_cast<const char*>(v), sizeof v);
                key.append(reinterpret_cast<const char*>(&vertex), 4);
                auto [it, fresh] = seen[g].try_emplace(std::move(key), static_cast<std::uint32_t>(p.vertex_count()));
                if (fresh) {
                    if (++vertices > kMaxVertices) throw MessageError({L("The model has more than 4 million vertices."), {}});
                    p.positions.insert(p.positions.end(), v, v + 3);
                    if (normals) p.normals.insert(p.normals.end(), v + 3, v + 6);
                    if (uvs) p.uvs.insert(p.uvs.end(), v + 6, v + 8);
                    if (uvs1) p.uvs1.insert(p.uvs1.end(), v + 8, v + 10);
                    if (colors)
                        for (int i = 0; i < 4; ++i) p.colors.push_back(static_cast<std::uint8_t>(std::lround(v[10 + i] * 255)));
                    if (skin && influences) {
                        p.influences = influences;
                        std::vector<std::pair<float, std::uint16_t>> w;
                        if (vertex < skin->vertices.count) {
                            const ufbx_skin_vertex sv = skin->vertices.data[vertex];
                            for (std::uint32_t i = 0; i < sv.num_weights && sv.weight_begin + i < skin->weights.count; ++i) {
                                const ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + i];
                                if (sw.cluster_index < 65536 && sw.weight > 0) w.push_back({finite(sw.weight), static_cast<std::uint16_t>(sw.cluster_index)});
                            }
                        }
                        std::sort(w.begin(), w.end(), [](auto& a, auto& b) { return a.first > b.first; });
                        if (w.size() > influences) w.resize(influences);
                        float sum = 0;
                        for (auto& x : w) sum += x.first;
                        for (std::uint32_t i = 0; i < influences; ++i) {
                            p.joints.push_back(i < w.size() ? w[i].second : 0);
                            p.weights.push_back(i < w.size() && sum > 0 ? w[i].first / sum : 0.0f);
                        }
                    }
                }
                p.indices.push_back(it->second);
            }
        }
        for (std::size_t g = 0; g < groups; ++g) {
            if (prims[g].indices.empty()) continue;
            if (m.materials.count) {
                const ufbx_material* mat = m.materials.data[g];
                for (std::size_t i = 0; mat && i < s.materials.count; ++i)
                    if (s.materials.data[i] == mat) prims[g].material = static_cast<int>(i);
            }
            gm.primitives.push_back(std::move(prims[g]));
        }
        if (gm.primitives.empty()) return;
        const int mesh_index = static_cast<int>(out.meshes.size());
        out.meshes.push_back(std::move(gm));
        auto& n = out.nodes[static_cast<std::size_t>(node_index)];
        if (n.mesh >= 0) {  // a second mesh on one node: a child node of its own
            GltfNode extra;
            extra.name = n.name;
            extra.parent = node_index;
            out.nodes.push_back(extra);
            return mesh_skin(m, static_cast<int>(out.nodes.size() - 1), mesh_index, g2n);
        }
        mesh_skin(m, node_index, mesh_index, g2n);
    }

    void mesh_skin(const ufbx_mesh& m, int node_index, int mesh_index, const ufbx_matrix& g2n) {
        out.nodes[static_cast<std::size_t>(node_index)].mesh = mesh_index;
        if (!m.skin_deformers.count) return;
        const ufbx_skin_deformer& skin = *m.skin_deformers.data[0];
        GltfSkin gs;
        gs.name = std::string(skin.name.data, skin.name.length);
        const ufbx_matrix n2g = ufbx_matrix_invert(&g2n);
        for (std::size_t c = 0; c < skin.clusters.count; ++c) {
            const ufbx_skin_cluster& cl = *skin.clusters.data[c];
            std::uint32_t joint = 0;
            if (cl.bone_node) joint = node_ids.at(cl.bone_node);
            gs.joints.push_back(joint);
            const ufbx_matrix ibm = ufbx_matrix_mul(&cl.geometry_to_bone, &n2g);
            gs.inverse_bind.push_back(to_gltf(ibm));
        }
        out.nodes[static_cast<std::size_t>(node_index)].skin = static_cast<int>(out.skins.size());
        out.skins.push_back(std::move(gs));
    }

    std::map<const ufbx_node*, std::uint32_t> node_ids;

    // a node's local transform; a top-level node's with the root's change of axes and units in it
    ufbx_transform top(const ufbx_node* n, const ufbx_transform& t) const {
        if (!s.root_node || (n->parent && !n->parent->is_root)) return t;
        const ufbx_matrix m = ufbx_transform_to_matrix(&t);
        const ufbx_matrix r = ufbx_matrix_mul(&s.root_node->node_to_parent, &m);
        return ufbx_matrix_to_transform(&r);
    }

    // every animation stack, sampled 30 times a second, for the nodes whose transform changes in it
    void clips() {
        constexpr std::size_t kMaxValues = 40'000'000;  // floats over all clips: a hostile file's hours of keys stop here
        std::size_t values = 0;
        for (std::size_t a = 0; a < s.anim_stacks.count; ++a) {
            const ufbx_anim_stack& stack = *s.anim_stacks.data[a];
            GltfAnimation clip;
            clip.name = std::string(stack.name.data, stack.name.length);
            const double begin = stack.time_begin, end = std::max(stack.time_end, stack.time_begin);
            if (!std::isfinite(begin) || !std::isfinite(end) || end - begin > 3600) throw MessageError({L("An animation of the model is longer than an hour."), {}});
            const std::size_t frames = static_cast<std::size_t>(std::floor((end - begin) * 30)) + 1;
            std::vector<float> times(frames);
            for (std::size_t f = 0; f < frames; ++f) times[f] = static_cast<float>(f / 30.0);
            for (auto& [node, index] : node_ids) {
                if ((values += frames * 10) > kMaxValues) throw MessageError({L("The model's animations are too long to read."), {}});
                GltfChannel tr, ro, sc;
                tr.node = ro.node = sc.node = static_cast<int>(index);
                tr.path = GltfChannel::Path::Translation, ro.path = GltfChannel::Path::Rotation, sc.path = GltfChannel::Path::Scale;
                tr.times = ro.times = sc.times = times;
                bool moves = false;
                ufbx_transform first{};
                for (std::size_t f = 0; f < frames; ++f) {
                    const ufbx_transform t = top(node, ufbx_evaluate_transform(stack.anim, node, begin + f / 30.0));
                    if (!f) first = t;
                    moves |= std::abs(t.translation.x - first.translation.x) + std::abs(t.translation.y - first.translation.y) + std::abs(t.translation.z - first.translation.z) +
                                 std::abs(t.rotation.x - first.rotation.x) + std::abs(t.rotation.y - first.rotation.y) + std::abs(t.rotation.z - first.rotation.z) +
                                 std::abs(t.rotation.w - first.rotation.w) + std::abs(t.scale.x - first.scale.x) + std::abs(t.scale.y - first.scale.y) + std::abs(t.scale.z - first.scale.z) > 1e-6;
                    tr.values.insert(tr.values.end(), {finite(t.translation.x), finite(t.translation.y), finite(t.translation.z)});
                    ro.values.insert(ro.values.end(), {finite(t.rotation.x), finite(t.rotation.y), finite(t.rotation.z), finite(t.rotation.w)});
                    sc.values.insert(sc.values.end(), {finite(t.scale.x), finite(t.scale.y), finite(t.scale.z)});
                }
                if (!moves) {
                    values -= frames * 10;
                    continue;
                }
                clip.channels.push_back(std::move(tr));
                clip.channels.push_back(std::move(ro));
                clip.channels.push_back(std::move(sc));
            }
            if (!clip.channels.empty()) out.clips.push_back(std::move(clip));
        }
    }

    void run() {
        out.generator = std::string(s.metadata.creator.data, s.metadata.creator.length);
        for (std::size_t i = 0; i < s.materials.count; ++i) material(*s.materials.data[i]);
        // every node but the root, parents first (ufbx lists them so)
        for (std::size_t i = 0; i < s.nodes.count; ++i) {
            const ufbx_node* n = s.nodes.data[i];
            if (n->is_root) continue;
            node_ids[n] = static_cast<std::uint32_t>(out.nodes.size());
            GltfNode g;
            g.name = std::string(n->name.data, n->name.length);
            g.local = to_gltf(n->node_to_parent);
            for (float v : g.local)
                if (!std::isfinite(v)) throw MessageError({L("The model holds numbers that are not finite."), {}});
            const ufbx_transform t = top(n, n->local_transform);
            g.rotation = {static_cast<float>(t.rotation.x), static_cast<float>(t.rotation.y), static_cast<float>(t.rotation.z), static_cast<float>(t.rotation.w)};
            g.translation = {static_cast<float>(t.translation.x), static_cast<float>(t.translation.y), static_cast<float>(t.translation.z)};
            g.parent = n->parent && !n->parent->is_root ? static_cast<int>(node_ids.at(n->parent)) : -1;
            out.nodes.push_back(std::move(g));
        }
        // the root's own transform holds the change of axes and units: it goes into its children
        if (s.root_node) {
            const GltfMatrix root = to_gltf(s.root_node->node_to_parent);
            if (root != GltfNode{}.local)
                for (auto& n : out.nodes)
                    if (n.parent < 0) n.local = gltf_mul(root, n.local);
        }
        for (std::size_t i = 0; i < s.nodes.count; ++i) {
            const ufbx_node* n = s.nodes.data[i];
            if (!n->mesh || n->is_root) continue;
            mesh(*n->mesh, *n, static_cast<int>(node_ids.at(n)));
        }
        if (s.nurbs_curves.count || s.nurbs_surfaces.count) note({L("NURBS surfaces and curves are left out: turn them into polygons first."), {}});
        if (s.anim_stacks.count) out.animations = s.anim_stacks.count;
    }
};

GltfFile read_ufbx(std::span<const std::uint8_t> bytes, SceneFormat format, Files* files, const std::filesystem::path& path, bool clips) {
    ufbx_load_opts o{};
    o.target_axes = ufbx_axes_right_handed_y_up;
    o.target_unit_meters = 1;
    o.space_conversion = UFBX_SPACE_CONVERSION_TRANSFORM_ROOT;
    o.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
    o.generate_missing_normals = true;
    o.ignore_animation = !clips;
    o.file_format = format == SceneFormat::Obj ? UFBX_FILE_FORMAT_OBJ : UFBX_FILE_FORMAT_FBX;
    // a small file cannot hold a huge model: caps grow with the input, so a hostile header asks for little
    const std::size_t limit = std::min<std::size_t>(std::size_t(1) << 31, (std::size_t(64) << 20) + bytes.size() * 64);
    o.temp_allocator.memory_limit = limit;
    o.result_allocator.memory_limit = limit;
    o.temp_allocator.allocation_limit = 50'000'000;
    o.result_allocator.allocation_limit = 50'000'000;
    const std::string name = utf8(path);
    o.filename = {name.data(), name.size()};
    struct Opener {
        Files* files;
    } opener{files};
    o.load_external_files = files != nullptr;
    o.ignore_missing_external_files = true;
    // (asked for only when it is there: a model that names no .mtl misses none)
    std::error_code ec;
    o.obj_search_mtl_by_filename = files != nullptr && std::filesystem::exists(std::filesystem::path(path).replace_extension(".mtl"), ec);
    o.open_file_cb.fn = [](void* user, ufbx_stream* stream, const char* p, size_t len, const ufbx_open_file_info*) -> bool {
        auto* f = static_cast<Opener*>(user)->files;
        if (!f) return false;
        const auto found = f->find(std::string(p, len), false);
        if (found.empty()) return false;
        try {
            auto bytes = read_capped(found, 256u << 20);
            ufbx_open_memory_opts mo{};
            ufbx_error err{};
            return ufbx_open_memory(stream, bytes.data(), bytes.size(), &mo, &err);  // (copies the bytes)
        } catch (const Error&) {
            return false;
        }
    };
    o.open_file_cb.user = &opener;
    ufbx_error err{};
    UfbxScene scene;
    scene.scene = ufbx_load_memory(bytes.data(), bytes.size(), &o, &err);
    if (!scene.scene) {
        char text[512];
        ufbx_format_error(text, sizeof text, &err);
        std::string why(text);
        std::replace(why.begin(), why.end(), '\n', ' ');
        throw MessageError({L("The model cannot be read: %1"), {why.substr(0, 300)}});
    }
    Converter c{*scene.scene, files, {}, {}, 0, 0, {}};
    c.run();
    if (clips) c.clips();
    return std::move(c.out);
}

// pictures beside the model, by the words in their names, for materials that name none
void find_textures(GltfFile& g, Files& files, const std::string& model) {
    auto words = [](std::string s) {
        s = lower(std::move(s));
        std::string out;
        for (char c : s) out += std::isalnum(static_cast<unsigned char>(c)) ? c : ' ';
        return " " + out + " ";
    };
    auto picture = [](const std::filesystem::path& p) {
        const auto e = lower(utf8(p.extension()));
        return e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".tga" || e == ".bmp";
    };
    struct Slot {
        int GltfMaterial::*field;
        std::vector<const char*> keys;
    };
    const std::vector<Slot> slots = {
        {&GltfMaterial::base_image, {"basecolor", "base color", "albedo", "diffuse", "diff", "color", "col"}},
        {&GltfMaterial::normal_image, {"normal", "nrm", "norm", "nor"}},
        {&GltfMaterial::roughness_image, {"roughness", "rough"}},
        {&GltfMaterial::metallic_image, {"metallic", "metalness", "metal"}},
        {&GltfMaterial::occlusion_image, {"occlusion", "ambientocclusion", "ao"}},
        {&GltfMaterial::emissive_image, {"emissive", "emission", "glow"}},
    };
    const auto& all = files.all();
    for (auto& m : g.materials) {
        const std::string family = lower(m.name);
        for (auto& slot : slots) {
            if (m.*slot.field >= 0) continue;
            std::filesystem::path best, only;
            int best_score = 0, loose = 0;
            for (auto& p : all) {
                if (!picture(p)) continue;
                const std::string stem = words(utf8(p.stem()));
                int score = 0;
                for (std::size_t k = 0; k < slot.keys.size() && !score; ++k)
                    if (stem.find(" " + std::string(slot.keys[k]) + " ") != std::string::npos ||
                        lower(utf8(p.stem())).ends_with(slot.keys[k])) score = 10 - static_cast<int>(k);
                if (!score) continue;
                // named after the material or the model, as exporters and texture painters name them; a picture named
                // after neither counts only when it is the one such picture beside a model with one material
                const std::string compact = lower(utf8(p.stem()));
                if ((!family.empty() && compact.find(family) != std::string::npos) || (g.materials.size() == 1 && !model.empty() && compact.find(model) != std::string::npos)) score += 100;
                else if (p.parent_path() == files.folder && g.materials.size() == 1) {
                    ++loose, only = p;
                    continue;
                } else {
                    continue;
                }
                if (score > best_score) best_score = score, best = p;
            }
            if (best.empty() && loose == 1) best = only;
            if (best.empty()) continue;
            GltfImage img;
            img.name = utf8(best.filename());
            img.bytes = files.picture(best);
            m.*slot.field = static_cast<int>(g.images.size());
            if (slot.field == &GltfMaterial::emissive_image && m.emissive == std::array<float, 3>{}) m.emissive = {1, 1, 1};
            g.images.push_back(std::move(img));
            g.notes.push_back({L("Picture %1 found beside the model and used for material %2."), {utf8(best.filename()), m.name}});
        }
    }
}

}  // namespace

const char* to_string(SceneFormat f) {
    switch (f) {
    case SceneFormat::Glb: return "glTF Binary";
    case SceneFormat::Gltf: return "glTF";
    case SceneFormat::Fbx: return "FBX";
    case SceneFormat::Obj: return "OBJ";
    case SceneFormat::Xmf: return "XMF";
    case SceneFormat::Component: return "X4 component";
    default: return "unknown";
    }
}

const std::vector<std::string>& scene_extensions() {
    static const std::vector<std::string> e = {".glb", ".gltf", ".fbx", ".obj", ".xmf", ".xml"};
    return e;
}

SceneFormat scene_format(const std::filesystem::path& file, std::span<const std::uint8_t> head) {
    auto starts = [&](std::string_view s) { return head.size() >= s.size() && std::memcmp(head.data(), s.data(), s.size()) == 0; };
    if (starts("glTF")) return SceneFormat::Glb;
    if (starts("Kaydara FBX Binary")) return SceneFormat::Fbx;
    if (starts("XUMF")) return SceneFormat::Xmf;
    const auto e = lower(utf8(file.extension()));
    if (e == ".glb") return SceneFormat::Glb;
    if (e == ".gltf") return SceneFormat::Gltf;
    if (e == ".fbx") return SceneFormat::Fbx;
    if (e == ".obj") return SceneFormat::Obj;
    if (e == ".xmf") return SceneFormat::Xmf;
    if (e == ".xml") return SceneFormat::Component;
    return SceneFormat::Unknown;
}

GltfFile read_scene(const std::filesystem::path& given, const SceneOptions& options) {
    std::error_code ec;
    const auto file = std::filesystem::absolute(given, ec);
    const auto bytes = read_capped(file, kMaxFile);
    const auto format = scene_format(file, bytes);
    if (format == SceneFormat::Unknown)
        throw MessageError({L("%1 is no model X4Kit reads: use .glb, .gltf, .fbx or .obj, or a model of X4: .xmf or its .xml."), {utf8(file.filename())}});
    if (format == SceneFormat::Xmf || format == SceneFormat::Component) return read_x4_scene(file, format, options.game);
    GltfFile g;
    Files files{file.parent_path(), options.allow_outside, &g.notes};
    if (format == SceneFormat::Glb || format == SceneFormat::Gltf) {
        std::vector<Message> notes;
        files.notes = &notes;
        g = read_gltf_file(bytes, &files, options.clips);
        g.notes.insert(g.notes.end(), notes.begin(), notes.end());
        files.notes = &g.notes;
    } else {
        std::vector<Message> notes;
        files.notes = &notes;
        g = read_ufbx(bytes, format, &files, file, options.clips);
        g.notes.insert(g.notes.end(), notes.begin(), notes.end());
        files.notes = &g.notes;
    }
    if (options.find_textures) find_textures(g, files, lower(utf8(file.stem())));
    return g;
}

GltfFile read_scene(std::span<const std::uint8_t> bytes, SceneFormat format, bool clips) {
    if (bytes.size() > kMaxFile) throw Error("scene: file too large");
    switch (format) {
    case SceneFormat::Glb:
    case SceneFormat::Gltf: return read_gltf_file(bytes, nullptr, clips);
    case SceneFormat::Fbx:
    case SceneFormat::Obj: return read_ufbx(bytes, format, nullptr, "model", clips);
    default: throw Error("scene: unknown format");
    }
}

bool scene_has_skeleton(const GltfFile& g) {
    for (auto& m : g.meshes)
        for (auto& p : m.primitives)
            for (float w : p.weights)
                if (w > 0) return !g.skins.empty();
    return false;
}

}  // namespace x4
