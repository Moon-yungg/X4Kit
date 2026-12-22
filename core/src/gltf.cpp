// glTF 2.0 reader and writer (x4/gltf.h). The input comes from other people's programs: every index, count, offset and
// stride is checked before use, and what several primitives share is counted each time against one cap, so that a small
// file cannot ask for gigabytes
#include "x4/gltf.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>

#include <nlohmann/json.hpp>

#include "x4/entity.h"  // L()
#include "x4/error.h"

namespace x4 {
namespace {

using json = nlohmann::json;

constexpr std::size_t kMaxVertices = 4'000'000, kMaxIndices = 12'000'000, kMaxTargetVertices = 60'000'000, kMaxMoved = 12'000'000;
constexpr std::int64_t kMaxOffset = std::int64_t(1) << 40;

std::uint32_t le32(std::span<const std::uint8_t> d, std::size_t at) {
    return std::uint32_t(d[at]) | std::uint32_t(d[at + 1]) << 8 | std::uint32_t(d[at + 2]) << 16 |
           std::uint32_t(d[at + 3]) << 24;
}

const json& member(const json& j, const char* key) {
    static const json none;
    if (!j.is_object()) return none;
    auto it = j.find(key);
    return it == j.end() ? none : *it;
}

const json& list(const json& j, const char* key) {
    static const json empty = json::array();
    auto& v = member(j, key);
    if (v.is_null()) return empty;
    if (!v.is_array()) throw Error(std::format("gltf: {} is not a list", key));
    return v;
}

// an integer in [0, limit); `def` when absent
std::int64_t integer(const json& j, const char* key, std::int64_t def, std::int64_t limit) {
    auto& v = member(j, key);
    if (v.is_null()) return def;
    const double d = v.is_number() ? v.get<double>() : -1;
    if (!(d >= 0 && d < static_cast<double>(limit)) || d != std::floor(d))
        throw Error(std::format("gltf: {} is out of range", key));
    return static_cast<std::int64_t>(d);
}

int index(const json& j, const char* key, std::size_t count) {
    return static_cast<int>(integer(j, key, -1, static_cast<std::int64_t>(count)));
}

std::size_t element(const json& v, std::size_t count, const char* what) {
    if (!v.is_number_integer() || v.get<std::int64_t>() < 0 || v.get<std::uint64_t>() >= count)
        throw Error(std::format("gltf: {} does not exist", what));
    return v.get<std::size_t>();
}

float number(const json& v) {
    if (!v.is_number()) throw Error("gltf: a number is missing");
    const double d = v.get<double>();
    if (!std::isfinite(d) || std::abs(d) > 1e30) throw Error("gltf: a number is not finite");
    return static_cast<float>(d);
}

float number(const json& j, const char* key, float def) {
    auto& v = member(j, key);
    return v.is_null() ? def : number(v);
}

template <std::size_t N>
std::array<float, N> numbers(const json& j, const char* key, std::array<float, N> def) {
    auto& v = member(j, key);
    if (v.is_null()) return def;
    if (!v.is_array() || v.size() != N) throw Error(std::format("gltf: {} needs {} numbers", key, N));
    for (std::size_t i = 0; i < N; ++i) def[i] = number(v[i]);
    return def;
}

std::string text(const json& j, const char* key) {
    auto& v = member(j, key);
    return v.is_string() ? v.get<std::string>() : std::string();
}

bool flag(const json& j, const char* key) {
    auto& v = member(j, key);
    return v.is_boolean() && v.get<bool>();
}

std::vector<std::uint8_t> base64(std::string_view s) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        return c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
    };
    std::vector<std::uint8_t> out;
    out.reserve(s.size() / 4 * 3 + 3);
    std::uint32_t bits = 0;
    int n = 0;
    for (char c : s) {
        if (c == '=') break;
        const int v = value(c);
        if (v < 0) throw Error("gltf: bad base64 data");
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

// true: the bytes of a "data:...;base64," URI; false: it is a file name
bool data_uri(const std::string& uri, std::vector<std::uint8_t>& out) {
    if (!uri.starts_with("data:")) return false;
    const auto comma = uri.find(',');
    if (comma == uri.npos || uri.substr(0, comma).find(";base64") == uri.npos) throw Error("gltf: unsupported data URI");
    out = base64(std::string_view(uri).substr(comma + 1));
    return true;
}

struct Accessor {
    std::size_t count = 0, comps = 0, size = 0, stride = 0;
    int type = 0;
    bool normalized = false;
    std::span<const std::uint8_t> data;

    double at(std::size_t i, std::size_t c) const {
        const std::uint8_t* p = data.data() + i * stride + c * size;
        double v = 0, max = 1;
        switch (type) {
        case 5120: v = static_cast<std::int8_t>(*p), max = 127; break;
        case 5121: v = *p, max = 255; break;
        case 5122: v = static_cast<std::int16_t>(p[0] | p[1] << 8), max = 32767; break;
        case 5123: v = static_cast<std::uint16_t>(p[0] | p[1] << 8), max = 65535; break;
        case 5125: v = le32({p, 4}, 0), max = 4294967295.0; break;
        default: v = std::bit_cast<float>(le32({p, 4}, 0));
        }
        return normalized && type != 5126 ? std::max(v / max, -1.0) : v;
    }
};

struct Loader {
    json doc;
    std::span<const std::uint8_t> bin;
    std::vector<std::vector<std::uint8_t>> owned;  // buffers from data URIs
    std::vector<std::span<const std::uint8_t>> buffers;
    const GltfFiles* files = nullptr;  // a .gltf's other files; null: one file only
    GltfFile out;
    std::size_t vertices = 0, indices = 0, target_vertices = 0, moved = 0;

    void note(const char* text, std::vector<std::string> args = {}) {
        Message m{text, std::move(args)};
        if (std::none_of(out.notes.begin(), out.notes.end(), [&](auto& n) { return n.str() == m.str(); })) out.notes.push_back(std::move(m));
    }

    std::span<const std::uint8_t> view(std::size_t i, std::size_t* stride = nullptr) {
        auto& v = list(doc, "bufferViews").at(i);
        if (!member(member(v, "extensions"), "EXT_meshopt_compression").is_null())
            throw MessageError({L("The model is compressed: export it without compression."), {}});
        const int b = index(v, "buffer", buffers.size());
        if (b < 0) throw Error("gltf: a buffer view has no buffer");
        const auto buffer = buffers[static_cast<std::size_t>(b)];
        const auto offset = static_cast<std::size_t>(integer(v, "byteOffset", 0, kMaxOffset));
        const auto length = static_cast<std::size_t>(integer(v, "byteLength", 0, kMaxOffset));
        if (offset > buffer.size() || length > buffer.size() - offset)
            throw Error("gltf: a buffer view runs past its buffer");
        if (stride) *stride = static_cast<std::size_t>(integer(v, "byteStride", 0, 253));
        return buffer.subspan(offset, length);
    }

    Accessor accessor(const json& ref, std::size_t comps, const char* what) {
        auto& all = list(doc, "accessors");
        auto& a = all[element(ref, all.size(), what)];
        Accessor r;
        const std::string type = text(a, "type");
        r.comps = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : type == "MAT4" ? 16 : 0;
        if (r.comps != comps) throw Error(std::format("gltf: {} data has the wrong shape", what));
        r.type = static_cast<int>(integer(a, "componentType", 0, 6000));
        r.size = r.type == 5120 || r.type == 5121   ? 1
                 : r.type == 5122 || r.type == 5123 ? 2
                 : r.type == 5125 || r.type == 5126 ? 4
                                                    : 0;
        if (!r.size) throw Error(std::format("gltf: {} data has component type {}", what, r.type));
        r.normalized = flag(a, "normalized");
        r.count = static_cast<std::size_t>(integer(a, "count", 0, std::int64_t(1) << 32));
        const int v = index(a, "bufferView", list(doc, "bufferViews").size());
        if (v < 0) {  // all zero, but for what `sparse` lists
            // (for shape keys only: their length is that of vertices the file has)
            if (!std::string_view(what).starts_with("shape key")) throw Error(std::format("gltf: {} data has no buffer view", what));
            r.stride = 0;
            return r;
        }
        const auto bytes = view(static_cast<std::size_t>(v), &r.stride);
        const std::size_t item = r.comps * r.size;
        if (!r.stride) r.stride = item;
        if (r.stride < item) throw Error(std::format("gltf: {} data overlaps itself", what));
        const auto offset = static_cast<std::size_t>(integer(a, "byteOffset", 0, kMaxOffset));
        if (!r.count) return r;
        if (offset > bytes.size() || (r.count - 1) * r.stride + item > bytes.size() - offset)
            throw Error(std::format("gltf: {} data runs past its buffer", what));
        r.data = bytes.subspan(offset);
        return r;
    }

    std::vector<float> floats(const json& ref, std::size_t comps, std::size_t count, const char* what) {
        const auto a = accessor(ref, comps, what);
        if (a.count != count)
            throw Error(std::format("gltf: {} data has {} entries for {} vertices", what, a.count, count));
        std::vector<float> v(count * comps);
        auto put = [&](const Accessor& from, std::size_t i, std::size_t to) {
            for (std::size_t c = 0; c < comps; ++c) {
                const float f = static_cast<float>(from.at(i, c));
                if (!std::isfinite(f)) throw Error(std::format("gltf: {} data is not finite", what));
                v[to * comps + c] = f;
            }
        };
        if (!a.data.empty())
            for (std::size_t i = 0; i < count; ++i) put(a, i, i);
        const auto& sparse = member(list(doc, "accessors")[ref.get<std::size_t>()], "sparse");
        if (sparse.is_null()) return v;
        // some entries in place of the others (Blender writes shape keys so)
        const auto some = static_cast<std::size_t>(integer(sparse, "count", 0, static_cast<std::int64_t>(count) + 1));
        auto part = [&](const char* key, std::size_t each, int type, bool normalized) {
            const auto& j = member(sparse, key);
            Accessor r;
            r.count = some;
            r.comps = each;
            r.type = type ? type : static_cast<int>(integer(j, "componentType", 0, 6000));
            r.size = r.type == 5120 || r.type == 5121 ? 1 : r.type == 5122 || r.type == 5123 ? 2 : r.type == 5125 || r.type == 5126 ? 4 : 0;
            if (!r.size) throw Error(std::format("gltf: {} data has component type {}", what, r.type));
            r.normalized = normalized;
            r.stride = r.size * each;
            const int view_index = index(j, "bufferView", list(doc, "bufferViews").size());
            if (view_index < 0) throw Error(std::format("gltf: {} data has no buffer view", what));
            const auto bytes = view(static_cast<std::size_t>(view_index));
            const auto offset = static_cast<std::size_t>(integer(j, "byteOffset", 0, kMaxOffset));
            if (offset > bytes.size() || some * r.stride > bytes.size() - offset) throw Error(std::format("gltf: {} data runs past its buffer", what));
            r.data = bytes.subspan(offset);
            return r;
        };
        const auto at = part("indices", 1, 0, false), values = part("values", comps, a.type, a.normalized);
        for (std::size_t i = 0; i < some; ++i) {
            const double to = at.at(i, 0);
            if (!(to >= 0 && to < static_cast<double>(count))) throw Error(std::format("gltf: sparse {} data names no vertex", what));
            put(values, i, static_cast<std::size_t>(to));
        }
        return v;
    }

    void count_indices(std::size_t n) {
        if ((indices += n) > kMaxIndices) throw Error("gltf: more than 4 million triangles");
    }

    void primitive(const json& p, GltfMesh& mesh) {
        const auto mode = integer(p, "mode", 4, 7);
        if (mode < 4) {
            note(L("Points and lines are left out."));
            return;
        }
        if (!member(member(p, "extensions"), "KHR_draco_mesh_compression").is_null())
            throw MessageError({L("The model is compressed: export it without compression."), {}});
        auto& at = member(p, "attributes");
        auto& pos = member(at, "POSITION");
        if (pos.is_null()) return;
        const std::size_t n = accessor(pos, 3, "position").count;
        if ((vertices += n) > kMaxVertices) throw Error("gltf: more than 4 million vertices");
        GltfPrimitive r;
        r.positions = floats(pos, 3, n, "position");
        if (auto& v = member(at, "NORMAL"); !v.is_null()) r.normals = floats(v, 3, n, "normal");
        if (auto& v = member(at, "TANGENT"); !v.is_null()) r.tangents = floats(v, 4, n, "tangent");
        if (auto& v = member(at, "TEXCOORD_0"); !v.is_null()) r.uvs = floats(v, 2, n, "texture coordinate");
        if (auto& v = member(at, "TEXCOORD_1"); !v.is_null()) r.uvs1 = floats(v, 2, n, "texture coordinate");
        if (auto& v = member(at, "COLOR_0"); !v.is_null()) {  // VEC3 or VEC4, floats or normalized integers
            auto& all = list(doc, "accessors");
            const std::size_t comps = text(all[element(v, all.size(), "colour")], "type") == "VEC3" ? 3 : 4;
            const auto c = floats(v, comps, n, "colour");
            r.colors.resize(n * 4);
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t k = 0; k < 4; ++k)  // linear light in the file; the game's tint is sRGB
                    r.colors[i * 4 + k] = static_cast<std::uint8_t>(std::lround(255 * (k == 3 ? (comps == 4 ? std::clamp(c[i * 4 + 3], 0.0f, 1.0f) : 1.0f)
                        : [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1 / 2.4f) - 0.055f; }(c[i * comps + k]))));
        }
        std::vector<Accessor> joints;
        std::vector<std::vector<float>> weights;
        for (int set = 0; set < 4; ++set) {
            auto& j = member(at, std::format("JOINTS_{}", set).c_str());
            auto& w = member(at, std::format("WEIGHTS_{}", set).c_str());
            if (j.is_null() || w.is_null()) break;
            joints.push_back(accessor(j, 4, "joint"));
            if (joints.back().count != n) throw Error("gltf: joint data does not fit the vertices");
            weights.push_back(floats(w, 4, n, "weight"));
        }
        r.influences = static_cast<std::uint32_t>(joints.size() * 4);
        r.joints.resize(n * r.influences);
        r.weights.resize(n * r.influences);
        for (std::size_t s = 0; s < joints.size(); ++s)
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t c = 0; c < 4; ++c) {
                    const std::size_t to = i * r.influences + s * 4 + c;
                    const double j = joints[s].at(i, c);
                    if (!(j >= 0 && j <= 65535) || j != std::floor(j)) throw Error("gltf: a joint number is out of range");
                    r.weights[to] = std::max(0.0f, weights[s][i * 4 + c]);
                    r.joints[to] = static_cast<std::uint16_t>(j);
                }
        std::vector<std::uint32_t> order;
        if (auto& ix = member(p, "indices"); !ix.is_null()) {
            const auto a = accessor(ix, 1, "index");
            if (a.normalized || (a.type != 5121 && a.type != 5123 && a.type != 5125))
                throw Error("gltf: index data has the wrong type");
            count_indices(a.count * (mode == 4 ? 1 : 3));
            order.resize(a.count);
            for (std::size_t i = 0; i < a.count; ++i) {
                order[i] = static_cast<std::uint32_t>(a.at(i, 0));
                if (order[i] >= n) throw Error("gltf: an index names no vertex");
            }
        } else {
            count_indices(n * (mode == 4 ? 1 : 3));
            order.resize(n);
            for (std::size_t i = 0; i < n; ++i) order[i] = static_cast<std::uint32_t>(i);
        }
        if (mode == 4) {
            order.resize(order.size() / 3 * 3);
            r.indices = std::move(order);
        } else {
            for (std::size_t i = 2; i < order.size(); ++i) {  // 5: strip, 6: fan
                const std::uint32_t a = mode == 6 ? order[0] : order[i - 2], b = order[i - 1], c = order[i];
                if (mode == 5 && i % 2) r.indices.insert(r.indices.end(), {b, a, c});
                else r.indices.insert(r.indices.end(), {a, b, c});
            }
        }
        r.material = index(p, "material", out.materials.size());
        for (auto& t : list(p, "targets")) {
            if ((target_vertices += n) > kMaxTargetVertices) throw Error("gltf: too many shape keys for so many vertices");
            GltfTarget out_target;
            const auto& tp = member(t, "POSITION");
            if (!tp.is_null()) {
                const auto dp = floats(tp, 3, n, "shape key");
                std::vector<float> dn, dt;
                if (auto& v = member(t, "NORMAL"); !v.is_null() && !r.normals.empty()) dn = floats(v, 3, n, "shape key normal");
                if (auto& v = member(t, "TANGENT"); !v.is_null() && !r.tangents.empty()) dt = floats(v, 3, n, "shape key tangent");
                for (std::size_t i = 0; i < n; ++i) {
                    if (dp[i * 3] == 0 && dp[i * 3 + 1] == 0 && dp[i * 3 + 2] == 0) continue;
                    if (++moved > kMaxMoved) throw Error("gltf: too many shape keys for so many vertices");
                    out_target.vertices.push_back(static_cast<std::uint32_t>(i));
                    for (std::size_t c = 0; c < 3; ++c) {
                        out_target.positions.push_back(dp[i * 3 + c]);
                        if (!dn.empty()) out_target.normals.push_back(dn[i * 3 + c]);
                        if (!dt.empty()) out_target.tangents.push_back(dt[i * 3 + c]);
                    }
                }
            }
            r.targets.push_back(std::move(out_target));
        }
        mesh.primitives.push_back(std::move(r));
    }

    int texture_image(const json& info) {
        auto& textures = list(doc, "textures");
        const int t = index(info, "index", textures.size());
        if (t < 0) return -1;
        if (integer(info, "texCoord", 0, 1000) != 0)
            note(L("A texture uses a second set of texture coordinates; the first set is used for it instead."));
        if (!member(member(info, "extensions"), "KHR_texture_transform").is_null())
            note(L("Texture offset and scale settings are ignored: apply them to the texture coordinates."));
        return index(textures[static_cast<std::size_t>(t)], "source", out.images.size());
    }

    void read_buffers() {
        auto& all = list(doc, "buffers");
        owned.reserve(all.size());  // (the spans point into it)
        for (std::size_t i = 0; i < all.size(); ++i) {
            const std::string uri = text(all[i], "uri");
            if (uri.empty()) {
                buffers.push_back(i == 0 ? bin : std::span<const std::uint8_t>{});
                continue;
            }
            std::vector<std::uint8_t> b;
            if (!data_uri(uri, b)) {
                if (!files) throw MessageError({L("The model's data is in a second file: export it as one file (glTF Binary, .glb)."), {}});
                b = (*files)(uri);
            }
            owned.push_back(std::move(b));
            buffers.push_back(owned.back());
        }
    }

    void read_images() {
        std::size_t total = 0;
        for (auto& i : list(doc, "images")) {
            GltfImage img;
            img.name = text(i, "name");
            const std::string uri = text(i, "uri");
            if (const int v = index(i, "bufferView", list(doc, "bufferViews").size()); v >= 0) {
                const auto b = view(static_cast<std::size_t>(v));
                if ((total += b.size()) > 1'000'000'000) throw Error("gltf: more than 1 GB of pictures");
                img.bytes.assign(b.begin(), b.end());
            } else if (!uri.empty() && !data_uri(uri, img.bytes) && files) {
                try {
                    img.bytes = (*files)(uri);
                    if ((total += img.bytes.size()) > 1'000'000'000) throw Error("gltf: more than 1 GB of pictures");
                } catch (const MessageError& e) {
                    out.notes.push_back(e.message);
                }
            } else if (!uri.empty() && img.bytes.empty()) {
                note(L("The picture %1 is a second file and is left out: export as one file (glTF Binary, .glb)."), {uri.substr(0, 80)});
            }
            out.images.push_back(std::move(img));
        }
    }

    void read_materials() {
        for (auto& m : list(doc, "materials")) {
            GltfMaterial r;
            r.name = text(m, "name");
            auto& pbr = member(m, "pbrMetallicRoughness");
            r.base_color = numbers(pbr, "baseColorFactor", r.base_color);
            r.metallic = std::clamp(number(pbr, "metallicFactor", 1), 0.0f, 1.0f);
            r.roughness = std::clamp(number(pbr, "roughnessFactor", 1), 0.0f, 1.0f);
            r.emissive = numbers(m, "emissiveFactor", r.emissive);
            r.normal_scale = number(member(m, "normalTexture"), "scale", 1);
            r.base_image = texture_image(member(pbr, "baseColorTexture"));
            r.metal_rough_image = texture_image(member(pbr, "metallicRoughnessTexture"));
            r.normal_image = texture_image(member(m, "normalTexture"));
            r.emissive_image = texture_image(member(m, "emissiveTexture"));
            r.double_sided = flag(m, "doubleSided");
            const std::string alpha = text(m, "alphaMode");
            r.alpha = alpha == "MASK" || alpha == "BLEND";
            r.blend = alpha == "BLEND";
            out.materials.push_back(std::move(r));
        }
    }

    void read_nodes() {
        auto& all = list(doc, "nodes");
        const std::size_t skins = list(doc, "skins").size();
        out.nodes.resize(all.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            GltfNode& r = out.nodes[i];
            r.name = text(all[i], "name");
            r.mesh = index(all[i], "mesh", out.meshes.size());
            r.skin = index(all[i], "skin", skins);
            if (!member(all[i], "matrix").is_null()) {
                r.local = numbers(all[i], "matrix", r.local);
                continue;
            }
            r.rotation = numbers(all[i], "rotation", r.rotation);
            r.translation = numbers(all[i], "translation", r.translation);
            const auto s = r.scale = numbers<3>(all[i], "scale", {1, 1, 1});
            auto [x, y, z, w] = r.rotation;
            if (const float len = std::sqrt(x * x + y * y + z * z + w * w); len > 1e-6f) x /= len, y /= len, z /= len, w /= len;
            r.local = {(1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y + z * w) * s[0], 2 * (x * z - y * w) * s[0], 0,
                       2 * (x * y - z * w) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z + x * w) * s[1], 0,
                       2 * (x * z + y * w) * s[2], 2 * (y * z - x * w) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0,
                       r.translation[0], r.translation[1], r.translation[2], 1};
        }
        for (std::size_t i = 0; i < all.size(); ++i)
            for (auto& c : list(all[i], "children")) {
                auto& child = out.nodes[element(c, all.size(), "a child node")];
                if (child.parent >= 0) throw Error("gltf: a node has two parents");
                child.parent = static_cast<int>(i);
            }
        for (auto& g : gltf_global(out))
            for (float v : g)
                if (!std::isfinite(v)) throw Error("gltf: a node's placement is not finite");
    }

    void read_skins() {
        std::size_t total = 0;
        for (auto& s : list(doc, "skins")) {
            GltfSkin r;
            r.name = text(s, "name");
            for (auto& j : list(s, "joints"))
                r.joints.push_back(static_cast<std::uint32_t>(element(j, out.nodes.size(), "a joint's node")));
            r.inverse_bind.assign(r.joints.size(), GltfNode{}.local);
            if (auto& m = member(s, "inverseBindMatrices"); !m.is_null()) {
                const auto a = accessor(m, 16, "bind matrix");
                if (a.type != 5126 || a.count < r.joints.size()) throw Error("gltf: the bind matrices do not fit the joints");
                for (std::size_t i = 0; i < r.joints.size(); ++i)
                    for (std::size_t c = 0; c < 16; ++c) {
                        r.inverse_bind[i][c] = static_cast<float>(a.at(i, c));
                        if (!std::isfinite(r.inverse_bind[i][c])) throw Error("gltf: a bind matrix is not finite");
                    }
            }
            if ((total += r.joints.size()) > 1'000'000) throw Error("gltf: too many joints");
            out.skins.push_back(std::move(r));
        }
        // the largest joint number each mesh uses, once: many nodes may show the same mesh
        std::vector<int> top(out.meshes.size(), -1);
        for (std::size_t m = 0; m < out.meshes.size(); ++m)
            for (auto& p : out.meshes[m].primitives)
                for (std::size_t i = 0; i < p.joints.size(); ++i)
                    if (p.weights[i] > 0) top[m] = std::max<int>(top[m], p.joints[i]);
        for (auto& n : out.nodes)
            if (n.mesh >= 0 && n.skin >= 0 &&
                top[static_cast<std::size_t>(n.mesh)] >= static_cast<int>(out.skins[static_cast<std::size_t>(n.skin)].joints.size()))
                throw Error("gltf: a vertex is weighted to a joint its skin lacks");
    }

    // keys as straight lines: a step gets a key just before the next one, a curve is cut into pieces of 1/60 s
    void read_animations() {
        std::size_t total = 0;
        auto count = [&](std::size_t n) {
            if ((total += n) > 30'000'000) throw Error("gltf: the animations have too many keys");
        };
        for (auto& a : list(doc, "animations")) {
            GltfAnimation clip;
            clip.name = text(a, "name");
            const auto& samplers = list(a, "samplers");
            for (auto& c : list(a, "channels")) {
                GltfChannel r;
                const auto& target = member(c, "target");
                r.node = index(target, "node", out.nodes.size());
                const std::string path = text(target, "path");
                if (r.node < 0) continue;  // (an extension's target)
                using Path = GltfChannel::Path;
                if (path == "translation") r.path = Path::Translation;
                else if (path == "rotation") r.path = Path::Rotation;
                else if (path == "scale") r.path = Path::Scale;
                else if (path == "weights") r.path = Path::Weights;
                else continue;
                std::size_t comps = r.path == Path::Rotation ? 4 : 3;
                if (r.path == Path::Weights) {
                    const int m = out.nodes[static_cast<std::size_t>(r.node)].mesh;
                    comps = m < 0 ? 0 : out.meshes[static_cast<std::size_t>(m)].targets.size();
                    if (!comps) continue;
                }
                const int s = index(c, "sampler", samplers.size());
                if (s < 0) throw Error("gltf: an animation channel has no data");
                const auto& sampler = samplers[static_cast<std::size_t>(s)];
                const std::string how = text(sampler, "interpolation");
                const bool cubic = how == "CUBICSPLINE", step = how == "STEP";
                const auto time = accessor(member(sampler, "input"), 1, "key time");
                const std::size_t n = time.count, each = comps * (cubic ? 3 : 1);
                if (!n) continue;
                count(n * (each + 1));
                std::vector<float> times(n), values;
                for (std::size_t i = 0; i < n; ++i) {
                    times[i] = static_cast<float>(time.at(i, 0));
                    if (!std::isfinite(times[i]) || times[i] < 0 || times[i] > 36000 || (i && times[i] < times[i - 1])) throw Error("gltf: an animation's key times are out of order");
                }
                if (r.path == Path::Weights) values = floats(member(sampler, "output"), 1, n * each, "shape key animation");
                else values = floats(member(sampler, "output"), comps, n * (cubic ? 3 : 1), "animation key");
                if (!cubic && !step) {
                    r.times = std::move(times);
                    r.values = std::move(values);
                } else {
                    auto put = [&](double t, auto&& value) {
                        count(comps + 1);
                        r.times.push_back(static_cast<float>(t));
                        for (std::size_t k = 0; k < comps; ++k) r.values.push_back(static_cast<float>(value(k)));
                    };
                    for (std::size_t i = 0; i < n; ++i) {
                        auto at = [&](std::size_t key, std::size_t part, std::size_t k) { return static_cast<double>(values[key * each + (cubic ? part * comps : 0) + k]); };
                        put(times[i], [&](std::size_t k) { return at(i, 1, k); });
                        if (i + 1 == n) break;
                        const double dt = static_cast<double>(times[i + 1]) - times[i];
                        if (step) {
                            if (dt > 2e-4) put(times[i + 1] - 1e-4, [&](std::size_t k) { return at(i, 1, k); });
                            continue;
                        }
                        const int pieces = static_cast<int>(std::min(2000.0, std::ceil(dt * 60)));
                        for (int p = 1; p < pieces; ++p) {
                            const double u = static_cast<double>(p) / pieces, u2 = u * u, u3 = u2 * u;
                            put(times[i] + dt * u, [&](std::size_t k) {
                                return (2 * u3 - 3 * u2 + 1) * at(i, 1, k) + dt * (u3 - 2 * u2 + u) * at(i, 2, k) + (3 * u2 - 2 * u3) * at(i + 1, 1, k) + dt * (u3 - u2) * at(i + 1, 0, k);
                            });
                        }
                    }
                }
                clip.channels.push_back(std::move(r));
            }
            out.clips.push_back(std::move(clip));
        }
    }

    void run(bool clips) {
        const std::string version = text(member(doc, "asset"), "version");
        if (!version.starts_with("2.")) throw Error("gltf: not a glTF 2.0 file");
        out.generator = text(member(doc, "asset"), "generator");
        for (auto& e : list(doc, "extensionsRequired")) {
            const std::string x = e.is_string() ? e.get<std::string>() : "";
            if (x == "KHR_draco_mesh_compression" || x == "EXT_meshopt_compression")
                throw MessageError({L("The model is compressed: export it without compression."), {}});
            if (x != "KHR_mesh_quantization" && !x.starts_with("KHR_materials_") && x != "KHR_texture_transform")
                throw Error("gltf: needs the extension " + x.substr(0, 60));
        }
        read_buffers();
        read_images();
        read_materials();
        for (auto& m : list(doc, "meshes")) {
            GltfMesh r;
            r.name = text(m, "name");
            for (auto& p : list(m, "primitives")) primitive(p, r);
            std::size_t targets = 0;
            for (auto& p : r.primitives) targets = std::max(targets, p.targets.size());
            const auto& names = list(member(m, "extras"), "targetNames");
            for (std::size_t i = 0; i < targets; ++i)
                r.targets.push_back(i < names.size() && names[i].is_string() ? names[i].get<std::string>() : std::format("target_{}", i));
            for (auto& p : r.primitives) p.targets.resize(targets);
            out.meshes.push_back(std::move(r));
        }
        read_nodes();
        read_skins();
        out.animations = list(doc, "animations").size();
        if (clips) read_animations();
    }
};

}  // namespace

