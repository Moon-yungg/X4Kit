#include "models.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "x4/catalog.h"
#include "x4/character.h"
#include "x4/effect.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/icons.h"
#include "x4/material.h"
#include "x4/mesh.h"
#include "x4/model.h"
#include "x4/station.h"
#include "x4/xac.h"
#include "x4/xmf.h"

namespace x4host {

using nlohmann::json;

namespace {

// what one model.mesh answer may hold: at the limit 144 MB of buffers (36 bytes a vertex, 12 a triangle), 192 MB as
// base64 and twice that as the UTF-16 message WebView2 takes. The game's largest components (a pirate station ring:
// 2.6 M vertices, 1.5 M triangles) fit. Above it a coarser LOD is sent, else refused.
constexpr std::size_t kMaxVertices = 3'000'000;
constexpr std::size_t kMaxTriangles = 3'000'000;
// the same part again (a docking bay, a turret, a station's module) only gives a place, which costs no memory, but is drawn
constexpr std::size_t kMaxDrawn = 8'000'000;  // triangles
constexpr int kMaxLod = 3;               // the coarsest LOD the game's components list
constexpr std::size_t kMaxNames = 1000;  // macros of one file, search hits

// what a game view's files say once for every model: read on first use, dropped with the view
struct Shared {
    std::once_flag materials_once, equipment_once, pads_once;
    x4::MaterialLibrary materials;
    std::vector<x4::Equipment> equipment;    // x4::load_equipment
    std::vector<x4::LandingPad> pads;        // x4::load_pads
};

std::shared_ptr<Shared> shared_of(const std::shared_ptr<const x4::GameFs>& game) {
    static std::mutex mutex;
    static std::weak_ptr<const x4::GameFs> owner;
    static std::shared_ptr<Shared> kept;
    std::lock_guard lock(mutex);
    if (owner.lock() != game || !kept) {
        owner = game;
        kept = std::make_shared<Shared>();
    }
    return kept;
}

const x4::MaterialLibrary& materials_of(Shared& s, const x4::GameFs& fs) {
    std::call_once(s.materials_once, [&] {
        try {
            s.materials = x4::MaterialLibrary::load(fs);
        } catch (const x4::Error&) {  // a broken material library costs the look, not the model
        }
    });
    return s.materials;
}

const std::vector<x4::Equipment>& equipment_of(Shared& s, const ModelContext& ctx) {
    std::call_once(s.equipment_once, [&] { s.equipment = x4::load_equipment(*ctx.game, *ctx.index); });
    return s.equipment;
}

std::string base64(const void* data, std::size_t size) {
    static const char* abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    auto* d = static_cast<const std::uint8_t*>(data);
    std::string out((size + 2) / 3 * 4, '=');
    char* o = out.data();
    for (std::size_t i = 0; i < size; i += 3) {
        const std::size_t n = std::min<std::size_t>(3, size - i);
        std::uint32_t v = d[i] << 16 | (n > 1 ? d[i + 1] << 8 : 0) | (n > 2 ? d[i + 2] : 0);
        *o++ = abc[v >> 18];
        *o++ = abc[v >> 12 & 63];
        if (n > 1) *o = abc[v >> 6 & 63];
        ++o;
        if (n > 2) *o = abc[v & 63];
        ++o;
    }
    return out;
}

// the buffers of one answer: in it as base64, or side by side for the page to fetch, each named by its place. As text in
// a message the 100 MB of a carrier took longer than reading it from the game
class Packed {
public:
    explicit Packed(bool lent) : lent_(lent) {}
    template <class T>
    json put(const std::vector<T>& v) {
        const std::size_t size = v.size() * sizeof(T);
        if (!lent_) return base64(v.data(), size);
        const std::size_t at = (bytes_.size() + 3) / 4 * 4;  // (floats are read where they lie)
        bytes_.resize(at + size);
        if (size) std::memcpy(bytes_.data() + at, v.data(), size);
        return {{"at", at}, {"size", size}};
    }
    void send(const ModelContext& ctx, json& answer) {
        if (lent_) answer["buffers"] = ctx.lend(std::move(bytes_));
    }

private:
    bool lent_;
    std::vector<std::uint8_t> bytes_;
};

json bounds_json(const x4::Bounds& b) {
    if (b.empty) return nullptr;
    return {{"min", b.min}, {"max", b.max}};
}

struct TooBig : x4::Error {
    using x4::Error::Error;
};

// Gathers placed meshes into the one buffer set the page draws, exactly as x4::ObjWriter does (z negated for the
// game's left-handed meshes, degenerate triangles left out), so the counts match `x4kit-cli model -o`
// 16-bit float: enough for coordinates that tile a few times, at half the size. NaN and overflow become the largest
std::uint16_t half(float f) {
    std::uint32_t u;
    std::memcpy(&u, &f, 4);
    const std::uint32_t sign = u >> 16 & 0x8000;
    const int e = static_cast<int>(u >> 23 & 0xff) - 112;
    if (e <= 0) return static_cast<std::uint16_t>(sign);  // below 0.00006: nothing
    if (e >= 31) return static_cast<std::uint16_t>(sign | 0x7bff);
    const std::uint32_t rounded = (static_cast<std::uint32_t>(e) << 10 | (u >> 13 & 0x3ff)) + (u >> 12 & 1);
    return static_cast<std::uint16_t>(sign | std::min(rounded, 0x7bffu));
}
constexpr float kNoUv = -30000;  // in `uvs2`: this vertex has no second coordinates

class SceneWriter {
public:
    // `sky`: every further set of coordinates goes along, since a sky's planets and nebulae read up to four
    explicit SceneWriter(bool sky = false) : sky_(sky) {}
    // describes the part it adds in `part`: its index range, material groups, counts and bounds
    // `file`: whose mesh this is, unchanged. A second one of it draws the first one's range: `place` (rigid, game space) says
    // how that one is moved to become this one, `like` which of the answer's parts it is, `index` which this one is
    // `effects`: x4::effect_materials; "solid" are the bounds without the groups that wear them, null when none is left
    void add(const x4::Mesh& m, const x4::Transform& t, bool left_handed, const std::set<std::string>& effects, json& part,
             const std::string& file = {}, std::size_t index = 0) {
        const std::size_t n = m.vertex_count();
        const bool rigid = std::abs(t.rot[0] * t.rot[0] + t.rot[1] * t.rot[1] + t.rot[2] * t.rot[2] + t.rot[3] * t.rot[3] - 1) < 1e-4f;
        if (rigid && !file.empty())
            if (auto it = first_of_.find(file); it != first_of_.end()) return again(it->second, t, left_handed, part);
        if (positions_.size() / 3 + n > kMaxVertices || (indices_.size() + m.indices.size()) / 3 > kMaxTriangles)
            throw TooBig("too large to show");
        const float zs = left_handed ? -1.0f : 1.0f;
        const bool has_n = m.normals.size() == n * 3, has_uv = m.uvs.size() == n * 2;
        const auto base = static_cast<std::uint32_t>(positions_.size() / 3);
        const std::size_t first = indices_.size();
        x4::Bounds b, solid;
        auto finite = [](float f) { return std::isfinite(f) ? f : 0.0f; };  // a broken file must not poison the bounds
        for (std::size_t v = 0; v < n; ++v) {
            auto p = t.apply({m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]});
            p = {finite(p[0]), finite(p[1]), finite(p[2] * zs)};
            b.add(p.data());
            positions_.insert(positions_.end(), p.begin(), p.end());
            std::array<float, 3> d{};
            if (has_n) d = t.rotate({m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]});
            // signed bytes, as the game's files store them; the fourth only aligns
            for (float f : {d[0], d[1], d[2] * zs, 0.0f})
                normals_.push_back(static_cast<std::int8_t>(std::lround(std::clamp(finite(f), -1.0f, 1.0f) * 127)));
            for (int c = 0; c < 2; ++c) uvs_.push_back(has_uv ? finite(m.uvs[v * 2 + c]) : 0.0f);
        }
        // one more set of coordinates: the third, where a hull's dirt lies, or for light the second, of its second picture
        const bool uv1 = m.uvs1.size() == n * 2, uv2 = m.uvs2.size() == n * 2;
        if (sky_)
            for (std::size_t v = 0; v < n; ++v)
                for (auto* set : {&m.uvs1, &m.uvs2, &m.uvs3})
                    for (int c = 0; c < 2; ++c) sky_uvs_.push_back(half(set->size() == n * 2 ? (*set)[v * 2 + c] : kNoUv));
        if (!sky_ && (uv1 || uv2 || !uvs2_.empty())) {
            uvs2_.resize(std::size_t(base) * 2, half(kNoUv));
            const std::size_t at = uvs2_.size();
            if (uv2)
                for (float f : m.uvs2) uvs2_.push_back(half(f));
            else
                uvs2_.resize(at + n * 2, half(kNoUv));
            if (uv1)
                for (auto& g : m.groups)
                    if (x4::is_effect(g, effects))
                        for (std::size_t i = g.first; i < std::min<std::size_t>(std::size_t(g.first) + g.count, m.indices.size()); ++i)
                            if (const std::size_t v = m.indices[i]; v < n)
                                for (int c = 0; c < 2; ++c) uvs2_[at + v * 2 + c] = half(m.uvs1[v * 2 + c]);
        }
        if (uv2)
            for (auto& g : m.groups) laid_.insert(g.material);
        attach(colors_, m.colors, n, base, 255);  // no colours: no tint
        if (m.finish.size() == n * 4) {
            // p2_multimat keeps its finish apart from the masks; the page reads one set for both multimats
            auto masks = m.masks.size() == n * 4 ? m.masks : std::vector<std::uint8_t>(n * 4);
            for (auto& g : m.groups)
                if (g.material.find("p2_multimat") != std::string::npos)
                    for (std::size_t i = g.first; i < std::min<std::size_t>(std::size_t(g.first) + g.count, m.indices.size()); ++i)
                        if (const std::size_t v = m.indices[i]; v < n)
                            std::copy_n(&m.finish[v * 4], 3, &masks[v * 4]);
            attach(masks_, masks, n, base, 0);
        } else {
            attach(masks_, m.masks, n, base, 0);  // no masks: nothing painted, no dirt
        }
        auto groups = m.groups;
        if (groups.empty()) groups.push_back({{}, 0, static_cast<std::uint32_t>(m.indices.size())});
        json out_groups = json::array();
        for (auto& g : groups) {
            const std::size_t group_first = indices_.size();
            const bool effect = x4::is_effect(g, effects);
            used_.insert(g.material);
            const std::size_t end = std::min<std::size_t>(std::size_t(g.first) + g.count, m.indices.size());
            for (std::size_t i = g.first; i + 3 <= end; i += 3) {
                const std::uint32_t f[3] = {m.indices[i], m.indices[i + 1], m.indices[i + 2]};
                if (f[0] >= n || f[1] >= n || f[2] >= n) continue;
                if (f[0] == f[1] || f[1] == f[2] || f[0] == f[2]) continue;
                for (auto k : f) {
                    indices_.push_back(base + k);
                    if (!effect) solid.add(&positions_[(base + k) * std::size_t(3)]);
                }
            }
            out_groups.push_back({{"material", g.material}, {"first", group_first}, {"count", indices_.size() - group_first}, {"effect", effect}});
        }
        // material ranges may overlap in a broken file: the check above only covers what the file's index buffer holds
        if (indices_.size() / 3 > kMaxTriangles) throw TooBig("too large to show");
        count_drawn(indices_.size() - first);
        no_normals_ |= !has_n && n > 0;
        if (!b.empty) {
            bounds_.add(b.min.data());
            bounds_.add(b.max.data());
        }
        part["first"] = first;
        part["count"] = indices_.size() - first;
        part["vertices"] = n;
        part["triangles"] = (indices_.size() - first) / 3;
        part["groups"] = std::move(out_groups);
        part["bounds"] = bounds_json(b);
        part["solid"] = bounds_json(solid);
        if (rigid && !file.empty()) first_of_[file] = {part, t, base, n, index};
    }

