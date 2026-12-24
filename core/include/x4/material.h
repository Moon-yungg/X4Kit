#pragma once
// What a mesh's materials look like: the game's material library (shader, blend mode, textures, values), the paint a
// race puts on its ships, and a texture's mip chain in the form a graphics card takes. docs/formats/xmf.md, "Materials"
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "x4/texture.h"

namespace x4 {

class GameFs;

struct Material {
    std::string name;    // "collection.material", lower-cased, as MeshGroup::material names it
    std::string shader;  // lower-cased, "p1_complex_surface.fx"
    std::string blend;   // "NONE", "ALPHA1", "ALPHA8_SINGLE", "ADDITIVE" ...
    // by property name, lower-cased ("diffuse_map", "diffusestr"): Smoothness and smoothness are one property
    std::map<std::string, std::string> maps;  // BitMap: the virtual file holding it; those without a file are left out
    std::map<std::string, float> values;      // Float, Integer
    std::map<std::string, std::array<float, 4>> colors;  // Color: r g b a, 0..1
    float value(std::string_view property, float fallback) const;
    std::string map(std::string_view property) const;  // empty when it has none
};

class MaterialLibrary {
public:
    // libraries/material_library.xml and material_library_1.xml, merged with the extensions' own
    static MaterialLibrary load(const GameFs& fs);
    const Material* find(std::string_view name) const;  // any case
    // those the game draws as light or distortion over the scene (blend modes ADDITIVE, SCREEN, DISTORTION)
    const std::set<std::string>& effects() const { return effects_; }
    std::size_t size() const { return materials_.size(); }

private:
    std::map<std::string, Material, std::less<>> materials_;
    std::set<std::string> effects_;
};

// the virtual file of a texture path as game data writes it (backslashes, any or no extension): .gz, else .dds;
// empty when there is none
std::string texture_file(const GameFs& fs, std::string_view texture);

// the pictures a paint can lay over a hull: what is in assets/textures/pattern of the game and of every extension
struct PatternFile {
    std::string value;  // as paintmods.xml writes it: assets\textures\pattern\pattern_41_diff
    std::string file;   // the virtual file
};
std::vector<PatternFile> pattern_files(const GameFs& fs);

// a paint mod's effect on the parts a mesh marks as painted (Mesh::masks, red): the shaders' U_override_* values
struct Paint {
    std::string id;       // "paintmod_0002"; empty: none, the material's own colours
    std::string faction;  // whose default it is
    float hue = 0;        // degrees
    float brightness = 0, saturation = 0;  // added to a factor of 1
    float metal = 0, smooth = 0, dirt = 0, extradirt = 0;
    // a picture laid over the painted places from three sides ("camouflage"); empty: none
    std::string pattern;               // the virtual file
    float scale = 1, strength = 1, sharpness = 1;
    bool invert = false;
    std::array<float, 4> color{1, 1, 1, 1};  // of the pattern, 0..1
};

// what a faction's ships look like: libraries/factions.xml, themes.xml, paintmods.xml
struct FactionLook {
    std::string id;
    std::string name;    // as written: "{20203,201}"
    std::string race;    // primaryrace
    std::string icon;    // <icon active>, an icon name: the logo on its ships (docs/formats/xmf.md, "Marks")
    std::vector<Paint> paints;  // the default first, then the variants the game picks among at random
};
// every faction with a default paint, in the order of factions.xml
std::vector<FactionLook> faction_looks(const GameFs& fs);
// the default paint of the faction named like the race that makes a ship (<identification makerrace="argon">):
// libraries/themes.xml "painttheme_race_default" and libraries/paintmods.xml. Without one, no paint
Paint race_paint(const GameFs& fs, std::string_view race);
// a colour of the hull (0..1, as stored: sRGB) under that paint, where the mask says `mask` (0..1): the shaders'
// make_ColorMatrix. They paint tint times texture; on the nearly white hull textures the tint alone comes to the same
std::array<float, 3> painted(const Paint& p, const std::array<float, 3>& color, float mask);

// a texture's levels, largest first, without gaps, as they lie in the file: block-compressed data goes to the graphics
// card as it is, a quarter to an eighth of the pixels' size
struct TextureLevels {
    struct Level {
        std::uint32_t width = 0, height = 0;
        std::size_t offset = 0, size = 0;  // in `data`
    };
    PixelFormat format = PixelFormat::Unknown;  // BC1, BC2, BC3, BC4, BC5 or BC7; Masks stands for plain RGBA8 here
    std::vector<Level> levels;
    std::vector<std::uint8_t> data;
};
// the first picture of a .gz or .dds: from its largest level with no side above `max_side` (0: all) down. Formats
// that are not block-compressed, and pictures whose sides are no multiple of 4 (WebGL refuses them), come decoded.
// Throws Error when the file is broken
TextureLevels texture_levels(std::span<const std::uint8_t> file, std::uint32_t max_side = 0);

// the average colour of every layer of a texture array, as an image one pixel high (multimat: a table of finishes)
Image layer_averages(std::span<const std::uint8_t> file);

}  // namespace x4