GltfMatrix gltf_mul(const GltfMatrix& a, const GltfMatrix& b) {
    GltfMatrix r{};
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 4; ++k)
            for (int j = 0; j < 4; ++j) r[c * 4 + k] += a[j * 4 + k] * b[c * 4 + j];
    return r;
}

std::vector<GltfMatrix> gltf_global(const GltfFile& g) {
    std::vector<GltfMatrix> out(g.nodes.size());
    std::vector<char> state(g.nodes.size(), 0);  // 1: on the current path, 2: done
    std::vector<std::size_t> path;
    for (std::size_t start = 0; start < g.nodes.size(); ++start) {
        for (std::size_t i = start; state[i] != 2;) {
            if (state[i] == 1) throw Error("gltf: the node tree has a cycle");
            state[i] = 1;
            path.push_back(i);
            if (g.nodes[i].parent < 0) break;
            i = static_cast<std::size_t>(g.nodes[i].parent);
        }
        for (; !path.empty(); path.pop_back()) {
            const auto& n = g.nodes[path.back()];
            out[path.back()] = n.parent < 0 ? n.local : gltf_mul(out[static_cast<std::size_t>(n.parent)], n.local);
            state[path.back()] = 2;
        }
    }
    return out;
}

GltfFile read_gltf(std::span<const std::uint8_t> file, bool clips) { return read_gltf(file, GltfFiles{}, clips); }