    json result(const ModelContext& ctx, json parts) const {
        Packed out(bool(ctx.lend));
        json r = {{"positions", out.put(positions_)},
                {"normals", no_normals_ ? json(nullptr) : out.put(normals_)},  // null: the page computes them
                {"uvs", out.put(uvs_)},
                {"uvs2", uvs2_.empty() ? json(nullptr) : out.put(uvs2_)},
                {"skyUvs", sky_uvs_.empty() ? json(nullptr) : out.put(sky_uvs_)},
                {"colors", colors_.empty() ? json(nullptr) : out.put(colors_)},
                {"masks", masks_.empty() ? json(nullptr) : out.put(masks_)},
                {"indices", out.put(indices_)},
                {"vertices", positions_.size() / 3},
                {"triangles", indices_.size() / 3},
                {"bounds", bounds_json(bounds_)},
                {"parts", std::move(parts)}};
        out.send(ctx, r);
        return r;
    }

    const std::set<std::string>& materials() const { return used_; }
    const std::set<std::string>& laid() const { return laid_; }  // those on a mesh with a third set of coordinates

private:
    struct First {
        json part;
        x4::Transform at;
        std::size_t base, vertices, index;
    };
    void again(const First& f, const x4::Transform& t, bool left_handed, json& part) {
        count_drawn(f.part["count"].get<std::size_t>());
        const auto to = t * f.at.inverse();
        const float zs = left_handed ? -1.0f : 1.0f;
        std::vector<float> moved;
        moved.reserve(f.vertices * 3);
        x4::Bounds b, solid;
        for (std::size_t v = f.base; v < f.base + f.vertices; ++v) {
            auto p = to.apply({positions_[v * 3], positions_[v * 3 + 1], positions_[v * 3 + 2] * zs});
            p[2] *= zs;
            b.add(p.data());
            moved.insert(moved.end(), p.begin(), p.end());
        }
        for (auto& g : f.part["groups"])
            if (!g["effect"].get<bool>())
                for (std::size_t i = g["first"], end = i + g["count"].get<std::size_t>(); i < end; ++i) solid.add(&moved[(indices_[i] - f.base) * 3]);
        if (!b.empty) {
            bounds_.add(b.min.data());
            bounds_.add(b.max.data());
        }
        for (auto key : {"first", "count", "vertices", "triangles", "groups"}) part[key] = f.part[key];
        part["bounds"] = bounds_json(b);
        part["solid"] = bounds_json(solid);
        part["like"] = f.index;
        part["place"] = {{"at", to.pos}, {"turn", to.rot}};
    }
    void count_drawn(std::size_t indices) {
        if ((drawn_ += indices / 3) > kMaxDrawn) throw TooBig("too large to show");
    }

    // four bytes a vertex; a buffer starts with the first mesh that has any, filled up for those before it
    static void attach(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& in, std::size_t n, std::size_t before,
                       std::uint8_t fill) {
        const bool has = in.size() == n * 4;
        if (!has && out.empty()) return;
        out.resize(before * 4, fill);
        if (has) out.insert(out.end(), in.begin(), in.end());
        else out.resize((before + n) * 4, fill);
    }

    std::vector<float> positions_, uvs_;
    std::vector<std::int8_t> normals_;
    std::vector<std::uint8_t> colors_, masks_;
    bool sky_ = false;
    std::vector<std::uint16_t> sky_uvs_;  // three pairs a vertex, kNoUv where the mesh has no such set
    std::vector<std::uint16_t> uvs2_;
    std::set<std::string> used_, laid_;  // material names
    std::vector<std::uint32_t> indices_;
    x4::Bounds bounds_;
    bool no_normals_ = false;
    std::map<std::string, First> first_of_;  // by file
    std::size_t drawn_ = 0;                  // triangles
};

