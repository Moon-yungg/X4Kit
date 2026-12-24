// Material library, race paint, texture levels (docs/formats/xmf.md, "Materials")
#include "x4/material.h"

#include <algorithm>
#include <cmath>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"

namespace x4 {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

float finite(float v, float fallback) { return std::isfinite(v) ? v : fallback; }

std::size_t block_bytes(PixelFormat f) {
    switch (f) {
    case PixelFormat::BC1: case PixelFormat::BC4: return 8;
    case PixelFormat::BC2: case PixelFormat::BC3: case PixelFormat::BC5: case PixelFormat::BC7: return 16;
    default: return 0;
    }
}

XmlDoc merged(const GameFs& fs, const char* path) {
    if (!fs.find(path)) return {};
    return std::move(fs.merge_xml(path).doc);
}

}  // namespace

float Material::value(std::string_view property, float fallback) const {
    auto it = values.find(std::string(property));
    return it == values.end() ? fallback : it->second;
}

std::string Material::map(std::string_view property) const {
    auto it = maps.find(std::string(property));
    return it == maps.end() ? std::string() : it->second;
}

std::string texture_file(const GameFs& fs, std::string_view texture) {
    std::string path = normalize_path(texture);
    if (path.empty()) return {};
    const auto slash = path.rfind('/');
    const auto dot = path.rfind('.');
    const std::string stem = dot != std::string::npos && (slash == std::string::npos || dot > slash) ? path.substr(0, dot) : path;
    for (const char* ext : {".gz", ".dds"})
        if (fs.find(stem + ext)) return stem + ext;
    return {};
}

std::vector<PatternFile> pattern_files(const GameFs& fs) {
    std::vector<PatternFile> out;
    std::vector<std::string> folders = {"assets/textures/pattern/"};
    for (auto& e : fs.load_order()) folders.push_back("extensions/" + normalize_path(e.dir) + "/assets/textures/pattern/");
    for (auto& folder : folders)
        for (auto it = fs.files().lower_bound(folder); it != fs.files().end() && it->first.starts_with(folder); ++it) {
            const auto dot = it->first.rfind('.');
            if (dot == std::string::npos || (it->first.substr(dot) != ".gz" && it->first.substr(dot) != ".dds")) continue;
            std::string value = it->first.substr(0, dot);
            if (value.ends_with("-small")) continue;  // the same picture for low texture quality
            std::ranges::replace(value, '/', '\\');
            if (out.empty() || out.back().value != value) out.push_back({std::move(value), it->first});  // .dds beside .gz
        }
    return out;
}

MaterialLibrary MaterialLibrary::load(const GameFs& fs) {
    MaterialLibrary lib;
    const std::string prefix = "libraries/material_library";  // the game splits it: material_library.xml, ..._1.xml
    std::map<std::string, std::string> files;  // many materials share a texture
    for (auto it = fs.files().lower_bound(prefix); it != fs.files().end() && it->first.starts_with(prefix); ++it) {
        if (!it->first.ends_with(".xml")) continue;
        auto doc = std::move(fs.merge_xml(it->first).doc);
        if (!doc) continue;
        for (auto c : doc->document_element().children("collection"))
            for (auto m : c.children("material")) {
                Material mat;
                mat.name = lower(std::string(c.attribute("name").as_string()) + "." + m.attribute("name").as_string());
                if (lib.materials_.contains(mat.name)) continue;
                mat.shader = lower(m.attribute("shader").as_string());
                mat.blend = m.attribute("blendmode").as_string();
                for (auto p : m.child("properties").children("property")) {
                    const std::string name = lower(p.attribute("name").as_string()), type = p.attribute("type").as_string();
                    if (name.empty()) continue;
                    if (type == "BitMap") {
                        const std::string value = p.attribute("value").as_string();
                        auto [file, fresh] = files.try_emplace(value);
                        if (fresh) file->second = texture_file(fs, value);
                        if (!file->second.empty()) mat.maps[name] = file->second;
                    } else if (type == "Color") {
                        std::array<float, 4> rgba{};
                        const char* channel[] = {"r", "g", "b", "a"};
                        for (int i = 0; i < 4; ++i) rgba[i] = finite(p.attribute(channel[i]).as_float(255) / 255.0f, 1.0f);
                        mat.colors[name] = rgba;
                    } else if (type == "Float" || type == "Integer") {
                        mat.values[name] = finite(p.attribute("value").as_float(), 0.0f);
                    }
                }
                if (mat.blend == "ADDITIVE" || mat.blend == "ADDITIVE_SINGLE" || mat.blend == "SCREEN" || mat.blend == "DISTORTION")
                    lib.effects_.insert(mat.name);
                lib.materials_.emplace(mat.name, std::move(mat));
            }
    }
    return lib;
}

