#pragma once
// zlib (RFC 1950) / raw deflate (RFC 1951) streams of a known size, decoded by zlib (third_party/zlib). Hostile input:
// a size the stream cannot expand to is refused before allocating, and output never grows past the expected size.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace x4 {

// inflates a zlib stream (2-byte header, deflate data, Adler-32) into exactly `expected` bytes; throws Error when the
// stream is malformed, would produce more or fewer bytes, or its checksum does not match
std::vector<std::uint8_t> zlib_inflate(std::span<const std::uint8_t> in, std::size_t expected);

// raw deflate data without a header; `consumed` gets the bytes of `in` the stream used
std::vector<std::uint8_t> raw_inflate(std::span<const std::uint8_t> in, std::size_t expected,
                                      std::size_t* consumed = nullptr);

// zlib stream of `data` at zlib's best level (9), which is how the game's own files were made: the same bytes in give
// the same stream (docs/formats/xmf.md)
std::vector<std::uint8_t> zlib_deflate(std::span<const std::uint8_t> data);

// zlib stream of `data` with stored (uncompressed) blocks: lets tests build compressed inputs without an encoder
std::vector<std::uint8_t> zlib_store(std::span<const std::uint8_t> data);

}  // namespace x4