json empty_part(const std::string& name) {
    return {{"name", name}, {"first", 0}, {"count", 0}, {"vertices", 0}, {"triangles", 0}, {"groups", json::array()}, {"bounds", nullptr}, {"solid", nullptr}};
}

// what a request names: a model file, or a macro/component (by name, or as the first one an XML file defines)
struct Target {
    std::string path;                // normalized, empty when only named
    bool file = false;               // path is an .xmf/.xac
    std::string name;                // macro or component
    std::vector<std::string> names;  // every macro/component an XML file defines
};

Target read_target(const ModelContext& ctx, const json& params) {
    Target t;
    t.name = params.value("name", "");
    t.path = x4::normalize_path(params.value("path", ""));
    t.file = t.path.ends_with(".xmf") || t.path.ends_with(".xac");
    if (t.file) return t;
    if (!t.path.empty()) {
        if (!t.path.ends_with(".xml")) throw x4::Error("not a model file: " + t.path);
        auto doc = x4::read_index_file(*ctx.game, t.path);
        auto root = doc->document_element();
        const std::string kind = root.name();
        auto take = [&](const pugi::xml_node& n) {
            std::string name = n.attribute("name").as_string();
            if (!name.empty() && t.names.size() < kMaxNames) t.names.push_back(std::move(name));
        };
        if (kind == "macros" || kind == "components")
            for (auto n : root.children(kind == "macros" ? "macro" : "component")) take(n);
        else if (kind == "macro" || kind == "component")
            take(root);
        if (t.name.empty()) {
            if (t.names.empty()) throw x4::Error("no macro or component in " + t.path);
            t.name = t.names.front();
        }
    }
    if (t.name.empty()) throw x4::Error("a model request needs a name or a path");
    return t;
}

// the file the game takes at the path, as load_model and x4kit-cli mesh read them
const x4::FileRef& model_file(const x4::GameFs& fs, const std::string& path) {
    auto* vf = fs.find(path);
    if (!vf || (vf->patches.empty() && !vf->base)) throw x4::Error("not in the game files: " + path);
    return vf->base ? *vf->base : vf->patches.back();
}

std::string stem(const std::string& path) {
    auto slash = path.rfind('/');
    auto name = path.substr(slash == std::string::npos ? 0 : slash + 1);
    return name.substr(0, name.rfind('.'));
}

// how the page is to draw a material: `kind`, the textures it needs and the values its shader reads (docs/formats/xmf.md,
// "Materials"). Unknown names are left out: those parts stay plain
json materials_json(const x4::MaterialLibrary& lib, const SceneWriter& w, bool actor = false, bool sky = false) {
    json out = json::object();
    for (auto& name : w.materials()) {
        const auto* m = lib.find(name);
        if (!m) continue;
        const auto& shader = m->shader;
        auto has = [&](const char* s) { return shader.find(s) != std::string::npos; };
        const char* kind = "solid";
        if (sky && has("atmosphere_scattering")) kind = "atmosphere";  // (some are ADDITIVE, as light is)
        else if (sky && has("p1_aurora")) kind = "light";
        else if (lib.effects().contains(m->name)) kind = m->blend == "DISTORTION" ? "distortion" : "light";
        else if (has("atmosphere_scattering")) kind = "atmosphere";
        else if (has("p1_planet_") || has("sun_surface")) kind = "planet";
        else if (has("cornea")) kind = "cornea";  // a clear shell over the eye that only reflects
        else if (has("_logo")) kind = "logo";     // both are filled in by the game: its owner's logo, the ship's code
        else if (has("_idcode")) kind = "code";
        else if (has("multimat")) kind = "multimat";
        else if (has("unlit")) kind = "unlit";
        else if (has("projection")) kind = "decal";
        else if (m->blend.starts_with("ALPHA8") || m->blend.starts_with("PREALPHA")) kind = "glass";
        else if (m->blend.starts_with("ALPHA1") || m->blend == "HAIR") kind = "cutout";
        json maps = json::object(), values = json::object(), colors = json::object();
        for (const char* p : {"diffuse_map", "normal_map", "smooth_map", "metal_map", "color_glow_map", "diffuse_detail_map",
                              "color_dirt_map", "diffuse_detail3d_map", "height_map", "normal_detail_map", "diffuse2_map", "uvoffset_map"})
            if (auto f = m->map(p); !f.empty()) maps[p] = f;
        if (std::string_view(kind) == "planet")
            for (const char* p : {"color_height_map", "color_climate_map", "polar_map", "cloudmap_map", "densecloudmap_map"})
                if (auto f = m->map(p); !f.empty()) maps[p] = f;
        if (sky)
            for (const char* p : {"diffuse3_map", "alpha1_map", "alpha2_map", "alpha3_map", "citymap_map", "clouds_mask_map", "clouds_detail_mask_map",
                                  "moisture_map", "water_map", "color_extraglow_map"})
                if (auto f = m->map(p); !f.empty()) maps[p] = f;
        if (has("starfield"))
            if (auto f = m->map("diffuse3_map"); !f.empty()) maps["diffuse3_map"] = f;
        if (w.laid().contains(name))  // the shaders take this layer only where a mesh has the coordinates for it
            if (auto f = m->map("diffuse_paint_map"); !f.empty()) maps["diffuse_paint_map"] = f;
        for (auto& [k, v] : m->values)
            if (!k.starts_with("layer")) values[k] = v;
        for (auto& [k, v] : m->colors) colors[k] = v;
        // characters' normal maps run up the picture, all others down (docs/formats/xac.md, "Tangents")
        if (actor && maps.contains("normal_map") && maps["normal_map"].get<std::string>().find("_bump") == std::string::npos)
            values["normal_up"] = 1;
        out[name] = {{"kind", kind}, {"shader", shader}, {"blend", m->blend}, {"maps", maps}, {"values", values}, {"colors", colors}};
    }
    return out;
}

// textures for the page: {files, size} -> per file {format, levels: [[width, height, bytes]], data} or null. A name
// "layers:<file>" asks for a texture array's average colours. Block-compressed data stays as the file has it
json textures_request(const ModelContext& ctx, const json& params) {
    const auto files = params.value("files", std::vector<std::string>());
    if (files.size() > 64) throw x4::Error("too many textures in one request");
    const auto size = static_cast<std::uint32_t>(std::clamp(params.value("size", 1024), 4, 4096));
    std::vector<json> answers(files.size());
    std::vector<std::vector<std::uint8_t>> pictures(files.size());
    std::atomic<std::size_t> next = 0;
    auto work = [&] {
        for (std::size_t i; (i = next++) < files.size();) {
            try {
                std::string name = files[i];
                const bool layers = name.starts_with("layers:");
                if (layers) name = name.substr(7);
                name = x4::normalize_path(name);
                if (!name.ends_with(".gz") && !name.ends_with(".dds")) continue;
                const auto bytes = ctx.game->read(model_file(*ctx.game, name));
                x4::TextureLevels t;
                if (layers) {
                    auto img = x4::layer_averages(bytes);
                    t.levels.push_back({img.width, img.height, 0, img.rgba.size()});
                    t.data = std::move(img.rgba);
                } else {
                    t = x4::texture_levels(bytes, size);
                }
                json levels = json::array();
                for (auto& l : t.levels) levels.push_back({l.width, l.height, l.size});
                const bool plain = layers || t.format == x4::PixelFormat::Masks;
                answers[i] = {{"format", plain ? "RGBA" : x4::to_string(t.format)}, {"levels", levels}};
                pictures[i] = std::move(t.data);
            } catch (const std::exception&) {
                // a broken texture leaves its place plain; `x4kit-cli texture --check` names it
            }
        }
    };
    {
        std::vector<std::jthread> helpers;
        for (std::size_t t = 1; t < std::min<std::size_t>(4, files.size()); ++t) helpers.emplace_back(work);
        work();
    }
    Packed out(bool(ctx.lend));
    for (std::size_t i = 0; i < files.size(); ++i)
        if (!answers[i].is_null()) answers[i]["data"] = out.put(pictures[i]);
    json r = {{"textures", answers}};
    out.send(ctx, r);
    return r;
}