const Material* MaterialLibrary::find(std::string_view name) const {
    auto it = materials_.find(lower(name));
    return it == materials_.end() ? nullptr : &it->second;
}

namespace {

std::map<std::string, Paint> read_paints(const GameFs& fs) {
    std::map<std::string, Paint> out;
    if (auto mods = merged(fs, "libraries/paintmods.xml"))
        for (auto p : mods->document_element().children("paint")) {
            Paint paint;
            paint.id = p.attribute("ware").as_string();
            if (paint.id.empty()) continue;
            auto get = [&](const char* a, float fallback = 0) { return finite(p.attribute(a).as_float(fallback), fallback); };
            paint.hue = get("hue"), paint.brightness = get("brightness"), paint.saturation = get("saturation");
            paint.metal = get("metal"), paint.smooth = get("smooth");
            paint.dirt = get("dirt"), paint.extradirt = get("extradirt");
            paint.pattern = texture_file(fs, p.attribute("pattern").as_string());
            // (missing ones as the program takes them: core/src/entities/masterdata.cpp)
            paint.scale = std::max(get("scale", 5), 0.01f);
            paint.strength = get("strength", 1), paint.sharpness = std::clamp(get("sharpness", 100), 0.0f, 100.0f);
            paint.invert = p.attribute("invert").as_bool();
            const char* channel[] = {"red", "green", "blue", "alpha"};
            for (int i = 0; i < 4; ++i) paint.color[i] = get(channel[i], i == 1 ? 0.0f : 255.0f) / 255.0f;
            out.emplace(paint.id, std::move(paint));
        }
    return out;
}

// faction -> paint mods of a theme, a fixed one or the choices of a random one
std::map<std::string, std::vector<std::string>> read_theme(const pugi::xml_document& themes, std::string_view id) {
    std::map<std::string, std::vector<std::string>> out;
    for (auto t : themes.document_element().children("theme")) {
        if (id != t.attribute("id").as_string()) continue;
        for (auto g : t.children("group")) {
            auto& list = out[lower(g.attribute("faction").as_string())];
            auto add = [&](const pugi::xml_node& n) {
                const std::string p = n.attribute("paintmod").as_string();
                if (!p.empty() && std::find(list.begin(), list.end(), p) == list.end()) list.push_back(p);
            };
            add(g);
            for (auto s : g.children("select")) add(s);
        }
    }
    return out;
}

}  // namespace

Paint race_paint(const GameFs& fs, std::string_view race) {
    const std::string want = lower(race);
    auto themes = want.empty() ? XmlDoc() : merged(fs, "libraries/themes.xml");
    if (!themes) return {};
    const auto ids = read_theme(*themes, "painttheme_race_default")[want];
    const auto paints = read_paints(fs);
    auto it = ids.empty() ? paints.end() : paints.find(ids.front());
    if (it == paints.end()) return {};
    Paint paint = it->second;
    paint.faction = want;
    return paint;
}

std::array<float, 3> painted(const Paint& p, const std::array<float, 3>& color, float mask) {
    std::array<float, 3> c{};
    for (int i = 0; i < 3; ++i) c[i] = std::pow(std::clamp(color[i], 0.0f, 1.0f), 2.2f) * (p.brightness * mask + 1);
    const float grey = c[0] * 0.3086f + c[1] * 0.6094f + c[2] * 0.0820f, s = p.saturation * mask + 1;
    for (auto& v : c) v = grey + (v - grey) * s;
    // turned around the grey axis
    const float a = p.hue * mask * 0.01745329252f, k = 0.57735026919f, sum = (c[0] + c[1] + c[2]) * k * k * (1 - std::cos(a));
    std::array<float, 3> out{};
    for (int i = 0; i < 3; ++i) {
        const float cross = k * (c[(i + 2) % 3] - c[(i + 1) % 3]);  // axis x colour
        out[i] = std::pow(std::clamp(c[i] * std::cos(a) - cross * std::sin(a) + sum, 0.0f, 1.0f), 1 / 2.2f);
    }
    return out;
}

