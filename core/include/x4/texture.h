#pragma once
// Textures: the game's .gz files (gzip around one DDS), plain .dds, their pixels as RGBA8, and a PNG writer for
// tools and the editor. Formats and what the game's data uses: docs/formats/texture.md
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace x4 {

// 8-bit RGBA, straight (not premultiplied) alpha, rows top to bottom without padding
struct Image {
    std::uint32_t width = 0, height = 0;
    std::vector<std::uint8_t> rgba;  // width * height * 4
};

enum class PixelFormat {
    Unknown,
    BC1, BC2, BC3, BC4, BC5, BC7,
    Masks,    // uncompressed, 8 to 32 bits a pixel described by channel masks
    Rgba16F,  // 4 half floats (environment cube maps): clamped to 0..1 and sRGB-encoded
};

const char* to_string(PixelFormat f);

struct DdsInfo {
    std::uint32_t width = 0, height = 0;
    std::uint32_t mips = 1;     // at least 1
    std::uint32_t layers = 1;   // array elements times cube faces; 1 for a volume
    std::uint32_t depth = 1;    // slices of a volume at mip 0; 1 otherwise
    bool cube = false;
    PixelFormat format = PixelFormat::Unknown;
    std::uint32_t bits = 0;     // per pixel, for Masks and Rgba16F
    std::uint32_t masks[4] = {0, 0, 0, 0};  // r, g, b, a for Masks; a luminance format has r == g == b
    std::string format_name;    // as the file says it: "DXT5", "ATI1", "dxgi 83", "32-bit ff0000/ff00/ff/ff000000"
    std::size_t data_offset = 0;
};

// is this a gzip stream (the .gz textures; the extension alone does not say)
bool is_gzip(std::span<const std::uint8_t> bytes);

// one gzip member (RFC 1952) unpacked, its CRC checked; the size comes from its trailer. Throws Error when malformed
std::vector<std::uint8_t> gunzip(std::span<const std::uint8_t> bytes);

// the header of a DDS (not gzipped); throws Error when it is not one or describes an impossible texture. A pixel format
// the decoder does not know is reported as Unknown, not thrown
DdsInfo dds_info(std::span<const std::uint8_t> dds);

// one mip level of one layer (array element, cube face, volume slice) as RGBA8. A single-channel texture (BC4) comes
// out grey, a two-channel one (BC5: normal maps) with its third axis rebuilt. Throws Error on data that ends early,
// an unknown format, or a mip or layer past the last one
Image decode_dds(std::span<const std::uint8_t> dds, std::uint32_t mip = 0, std::uint32_t layer = 0);

// a texture file as the game stores it, .gz or .dds: unpacked when gzipped, then decode_dds. With `min_side` the
// smallest mip whose larger side is still at least that is taken (the full size when none is)
Image read_texture(std::span<const std::uint8_t> file, std::uint32_t min_side = 0);

// `img` scaled so that its larger side is at most `max_side` (0: unchanged; never enlarged), by exact area coverage
// with premultiplied alpha, so transparent pixels do not bleed their colour into the edges
Image shrink(const Image& img, std::uint32_t max_side);

// 8-bit RGBA PNG
std::vector<std::uint8_t> write_png(const Image& img);

}  // namespace x4