// an actor's visible meshes: placed by their nodes and turned right-handed, as `x4kit-cli mesh` exports them
void add_actor(SceneWriter& w, const std::vector<std::uint8_t>& bytes, const std::set<std::string>& effects,
               const std::string& slot, const std::string& path, json& parts) {
    auto actor = x4::read_xac(bytes);
    for (auto& m : actor.meshes) {
        if (m.collision) continue;
        auto part = empty_part(m.node < actor.nodes.size() ? actor.nodes[m.node].name : std::string());
        part["slot"] = slot;
        part["file"] = path;
        const auto mesh = x4::xac_mesh_right_handed(actor, m);
        w.add(mesh, {}, false, effects, part);
        part["light"] = x4::is_effect(mesh, effects);
        parts.push_back(std::move(part));
    }
}

// a character: of each slot (head, torso, hands ...) the first model the game may pick. All are actors on one skeleton
std::optional<x4::CharacterMacro> character_of(const ModelContext& ctx, const std::string& name) {
    const std::string library = "libraries/character_macros.xml";
    if (!ctx.game->find(library)) return std::nullopt;
    // the macro index names that file for the characters it knows
    if (auto m = ctx.index->macros.resolve(name); m ? x4::normalize_path(m->path) != library : ctx.index->components.resolve(name).has_value())
        return std::nullopt;
    auto doc = std::move(ctx.game->merge_xml(library).doc);
    return doc ? x4::read_character_macro(*doc, name) : std::nullopt;
}

std::string character_file(const x4::CharacterModel& m) {
    for (auto& ref : m.refs)
        if (!ref.empty() && ref != "none") return x4::character_model_path(ref);
    return {};
}

json character_mesh(const ModelContext& ctx, const x4::CharacterMacro& c) {
    auto shared = shared_of(ctx.game);
    auto& materials = materials_of(*shared, *ctx.game);
    SceneWriter w;
    json parts = json::array();
    for (auto& m : c.models) {
        const auto path = character_file(m);
        if (path.empty()) continue;
        try {
            add_actor(w, ctx.game->read(model_file(*ctx.game, path)), materials.effects(), m.slot, path, parts);
        } catch (const TooBig&) {
            throw x4::Error(c.name + " is too large to show");
        } catch (const x4::Error& e) {  // one missing piece does not hide the rest
            auto part = empty_part(m.slot);
            part["slot"] = m.slot;
            part["file"] = path;
            part["error"] = e.what();
            parts.push_back(std::move(part));
        }
    }
    auto r = w.result(ctx, std::move(parts));
    r["materials"] = materials_json(materials, w, true);
    r["front"] = 1;
    r["unit"] = "cm";
    r["lod"] = nullptr;
    r["reduced"] = false;
    return r;
}

json file_mesh(const ModelContext& ctx, const std::string& path) {
    auto bytes = ctx.game->read(model_file(*ctx.game, path));
    SceneWriter w;
    auto shared = shared_of(ctx.game);
    json parts = json::array();
    const bool xac = bytes.size() >= 4 && std::memcmp(bytes.data(), "XAC ", 4) == 0;
    if (xac) {
        add_actor(w, bytes, materials_of(*shared, *ctx.game).effects(), {}, path, parts);
    } else {
        auto part = empty_part(stem(path));
        w.add(x4::xmf_mesh(x4::read_xmf(bytes)), {}, true, materials_of(*shared, *ctx.game).effects(), part);
        parts.push_back(std::move(part));
    }
    auto r = w.result(ctx, std::move(parts));
    r["materials"] = materials_json(materials_of(*shared, *ctx.game), w, xac);
    r["front"] = xac ? 1 : -1;
    r["unit"] = xac ? "cm" : "m";  // docs/formats/xac.md: actors are modelled in centimetres
    r["lod"] = nullptr;
    r["reduced"] = false;
    return r;
}

json paint_values(const x4::Paint& p) {
    return {{"id", p.id}, {"faction", p.faction}, {"hue", p.hue}, {"brightness", p.brightness}, {"saturation", p.saturation},
            {"metal", p.metal}, {"smooth", p.smooth}, {"dirt", p.dirt}, {"extradirt", p.extradirt},
            {"pattern", p.pattern}, {"scale", p.scale}, {"strength", p.strength}, {"sharpness", p.sharpness},
            {"invert", p.invert}, {"color", p.color}};
}

// the race that makes a ship, whose paint it wears unless another owner is picked: a macro does not know its owner
std::string maker_race(const ModelContext& ctx, const std::string& name) {
    auto mac = x4::find_macro(*ctx.game, *ctx.index, name);
    if (!mac) return {};
    auto doc = x4::read_index_file(*ctx.game, mac->match.path);
    for (auto n : doc->document_element().children("macro"))
        if (x4::normalize_path(n.attribute("name").as_string()) == x4::normalize_path(mac->info.name))
            return n.child("properties").child("identification").attribute("makerrace").as_string();
    return {};
}

// the shaders enlarge a paint's pattern by a factor for the ship's class (U_pattern_class_scale), which the engine sets and
// no file tells: these are chosen by eye, so that a camouflage is one on a carrier, too
float pattern_scale(const ModelContext& ctx, const std::string& name) {
    auto mac = x4::find_macro(*ctx.game, *ctx.index, name);
    if (!mac) return 1;
    const auto& c = mac->info.cls;
    return c == "ship_m" ? 2.0f : c == "ship_l" ? 5.0f : c == "ship_xl" ? 10.0f : 1.0f;
}

// {lang} -> every faction whose ships have a paint: its name, the logo's texture, and its paints, the default first
json owners_request(const ModelContext& ctx) {
    json out = json::array();
    std::optional<x4::IconIndex> icons;
    if (ctx.game->find("libraries/icons.xml")) icons = x4::IconIndex::load(*ctx.game);
    for (auto& f : x4::faction_looks(*ctx.game)) {
        json paints = json::array();
        for (auto& p : f.paints) paints.push_back(paint_values(p));
        out.push_back({{"id", f.id}, {"name", f.name.empty() ? f.id : ctx.resolve_text(f.name)}, {"race", f.race},
                       {"logo", icons && !f.icon.empty() ? icons->find(f.icon).file : std::string()}, {"paints", paints}});
    }
    return {{"owners", out}};
}

json uv_animations_json(const std::vector<x4::UvAnimation>& list) {
    json out = json::array();
    for (auto& a : list) {
        auto keys = [](const std::vector<x4::UvAnimation::Key>& v) {
            json k = json::array();
            for (auto& x : v) k.push_back({x.frame, x.value});
            return k;
        };
        out.push_back({{"set", a.set}, {"start", a.start}, {"end", a.end}, {"u", keys(a.u_offset)}, {"v", keys(a.v_offset)},
                       {"turn", keys(a.rotation)}, {"tileU", keys(a.u_tile)}, {"tileV", keys(a.v_tile)}});
    }
    return out;
}