std::vector<FactionLook> faction_looks(const GameFs& fs) {
    std::vector<FactionLook> out;
    auto factions = merged(fs, "libraries/factions.xml");
    auto themes = merged(fs, "libraries/themes.xml");
    if (!factions || !themes) return out;
    auto defaults = read_theme(*themes, "painttheme_race_default"), variants = read_theme(*themes, "painttheme_race_ship");
    const auto paints = read_paints(fs);
    for (auto f : factions->document_element().children("faction")) {
        FactionLook look;
        look.id = f.attribute("id").as_string();
        const std::string key = lower(look.id);
        if (key.empty() || defaults[key].empty()) continue;
        look.name = f.attribute("name").as_string();
        look.race = f.attribute("primaryrace").as_string();
        look.icon = f.child("icon").attribute("active").as_string();
        auto ids = defaults[key];
        for (auto& v : variants[key])
            if (std::find(ids.begin(), ids.end(), v) == ids.end()) ids.push_back(v);
        for (auto& id : ids)
            if (auto it = paints.find(id); it != paints.end()) {
                look.paints.push_back(it->second);
                look.paints.back().faction = look.id;
            }
        if (!look.paints.empty()) out.push_back(std::move(look));
    }
    return out;
}

TextureLevels texture_levels(std::span<const std::uint8_t> file, std::uint32_t max_side) {
    std::vector<std::uint8_t> unpacked;
    if (is_gzip(file)) {
        unpacked = gunzip(file);
        file = unpacked;
    }
    const DdsInfo d = dds_info(file);
    TextureLevels out;
    std::uint32_t first = 0;
    auto side = [&](std::uint32_t v, std::uint32_t mip) { return std::max(1u, mip < 32 ? v >> mip : 0u); };
    while (max_side && first + 1 < d.mips && std::max(side(d.width, first), side(d.height, first)) > max_side) ++first;
    const std::size_t block = block_bytes(d.format);
    const std::uint32_t w = side(d.width, first), h = side(d.height, first);
    if (block && w % 4 == 0 && h % 4 == 0) {
        out.format = d.format;
        std::size_t at = d.data_offset;
        for (std::uint32_t mip = 0; mip < d.mips; ++mip) {
            const std::uint32_t mw = side(d.width, mip), mh = side(d.height, mip);
            const std::size_t size = std::size_t((std::uint64_t(mw) + 3) / 4) * ((std::uint64_t(mh) + 3) / 4) * block;
            if (at > file.size() || size > file.size() - at) {
                if (out.levels.empty()) throw Error("dds: the picture ends early");
                break;  // a chain cut short is still a chain
            }
            if (mip >= first) {
                out.levels.push_back({mw, mh, out.data.size(), size});
                out.data.insert(out.data.end(), file.begin() + static_cast<std::ptrdiff_t>(at),
                                file.begin() + static_cast<std::ptrdiff_t>(at + size));
            }
            at += size;
            if (mw == 1 && mh == 1) break;
        }
        return out;
    }
    out.format = PixelFormat::Masks;
    Image img = decode_dds(file, first);
    if (max_side) img = shrink(img, max_side);  // a file without mip levels
    out.levels.push_back({img.width, img.height, 0, img.rgba.size()});
    out.data = std::move(img.rgba);
    return out;
}

Image layer_averages(std::span<const std::uint8_t> file) {
    std::vector<std::uint8_t> unpacked;
    if (is_gzip(file)) {
        unpacked = gunzip(file);
        file = unpacked;
    }
    const DdsInfo d = dds_info(file);
    Image out;
    out.width = std::min(d.layers, 256u);  // a vertex names the layer in one byte
    out.height = 1;
    for (std::uint32_t layer = 0; layer < out.width; ++layer) {
        const Image img = shrink(decode_dds(file, d.mips - 1, layer), 1);
        if (img.rgba.size() < 4) throw Error("dds: a layer without pixels");
        out.rgba.insert(out.rgba.end(), img.rgba.begin(), img.rgba.begin() + 4);
    }
    return out;
}

}  // namespace x4