GltfFile read_gltf(std::span<const std::uint8_t> file, const GltfFiles& files, bool clips) {
    std::span<const std::uint8_t> head = file;
    Loader l;
    if (files) l.files = &files;
    if (file.size() >= 12 && std::memcmp(file.data(), "glTF", 4) == 0) {
        if (le32(file, 4) != 2) throw Error(std::format("gltf: version {} (2 expected)", le32(file, 4)));
        head = {};
        for (std::size_t at = 12; at + 8 <= file.size();) {
            const std::uint32_t size = le32(file, at), type = le32(file, at + 4);
            at += 8;
            if (size > file.size() - at) throw Error("gltf: the file is cut off");
            if (type == 0x4e4f534a && head.empty()) head = file.subspan(at, size);         // "JSON"
            else if (type == 0x004e4942 && l.bin.empty()) l.bin = file.subspan(at, size);  // "BIN"
            at += size;
        }
    }
    try {
        l.doc = json::parse(head.begin(), head.end());
        if (!l.doc.is_object()) throw Error("gltf: not a glTF file");
        l.run(clips);
    } catch (const json::exception& e) {
        throw Error(std::string("gltf: not a glTF file, or damaged: ") + e.what());
    }
    return std::move(l.out);
}

std::vector<std::uint8_t> write_glb(const GltfFile& g) {
    static_assert(std::endian::native == std::endian::little);
    std::vector<std::uint8_t> bin;
    json views = json::array(), accessors = json::array();
    auto view = [&](const void* data, std::size_t size, int target) {
        bin.resize((bin.size() + 3) / 4 * 4);
        json v{{"buffer", 0}, {"byteOffset", bin.size()}, {"byteLength", size}};
        if (target) v["target"] = target;
        auto* p = static_cast<const std::uint8_t*>(data);
        bin.insert(bin.end(), p, p + size);
        views.push_back(std::move(v));
        return views.size() - 1;
    };
    auto add = [&]<class T>(const std::vector<T>& v, std::size_t comps, const char* type, int component, int target) {
        json a{{"componentType", component}, {"count", v.size() / comps}, {"type", type}};
        a["bufferView"] = view(v.data(), v.size() * sizeof(T), target);
        accessors.push_back(std::move(a));
        return accessors.size() - 1;
    };

    json nodes = json::array(), roots = json::array();
    for (auto& n : g.nodes) {
        json j{{"name", n.name}, {"rotation", n.rotation}, {"translation", n.translation}};
        if (n.mesh >= 0) j["mesh"] = n.mesh;
        if (n.skin >= 0) j["skin"] = n.skin;
        nodes.push_back(std::move(j));
    }
    for (std::size_t i = 0; i < g.nodes.size(); ++i) {
        if (g.nodes[i].parent < 0) roots.push_back(i);
        else nodes.at(static_cast<std::size_t>(g.nodes[i].parent))["children"].push_back(i);
    }

    json meshes = json::array();
    for (auto& m : g.meshes) {
        json prims = json::array();
        for (auto& p : m.primitives) {
            json at = json::object();
            at["POSITION"] = add(p.positions, 3, "VEC3", 5126, 34962);
            std::array<float, 3> lo, hi;  // the format asks for the bounds of positions
            lo.fill(std::numeric_limits<float>::max());
            hi.fill(std::numeric_limits<float>::lowest());
            for (std::size_t i = 0; i < p.positions.size(); ++i) {
                lo[i % 3] = std::min(lo[i % 3], p.positions[i]);
                hi[i % 3] = std::max(hi[i % 3], p.positions[i]);
            }
            accessors.back()["min"] = lo;
            accessors.back()["max"] = hi;
            if (!p.normals.empty()) at["NORMAL"] = add(p.normals, 3, "VEC3", 5126, 34962);
            if (!p.tangents.empty()) at["TANGENT"] = add(p.tangents, 4, "VEC4", 5126, 34962);
            if (!p.uvs.empty()) at["TEXCOORD_0"] = add(p.uvs, 2, "VEC2", 5126, 34962);
            if (p.influences == 4) {
                at["JOINTS_0"] = add(p.joints, 4, "VEC4", 5123, 34962);
                at["WEIGHTS_0"] = add(p.weights, 4, "VEC4", 5126, 34962);
            }
            json targets = json::array();
            for (auto& t : p.targets) {
                // only what moves: indices and values
                json one = json::object();
                auto some = [&](const char* key, const std::vector<float>& v, bool bounds) {
                    json a{{"componentType", 5126}, {"count", p.vertex_count()}, {"type", "VEC3"}};
                    std::array<float, 3> low{}, high{};
                    if (!t.vertices.empty()) {
                        a["sparse"]["count"] = t.vertices.size();
                        a["sparse"]["indices"] = {{"componentType", 5125}, {"bufferView", view(t.vertices.data(), t.vertices.size() * 4, 0)}};
                        a["sparse"]["values"]["bufferView"] = view(v.data(), v.size() * 4, 0);
                        if (t.vertices.size() == p.vertex_count()) low = high = {v[0], v[1], v[2]};
                        for (std::size_t i = 0; i < v.size(); ++i) low[i % 3] = std::min(low[i % 3], v[i]), high[i % 3] = std::max(high[i % 3], v[i]);
                    }
                    if (bounds) a["min"] = low, a["max"] = high;
                    accessors.push_back(std::move(a));
                    one[key] = accessors.size() - 1;
                };
                some("POSITION", t.positions, true);
                if (!t.normals.empty()) some("NORMAL", t.normals, false);
                if (!t.tangents.empty()) some("TANGENT", t.tangents, false);
                targets.push_back(std::move(one));
            }
            json j = json::object();
            if (!targets.empty()) j["targets"] = std::move(targets);
            j["attributes"] = std::move(at);
            j["indices"] = add(p.indices, 1, "SCALAR", 5125, 34963);
            if (p.material >= 0) j["material"] = p.material;
            prims.push_back(std::move(j));
        }
        json j = json::object();
        j["name"] = m.name;
        j["primitives"] = std::move(prims);
        if (!m.targets.empty()) j["extras"]["targetNames"] = m.targets;
        meshes.push_back(std::move(j));
    }

    json doc = json::object();
    doc["asset"]["version"] = "2.0";
    doc["asset"]["generator"] = g.generator.empty() ? "X4Kit" : g.generator;
    doc["scene"] = 0;
    doc["scenes"] = json::array({json::object()});
    if (!roots.empty()) doc["scenes"][0]["nodes"] = roots;
    if (!nodes.empty()) doc["nodes"] = std::move(nodes);
    if (!meshes.empty()) doc["meshes"] = std::move(meshes);
    for (auto& s : g.skins) {
        std::vector<float> m;
        for (auto& b : s.inverse_bind) m.insert(m.end(), b.begin(), b.end());
        json j = json::object();
        j["name"] = s.name;
        j["joints"] = s.joints;
        j["inverseBindMatrices"] = add(m, 16, "MAT4", 5126, 0);
        doc["skins"].push_back(std::move(j));
    }
    for (auto& a : g.clips) {
        json samplers = json::array(), channels = json::array();
        for (auto& c : a.channels) {
            if (c.times.empty() || c.node < 0) continue;
            const char* const names[] = {"translation", "rotation", "scale", "weights"};
            json s = json::object(), j = json::object();
            s["input"] = add(c.times, 1, "SCALAR", 5126, 0);
            accessors.back()["min"] = json::array({c.times.front()});  // (the format asks for them)
            accessors.back()["max"] = json::array({c.times.back()});
            const bool turn = c.path == GltfChannel::Path::Rotation, weights = c.path == GltfChannel::Path::Weights;
            s["output"] = add(c.values, weights ? 1 : turn ? 4 : 3, weights ? "SCALAR" : turn ? "VEC4" : "VEC3", 5126, 0);
            s["interpolation"] = "LINEAR";
            j["sampler"] = samplers.size();
            j["target"] = {{"node", c.node}, {"path", names[static_cast<int>(c.path)]}};
            samplers.push_back(std::move(s));
            channels.push_back(std::move(j));
        }
        if (channels.empty()) continue;
        json j = json::object();
        j["name"] = a.name;
        j["samplers"] = std::move(samplers);
        j["channels"] = std::move(channels);
        doc["animations"].push_back(std::move(j));
    }
    for (std::size_t i = 0; i < g.images.size(); ++i) {
        auto& b = g.images[i].bytes;
        json j = json::object();
        j["name"] = g.images[i].name;
        j["mimeType"] = b.size() > 2 && b[0] == 0xff && b[1] == 0xd8 ? "image/jpeg" : "image/png";
        j["bufferView"] = view(b.data(), b.size(), 0);
        doc["images"].push_back(std::move(j));
        doc["textures"].push_back({{"source", i}});
    }
    for (auto& m : g.materials) {
        json j = json::object();
        j["name"] = m.name;
        auto& pbr = j["pbrMetallicRoughness"];
        pbr["baseColorFactor"] = m.base_color;
        pbr["metallicFactor"] = m.metallic;
        pbr["roughnessFactor"] = m.roughness;
        if (m.base_image >= 0) pbr["baseColorTexture"]["index"] = m.base_image;
        if (m.metal_rough_image >= 0) pbr["metallicRoughnessTexture"]["index"] = m.metal_rough_image;
        if (m.normal_image >= 0) j["normalTexture"]["index"] = m.normal_image;
        if (m.normal_image >= 0) j["normalTexture"]["scale"] = m.normal_scale;
        if (m.emissive_image >= 0) j["emissiveTexture"]["index"] = m.emissive_image;
        j["emissiveFactor"] = m.emissive;
        if (m.double_sided) j["doubleSided"] = true;
        if (m.blend) j["alphaMode"] = "BLEND";
        else if (m.alpha) j["alphaMode"] = "MASK";
        doc["materials"].push_back(std::move(j));
    }
    bin.resize((bin.size() + 3) / 4 * 4);
    if (!views.empty()) doc["bufferViews"] = std::move(views);
    if (!accessors.empty()) doc["accessors"] = std::move(accessors);
    if (!bin.empty()) doc["buffers"].push_back({{"byteLength", bin.size()}});

    std::string head = doc.dump(-1, ' ', false, json::error_handler_t::replace);  // (names come from game files)
    head.resize((head.size() + 3) / 4 * 4, ' ');
    const std::size_t total = 12 + 8 + head.size() + (bin.empty() ? 0 : 8 + bin.size());
    if (total > 0xffffffffu) throw Error("gltf: the file would be larger than 4 GB");
    std::vector<std::uint8_t> out;
    out.reserve(total);
    auto u32 = [&](std::size_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    out.insert(out.end(), {'g', 'l', 'T', 'F'});
    u32(2);
    u32(total);
    u32(head.size());
    u32(0x4e4f534a);
    out.insert(out.end(), head.begin(), head.end());
    if (!bin.empty()) {
        u32(bin.size());
        u32(0x004e4942);
        out.insert(out.end(), bin.begin(), bin.end());
    }
    return out;
}

}  // namespace x4