// A whole station from its construction plan (libraries/constructionplans.xml): every module's model at the plan's
// offset (position, then yaw, pitch and roll in degrees). The modules alone, without what hangs on them; coarser
// detail when the whole does not fit
// several macros put together: a station's modules, an effect's parts
struct Piece {
    std::string slot, macro;
    x4::Transform at;
    json cue = nullptr;  // of an effect: when it is seen
    float scale = 1;
};
json pieces_mesh(const ModelContext& ctx, const std::vector<Piece>& pieces, int wanted, const std::string& too_large) {
    auto shared = shared_of(ctx.game);
    auto& materials = materials_of(*shared, *ctx.game);
    auto& effects = materials.effects();
    for (int lod = std::clamp(wanted, 0, kMaxLod); lod <= kMaxLod; ++lod) {
        try {
            SceneWriter w;
            json parts = json::array();
            for (auto& piece : pieces) {
                x4::ModelOptions opt;
                opt.lod = lod;
                opt.connected = false;
                x4::Model m;
                try {
                    m = x4::load_model(*ctx.game, *ctx.index, piece.macro, opt);
                } catch (const x4::Error& e) {
                    auto part = empty_part(piece.macro);
                    part["slot"] = piece.slot;
                    part["error"] = e.what();
                    parts.push_back(std::move(part));
                    continue;
                }
                for (std::size_t i = 0; i < m.parts.size(); ++i) {
                    auto& p = m.parts[i];
                    auto part = empty_part(p.name);
                    part["parent"] = p.parent;
                    part["ref"] = p.ref;
                    part["file"] = p.file;
                    part["error"] = p.error;
                    part["slot"] = piece.slot;
                    part["light"] = x4::is_effect(m.meshes[i], effects);
                    part["hidden"] = p.invisible;
                    if (!piece.cue.is_null()) part["cue"] = piece.cue;
                    if (!p.uv_animations.empty()) part["moves"] = uv_animations_json(p.uv_animations);
                    if (piece.scale != 1) {
                        for (auto& v : m.meshes[i].positions) v *= piece.scale;
                        for (auto& v : p.world.pos) v *= piece.scale;
                    }
                    if (m.meshes[i].vertex_count()) w.add(m.meshes[i], piece.at * p.world, true, effects, part, p.file, parts.size());
                    m.meshes[i] = {};
                    parts.push_back(std::move(part));
                }
            }
            auto r = w.result(ctx, std::move(parts));
            r["materials"] = materials_json(materials, w);
            r["maker"] = "";
            r["patternScale"] = 1;
            r["front"] = -1;
            r["unit"] = "m";
            r["lod"] = lod;
            r["reduced"] = lod != wanted;
            r["left"] = "";
            r["limit"] = std::min(kMaxVertices, kMaxTriangles), r["drawnLimit"] = kMaxDrawn;
            return r;
        } catch (const TooBig&) {
        }
    }
    throw x4::Error(std::format("{} is too large to show: more than {} vertices or {} triangles at LOD {}", too_large, kMaxVertices, kMaxTriangles, kMaxLod));
}

json plan_mesh(const ModelContext& ctx, const std::string& id, int wanted) {
    auto plans = ctx.game->merge_xml("libraries/constructionplans.xml").doc;
    pugi::xml_node plan;
    for (auto p : plans->document_element().children("plan"))
        if (std::string_view(p.attribute("id").value()) == id) plan = p;
    if (!plan) throw x4::Error("no station plan " + id);
    std::vector<Piece> pieces;
    for (auto entry : plan.children("entry")) {
        const std::string macro = entry.attribute("macro").value();
        pieces.push_back({std::string(entry.attribute("index").value()) + ":" + macro, macro, x4::plan_place(entry)});
    }
    return pieces_mesh(ctx, pieces, wanted, "the station " + id);
}

json effect_mesh(const ModelContext& ctx, const std::string& id, const std::vector<x4::EffectLayer>& layers, int wanted) {
    std::vector<Piece> pieces;
    for (auto& l : layers) {
        pieces.push_back({std::to_string(pieces.size()) + ":" + l.macro, l.macro, {}, {{"delay", l.delay}, {"duration", l.duration}, {"fadeout", l.fadeout}, {"chance", l.chance}}, static_cast<float>(l.scale)});
    }
    return pieces_mesh(ctx, pieces, wanted, "the effect " + id);
}

// {layers: [...]}: those of "entity.effect", with changes that are not saved yet
std::vector<x4::EffectLayer> layers_of(const ModelContext& ctx, const std::string& id, const json& params) {
    const auto it = params.find("layers");
    if (it == params.end() || !it->is_array()) return x4::effect_layers(*ctx.game, id);
    if (it->size() > 64) throw x4::Error("too many parts");
    std::vector<x4::EffectLayer> out;
    for (auto& l : *it)
        out.push_back({l.at("macro").get<std::string>(), std::clamp(l.value("delay", 0.0), 0.0, 600.0), std::clamp(l.value("duration", 0.0), 0.0, 600.0), std::clamp(l.value("fadeout", 0.0), 0.0, 600.0),
                       std::clamp(l.value("scale", 1.0), 0.001, 1000.0), std::clamp(l.value("chance", 100.0), 0.0, 100.0)});
    return out;
}

// {places: [{name, tags, group, at, turn}]}: a ship's own places as its page has them, saved or not
std::optional<std::vector<x4::ModelPlace>> places_of(const json& params) {
    auto it = params.find("places");
    if (it == params.end() || it->is_null()) return {};
    std::vector<x4::ModelPlace> out;
    for (auto& p : *it)
        out.push_back({p.at("name").get<std::string>(), p.value("tags", ""), p.value("group", ""), p.at("at").get<std::array<float, 3>>(), p.at("turn").get<std::array<float, 4>>()});
    return out;
}

}  // namespace

json moves_json(const std::vector<x4::ModelMove>& moves) {
    json out = json::array();
    for (auto& m : moves) {
        json way = json::array();
        for (auto& to : m.way) way.push_back({{"at", to.pos}, {"turn", to.rot}});
        out.push_back({{"id", m.id}, {"seconds", m.seconds}, {"back", m.back}, {"way", std::move(way)}});
    }
    return out;
}

