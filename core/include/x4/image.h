#pragma once
// Pictures from other programs into the game's texture files: PNG/JPEG reading, resampling, DDS with mip levels in the
// block formats the game uses, gzip. The reading side of the game's own textures is x4/texture.h.
#include <cstdint>
#include <span>
#include <vector>

#include "x4/texture.h"

namespace x4 {

// a PNG, JPEG, TGA or BMP as RGBA8; at most 8192 a side. Throws Error on anything else or malformed data
Image decode_image(std::span<const std::uint8_t> file);

// any size to any size: area average down, bilinear up
Image resample(const Image& img, std::uint32_t width, std::uint32_t height);

// what the game's character textures use (docs/formats/texture.md): BC1 colour, BC3 colour with alpha, BC4 one channel
// (taken from red: smoothness, metalness), BC5 normal maps (red and green)
enum class TextureKind { Color, ColorAlpha, Gray, Normal };

// a DDS with every mip level down to 1x1 and the header the game's own files have. The sides are first brought to
// powers of two, at most `max_side`: block formats need multiples of 4, and every game texture is one
std::vector<std::uint8_t> write_dds(const Image& img, TextureKind kind, std::uint32_t max_side = 4096);

// one gzip member without a file name, like the game's .gz textures
std::vector<std::uint8_t> gzip(std::span<const std::uint8_t> bytes);

}  // namespace x4