namespace {

json mesh_request(const ModelContext& ctx, const json& params) {
    if (auto plan = params.value("plan", std::string()); !plan.empty()) return plan_mesh(ctx, plan, params.value("lod", 0));
    if (auto effect = params.value("effect", std::string()); !effect.empty()) return effect_mesh(ctx, effect, layers_of(ctx, effect, params), params.value("lod", 0));
    auto t = read_target(ctx, params);
    if (t.file) {
        try {
            return file_mesh(ctx, t.path);
        } catch (const TooBig&) {
            throw x4::Error(std::format("{} is too large to show: more than {} vertices or {} triangles", t.path, kMaxVertices, kMaxTriangles));
        }
    }
    if (auto c = character_of(ctx, t.name)) return character_mesh(ctx, *c);
    const int wanted = std::clamp(params.value("lod", 0), 0, kMaxLod);
    const bool connected = params.value("connected", false);
    const bool sky = params.value("sky", false);  // for a sky's page
    x4::ModelOptions opt;
    opt.doors = opt.moves = true;
    opt.folded = params.value("folded", false);
    opt.places = places_of(params);
    if (connected) {
        for (auto& [slot, macro] : params.value("equip", std::map<std::string, std::string>())) opt.equip[slot] = macro;
        for (auto& slot : params.value("only", std::vector<std::string>())) opt.only.insert(slot);
    }
    auto shared = shared_of(ctx.game);
    auto& materials = materials_of(*shared, *ctx.game);
    auto& effects = materials.effects();
    const std::string maker = maker_race(ctx, t.name);
    // with everything attached in the wanted detail, else coarser; when that never fits (a carrier's docks), without what
    // hangs on attached parts (the docking bays, thousands of small parts), then the model alone
    enum class Take { All, Direct, Own };
    for (Take take : connected ? std::vector{Take::All, Take::Direct, Take::Own} : std::vector{Take::Own}) {
        opt.connected = take != Take::Own;
        if (!opt.connected) opt.equip.clear(), opt.only.clear();
        for (int lod = wanted; lod <= kMaxLod; ++lod) {
            opt.lod = lod;
            auto m = x4::load_model(*ctx.game, *ctx.index, t.name, opt);
            try {
                SceneWriter w(sky);
                json parts = json::array();
                for (std::size_t i = 0; i < m.parts.size(); ++i) {
                    auto& p = m.parts[i];
                    if (take == Take::Direct && p.slot.find('/') != std::string::npos) continue;
                    auto part = empty_part(p.name);
                    part["parent"] = p.parent;
                    part["ref"] = p.ref;
                    part["file"] = p.file;
                    part["error"] = p.error;
                    part["slot"] = p.slot;
                    if (!p.slot.empty()) part["turn"] = p.slot_turn, part["at"] = p.slot_at;
                    part["light"] = x4::is_effect(m.meshes[i], effects);
                    part["hidden"] = p.invisible;
                    if (!p.uv_animations.empty()) part["moves"] = uv_animations_json(p.uv_animations);
                    if (p.door && !p.invisible) {
                        json way = json::array();
                        for (auto& to : p.door->way) way.push_back({{"at", to.pos}, {"turn", to.rot}});
                        part["door"] = {{"id", p.slot + "|" + p.door->id}, {"nearby", p.door->nearby}, {"range", p.door->range}, {"seconds", p.door->seconds}, {"handle", p.door->handle}, {"way", way}};
                    }
                    if (!p.moves.empty() && !p.invisible) part["motions"] = moves_json(p.moves);
                    if (m.meshes[i].vertex_count()) w.add(m.meshes[i], p.world, true, effects, part, p.file, parts.size());
                    m.meshes[i] = {};  // copied: do not hold a big model twice
                    parts.push_back(std::move(part));
                }
                auto r = w.result(ctx, std::move(parts));
                r["materials"] = materials_json(materials, w, false, sky);
                r["maker"] = maker;
                r["patternScale"] = pattern_scale(ctx, t.name);
                r["front"] = -1;
                r["unit"] = "m";
                r["lod"] = lod;
                r["reduced"] = lod != wanted;
                r["left"] = !connected || take == Take::All ? "" : take == Take::Direct ? "nested" : "all";
                r["limit"] = std::min(kMaxVertices, kMaxTriangles), r["drawnLimit"] = kMaxDrawn;
                return r;
            } catch (const TooBig&) {
            }
        }
    }
    throw x4::Error(std::format("{} is too large to show: more than {} vertices or {} triangles at LOD {}", t.name, kMaxVertices, kMaxTriangles, kMaxLod));
}

// a ship's equipment slots and what fits each: slots with the same choices share one entry of `fits`
json range_json(const x4::TurningRange& r) {
    if (!r.turns && !r.tilts && r.muzzles.empty()) return nullptr;
    json j = {{"turns", r.turns}, {"tilts", r.tilts}, {"at", r.at}, {"tiltAt", r.tilt_at}, {"muzzles", r.muzzles}};
    if (r.yaw) j["yaw"] = *r.yaw;
    if (r.tilt) j["tilt"] = *r.tilt;
    return j;
}

// a macro's own element and class; null when there is none
pugi::xml_node macro_node(const ModelContext& ctx, const std::string& name, std::shared_ptr<const pugi::xml_document>& keep, x4::MacroInfo* info = nullptr) {
    auto m = x4::find_macro(*ctx.game, *ctx.index, name);
    if (!m) return {};
    keep = x4::read_index_file(*ctx.game, m->match.path);
    if (info) *info = m->info;
    auto root = keep->document_element();
    if (std::string_view(root.name()) == "macro") return root;
    const auto key = x4::normalize_path(m->info.name);
    for (auto n : root.children("macro"))
        if (x4::normalize_path(n.attribute("name").as_string()) == key) return n;
    return {};
}

// macro, its name
std::vector<std::pair<std::string, std::string>> thrusters_for(const ModelContext& ctx, const pugi::xml_node& ship_properties) {
    std::vector<std::pair<std::string, std::string>> out;
    for (auto& m : x4::thrusters_fitting(*ctx.game, *ctx.index, ship_properties.child("thruster").attribute("tags").as_string())) {
        const auto& text = m.ident_name.empty() ? m.ident_basename : m.ident_name;
        out.emplace_back(m.name, text.empty() ? m.name : ctx.resolve_text(text));
    }
    return out;
}

json slots_request(const ModelContext& ctx, const json& params) {
    auto t = read_target(ctx, params);
    json r = {{"macro", ""}, {"loadout", ""}, {"slots", json::array()}, {"fits", json::array()}, {"items", json::array()}};
    if (t.file || !x4::find_macro(*ctx.game, *ctx.index, t.name)) return r;  // a component or a mesh: nothing to equip
    auto ship = x4::equipment_slots(*ctx.game, *ctx.index, t.name, {}, places_of(params));
    r["macro"] = ship.macro;
    r["loadout"] = ship.loadout;
    std::shared_ptr<const pugi::xml_document> keep;
    r["thrusters"] = json::array();
    for (auto& [macro, name] : thrusters_for(ctx, macro_node(ctx, ship.macro.empty() ? t.name : ship.macro, keep).child("properties"))) r["thrusters"].push_back({{"macro", x4::normalize_path(macro)}, {"name", name}});
    if (ship.slots.empty()) return r;
    auto shared = shared_of(ctx.game);
    auto& all = equipment_of(*shared, ctx);
    std::map<std::vector<std::size_t>, std::size_t> fits;  // choices -> index in r["fits"]
    std::map<std::size_t, std::size_t> item;               // index in `all` -> index in r["items"]
    for (auto& s : ship.slots) {
        std::vector<std::size_t> fit;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!x4::equipment_fits(s.tags, all[i].tags)) continue;
            auto [it, fresh] = item.try_emplace(i, item.size());
            if (fresh)
                r["items"].push_back({{"macro", all[i].macro}, {"name", all[i].name.empty() ? "" : ctx.resolve_text(all[i].name)},
                                      {"icon", "upgrade_" + all[i].macro}, {"sold", !all[i].ware.empty()}, {"range", range_json(all[i].range)}});
            fit.push_back(it->second);
        }
        auto [it, fresh] = fits.try_emplace(fit, fits.size());
        if (fresh) r["fits"].push_back(fit);
        r["slots"].push_back({{"name", s.name}, {"kind", s.kind}, {"size", s.size}, {"group", s.group}, {"macro", s.macro},
                              {"fits", it->second}});
    }
    return r;
}

// what a ware sells, with the tags a place needs for it: what a new place is offered to take (frontend mountRows.ts)
json equipment_request(const ModelContext& ctx) {
    json r = json::array();
    auto shared = shared_of(ctx.game);
    for (auto& e : equipment_of(*shared, ctx))
        if (!e.ware.empty()) r.push_back({{"macro", e.macro}, {"name", e.name.empty() ? "" : ctx.resolve_text(e.name)}, {"tags", e.tags}});
    return r;
}

// the landing pads a ship can be given: those of the game's and the mods' ships
json pads_request(const ModelContext& ctx) {
    json r = json::array();
    auto shared = shared_of(ctx.game);
    std::call_once(shared->pads_once, [&] { shared->pads = x4::load_pads(*ctx.game, *ctx.index); });
    for (auto& p : shared->pads) {
        json bays = json::array();
        for (auto& b : p.bays) bays.push_back({{"size", b.size}, {"at", b.at}, {"from", b.from}, {"leave", b.leave}, {"points", b.points}, {"group", b.group}, {"turn", b.frame.rot}, {"across", std::abs(b.frame.rotate({0, 0, 1})[0]) > 0.7f}});
        r.push_back({{"macro", p.macro}, {"bays", std::move(bays)}, {"seen", p.seen}, {"joint", {{"at", p.joint.pos}, {"turn", p.joint.rot}}}, {"paths", p.paths}, {"groups", p.groups}, {"own", p.own}, {"bare", p.bare}, {"title", p.title.empty() ? "" : ctx.resolve_text(p.title)}, {"ships", p.ships}, {"shipMacro", p.ship}, {"ship", p.name.empty() ? p.ship : ctx.resolve_text(p.name)}});
    }
    return r;
}

// what a station plan's page needs of each module: where others dock, and a name for those no ware sells
json snaps_request(const ModelContext& ctx, const json& params) {
    json r = json::object();
    const auto macros = params.value("macros", std::vector<std::string>());
    if (macros.size() > 2000) throw x4::Error("too many modules at once");
    for (auto& macro : macros) {
        if (r.contains(macro)) continue;
        auto& to = r[macro] = nullptr;
        std::optional<x4::SnapModule> m;
        try {
            m = x4::load_snaps(*ctx.game, *ctx.index, macro);
        } catch (const x4::Error&) {
        }
        if (!m) continue;
        json points = json::array();
        for (auto& p : m->points) points.push_back({{"name", p.name}, {"tags", p.tags}, {"at", p.at.pos}, {"turn", p.at.rot}});
        to = {{"class", m->cls}, {"name", m->name.empty() ? "" : ctx.resolve_text(m->name)}, {"points", std::move(points)}};
    }
    return r;
}

// --- what flight and fire are worked out from (frontend/src/play.ts)

void take_number(json& to, const std::string& key, const pugi::xml_attribute& a) {
    double v = 0;
    const std::string_view s = a.value();
    if (a && std::from_chars(s.data(), s.data() + s.size(), v).ec == std::errc() && std::isfinite(v)) to[key] = v;
}

// the numbers of a macro under the names its entity form gives them, so that the page can lay unsaved changes over them
json form_numbers(const char* kind, const pugi::xml_node& macro) {
    json r = json::object();
    for (auto& k : x4::entity_kinds()) {
        if (k.id != kind) continue;
        for (auto& s : k.sections)
            for (auto& f : s.fields)
                if (f.part == 1 && f.path.starts_with("properties/") && f.columns.empty()) take_number(r, f.key, macro.select_node(f.path.c_str()).attribute());
    }
    return r;
}

json curve_json(const pugi::xml_node& curve) {
    json r = json::array();
    for (auto p : curve.children("point"))
        if (r.size() < 64) r.push_back({p.attribute("position").as_double(), p.attribute("value").as_double(1)});
    return r;
}

json projectile_json(const ModelContext& ctx, const std::string& name) {
    std::shared_ptr<const pugi::xml_document> doc;
    x4::MacroInfo info;
    auto p = macro_node(ctx, name, doc, &info).child("properties");
    if (!p) return nullptr;
    const bool missile = info.cls == "missile";
    json r = {{"macro", info.name}, {"missile", missile}};
    auto shot = p.child(missile ? "missile" : "bullet");
    for (auto k : {"speed", "lifetime", "range", "amount", "barrelamount", "angle", "chargetime"}) take_number(r, k, shot.attribute(k));
    r["attached"] = shot.attribute("attach").as_bool();  // a beam: it stays on its gun
    r["scaled"] = shot.attribute("scale").as_bool();
    take_number(r, "clip", p.child("ammunition").attribute("value"));
    take_number(r, "clip_reload", p.child("ammunition").attribute("reload"));
    take_number(r, "rate", p.child("reload").attribute("rate"));
    take_number(r, "time", p.child("reload").attribute("time"));
    take_number(r, "heat", p.child("heat").attribute("value"));
    take_number(r, "heat_initial", p.child("heat").attribute("initial"));
    for (auto k : {"value", "shield", "hull", "noshield"}) {
        double sum = 0;
        for (auto from : {"damage", "areadamage", "explosiondamage"}) sum += p.child(from).attribute(k).as_double();
        if (std::isfinite(sum)) r[std::string("damage_") + k] = sum;
    }
    double disruption = 0;
    for (auto from : {"damage", "areadamage", "explosiondamage"}) disruption = std::max(disruption, p.child(from).attribute("shielddisruption").as_double());
    r["disruption"] = disruption;
    return r;
}

// what a ship flies by, without its engines
json flight_json(const ModelContext& ctx, const pugi::xml_node& own, const x4::MacroInfo& info, const pugi::xml_document* defaults) {
    auto ship = own.child("properties");
    json r = {{"ship", form_numbers("ship", own)}, {"type", ship.child("ship").attribute("type").as_string()}};
    // what the ship does not say its class does, else the set of all ships
    std::vector<pugi::xml_node> sets;
    if (defaults)
        for (const std::string& cls : {info.cls, std::string("ship")})
            for (auto d : defaults->document_element().children("dataset"))
                if (cls == d.attribute("class").as_string()) sets.push_back(d.child("properties"));
    auto steering = ship.child("steeringcurve");
    for (auto s : sets)
        if (!steering) steering = s.child("steeringcurve");
    r["steering"] = curve_json(steering);
    // under the names of the form, so that its fields lie over them
    json jerk = json::object();
    for (auto [key, element, attribute] : {std::array{"jerk_forward_accel", "forward", "accel"}, std::array{"jerk_forward_decel", "forward", "decel"},
                                           std::array{"jerk_forward_ratio", "forward", "ratio"}, std::array{"jerk_boost_accel", "forward_boost", "accel"},
                                           std::array{"jerk_boost_ratio", "forward_boost", "ratio"}})
        for (auto s : sets)
            if (!jerk.contains(key)) take_number(jerk, key, s.child("jerk").child(element).attribute(attribute));
    r["jerk"] = jerk;
    std::size_t engines = 0, shields = 0;
    for (auto& s : x4::equipment_slots(*ctx.game, *ctx.index, info.name).slots) {
        engines += s.kind == "engine";
        shields += s.kind == "shield" && s.group.empty();  // (in a group it covers the turrets or engines of that group)
    }
    r["engines"] = engines;
    r["shields"] = shields;
    return r;
}

// {macros[]}: ships side by side ("How it flies", frontend/src/ships/FlightCard.tsx); one that cannot be read is left out
json flights_request(const ModelContext& ctx, const json& params) {
    json out = json::array();
    const auto defaults = ctx.game->merge_xml("libraries/defaults.xml");
    for (auto& m : params.value("macros", json::array())) {
        if (!m.is_string() || out.size() >= 500) continue;
        try {
            std::shared_ptr<const pugi::xml_document> doc;
            x4::MacroInfo info;
            auto own = macro_node(ctx, m.get<std::string>(), doc, &info);
            if (!own || !info.cls.starts_with("ship")) continue;
            auto one = flight_json(ctx, own, info, defaults.doc.get());
            one["macro"] = m;
            out.push_back(std::move(one));
        } catch (const x4::Error&) {}
    }
    return out;
}

// a gun, shield generator or engine: its numbers under the names of its form, a gun's projectile with it; null: none of that name
json item_json(const ModelContext& ctx, const std::string& macro) {
    std::shared_ptr<const pugi::xml_document> file;
    x4::MacroInfo about;
    auto n = macro_node(ctx, macro, file, &about);
    if (!n) return nullptr;
    const bool engine = about.cls == "engine";
    json j = {{"macro", about.name}, {"class", about.cls}, {"values", form_numbers(engine ? "engine" : about.cls == "shieldgenerator" ? "shield" : "weapon", n)}};
    if (engine) {
        j["braking"] = curve_json(n.child("properties").child("decelerationcurve"));
    } else if (std::string shot = n.child("properties").child("bullet").attribute("class").as_string(); !shot.empty()) {
        j["shot"] = projectile_json(ctx, shot);
        if (auto n = x4::count_muzzles(*ctx.game, *ctx.index, about.name)) j["muzzles"] = *n;
    }
    return j;
}

// {macros[]}: guns and shield generators side by side ("How it fires", "How much it takes"); one that cannot be read is left out
json guns_request(const ModelContext& ctx, const json& params) {
    json out = json::array();
    for (auto& m : params.value("macros", json::array())) {
        if (!m.is_string() || out.size() >= 1000) continue;
        try {
            if (auto j = item_json(ctx, m.get<std::string>()); !j.is_null()) (j["macro"] = m, out.push_back(std::move(j)));
        } catch (const x4::Error&) {}
    }
    return out;
}

// {name, macros[]}: the ship's or gun's own numbers, those of the equipment named, and the thrusters that fit
json play_request(const ModelContext& ctx, const json& params) {
    const auto name = params.value("name", "");
    std::shared_ptr<const pugi::xml_document> doc;
    x4::MacroInfo info;
    auto own = macro_node(ctx, name, doc, &info);
    if (!own) throw x4::Error("no macro named " + name);
    json r = {{"macro", info.name}, {"class", info.cls}, {"items", json::object()}, {"thrusters", json::array()}};
    auto item = [&](const std::string& macro) { return item_json(ctx, macro); };
    if (!info.cls.starts_with("ship")) {
        r["items"][info.name] = item(info.name);
        return r;
    }
    auto ship = own.child("properties");
    r.update(flight_json(ctx, own, info, ctx.game->merge_xml("libraries/defaults.xml").doc.get()));
    if (auto it = params.find("macros"); it != params.end() && it->is_array())
        for (auto& m : *it)
            if (m.is_string() && r["items"].size() < 200) r["items"][m.get<std::string>()] = item(m.get<std::string>());
    for (auto& [macro, name] : thrusters_for(ctx, ship)) {
        auto j = item(macro);
        if (j.is_null()) continue;
        j["name"] = name;
        r["thrusters"].push_back(std::move(j));
    }
    return r;
}

json info_request(const ModelContext& ctx, const json& params) {
    auto t = read_target(ctx, params);
    json files = json::array();
    auto add_file = [&](const char* role, const std::string& path, const std::string& origin) {
        files.push_back({{"role", role}, {"path", path}, {"source", origin}});
    };
    if (t.file) {
        auto& ref = model_file(*ctx.game, t.path);
        add_file("mesh", t.path, ref.origin());
        return {{"kind", "file"}, {"name", stem(t.path)}, {"display", ""}, {"class", ""}, {"component", ""},
                {"names", json::array()}, {"files", files}, {"parts", json::array()}};
    }
    if (auto c = character_of(ctx, t.name)) {
        for (auto& m : c->models)
            if (auto path = character_file(m); !path.empty()) add_file("mesh", path, "");
        std::string display;
        if (auto mac = x4::find_macro(*ctx.game, *ctx.index, t.name)) display = mac->info.ident_name;
        if (display.starts_with("@")) display.clear();  // "@random": named when it appears
        return {{"kind", "character"}, {"name", c->name}, {"display", display.empty() ? display : ctx.resolve_text(display)}, {"class", c->cls}, {"component", c->component},
                {"names", t.names}, {"files", files}, {"parts", json::array()}};
    }
    json r = {{"kind", "component"}, {"name", t.name}, {"display", ""}, {"class", ""}, {"names", t.names}};
    std::string component = t.name;
    if (auto mac = x4::find_macro(*ctx.game, *ctx.index, t.name)) {
        r["kind"] = "macro";
        r["name"] = mac->info.name;
        r["class"] = mac->info.cls;
        auto& name = mac->info.ident_name.empty() ? mac->info.ident_basename : mac->info.ident_name;
        if (!name.empty()) r["display"] = ctx.resolve_text(name);
        component = mac->info.component;
        add_file("macro", mac->match.path, mac->origin);
    }
    r["component"] = component;
    json parts = json::array();
    if (auto m = component.empty() ? std::nullopt : ctx.index->components.resolve(component); m && m->exists) {
        std::string origin;
        auto doc = x4::read_index_file(*ctx.game, m->path, &origin);
        add_file("component", m->path, origin);
        if (auto node = x4::find_component(*doc, component)) {
            if (auto v = x4::inside_view(*ctx.game, node)) r["inside"] = *v;
            else if (r["class"] == "dockarea" || r["class"] == "buildmodule") {  // people walk in the rooms that hang on it; an own floor first
                const auto macros = x4::read_index_file(*ctx.game, x4::find_macro(*ctx.game, *ctx.index, t.name)->match.path);
                for (auto con : node.child("connections").children("connection")) {
                    if (std::string_view(con.attribute("tags").value()) != "room") continue;
                    const std::string ref = con.attribute("name").value();
                    std::string room;
                    for (auto own : macros->document_element().children("macro"))
                        if (auto at = own.child("connections").find_child_by_attribute("connection", "ref", ref.c_str())) room = at.child("macro").attribute("ref").value();
                    const auto child = room.empty() ? std::nullopt : x4::find_macro(*ctx.game, *ctx.index, room);
                    const auto file = child ? ctx.index->components.resolve(child->info.component) : std::nullopt;
                    if (!file || !file->exists) continue;
                    const auto in = x4::read_index_file(*ctx.game, file->path);
                    if (const auto at = x4::inside_view(*ctx.game, x4::find_component(*in, child->info.component))) r["inside"] = x4::read_offset(con).apply(*at);
                    if (ref == "con_floor_x4kit" && r.contains("inside")) break;
                }
            }
            r["range"] = range_json(x4::turning_range(node, x4::ready_places(*ctx.game, node)));
            if (r["kind"] == "component") r["class"] = node.attribute("class").as_string();
            auto geometry = x4::normalize_path(node.child("source").attribute("geometry").as_string());
            if (!geometry.empty()) add_file("geometry", geometry, "");
            for (auto con : node.child("connections").children("connection"))
                for (auto part : con.child("parts").children("part"))
                    parts.push_back({{"name", part.attribute("name").as_string()},
                                     {"parent", con.attribute("parent").as_string()},
                                     {"ref", part.attribute("ref").as_string()}});
        }
    } else if (r["kind"] == "component") {
        throw x4::Error("no macro or component named " + t.name);
    }
    r["files"] = files;
    r["parts"] = parts;
    return r;
}

// macro names, then component names, containing the text: what the model browser lists
json search_request(const ModelContext& ctx, const json& params) {
    const std::string query = params.value("query", "");
    json results = json::array();
    std::size_t total = 0;
    if (!query.empty())
        for (auto kind : {x4::IndexKind::Macros, x4::IndexKind::Components})
            for (auto* e : ctx.index->table(kind).find(query)) {
                if (!e->exists) continue;
                if (++total <= kMaxNames)
                    results.push_back({{"kind", kind == x4::IndexKind::Macros ? "macro" : "component"}, {"name", e->name},
                                       {"path", e->path}, {"owner", e->owner}});
            }
    return {{"total", total}, {"results", results}};
}

}  // namespace

json handle_model(const ModelContext& ctx, const std::string& method, const json& params) {
    if (method == "model.mesh") return mesh_request(ctx, params);
    if (method == "model.info") return info_request(ctx, params);
    if (method == "model.owners") return owners_request(ctx);
    if (method == "model.patterns") {
        json out = json::array();
        for (auto& p : x4::pattern_files(*ctx.game)) out.push_back({{"value", p.value}, {"file", p.file}});
        return {{"patterns", out}};
    }
    if (method == "model.textures") return textures_request(ctx, params);
    if (method == "model.slots") return slots_request(ctx, params);
    if (method == "model.equipment") return equipment_request(ctx);
    if (method == "model.pads") return pads_request(ctx);
    if (method == "model.snaps") return snaps_request(ctx, params);
    if (method == "model.play") return play_request(ctx, params);
    if (method == "model.flights") return flights_request(ctx, params);
    if (method == "model.guns") return guns_request(ctx, params);
    if (method == "model.search") return search_request(ctx, params);
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
