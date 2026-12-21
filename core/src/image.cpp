// PNG/JPEG in, DDS out (x4/image.h)
#include "x4/image.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>

#include <zlib.h>

#include "x4/error.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4505 4456 4457 4244 4189 4100 4701 4702 4703)
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA  // what FBX and OBJ models often bring (x4/scene.h)
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 8192  // refuses a header that asks for gigabytes
#include <stb_image.h>
#define STB_DXT_IMPLEMENTATION
#define STB_DXT_STATIC
#include <stb_dxt.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace x4 {

Image decode_image(std::span<const std::uint8_t> file) {
    int w = 0, h = 0, comps = 0;
    if (file.size() > 0x7fffffff) throw Error("image: file too large");
    const int size = static_cast<int>(file.size());
    if (!stbi_info_from_memory(file.data(), size, &w, &h, &comps)) throw Error("image: neither PNG, JPEG, TGA nor BMP");
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) throw Error("image: larger than 8192 a side");
    // the best a deflate stream does is about 1:1032, a JPEG block needs bits too: a tiny file cannot hold a huge picture
    if (std::uint64_t(w) * static_cast<std::uint64_t>(h) > file.size() * std::uint64_t(8000) + 4096)
        throw Error("image: the file is too short for its size");
    std::unique_ptr<stbi_uc, void (*)(void*)> px(stbi_load_from_memory(file.data(), size, &w, &h, &comps, 4), stbi_image_free);
    if (!px) throw Error(std::string("image: ") + stbi_failure_reason());
    Image out{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), {}};
    out.rgba.assign(px.get(), px.get() + std::size_t(out.width) * out.height * 4);
    return out;
}

Image resample(const Image& img, std::uint32_t width, std::uint32_t height) {
    if (!width || !height || !img.width || !img.height || img.rgba.size() != std::size_t(img.width) * img.height * 4)
        throw Error("image: size does not match the pixels");
    if (width == img.width && height == img.height) return img;
    struct Tap {
        std::uint32_t first = 0;
        std::vector<float> weights;
    };
    auto taps = [](std::uint32_t from, std::uint32_t to) {
        std::vector<Tap> out(to);
        const double scale = double(from) / to;
        for (std::uint32_t i = 0; i < to; ++i) {
            // the filter covers one target pixel when shrinking, one source pixel (a tent) when enlarging
            const double centre = (i + 0.5) * scale, radius = std::max(scale / 2, 1.0);
            const auto lo = static_cast<std::uint32_t>(std::max(0.0, std::floor(centre - radius)));
            const auto hi = std::min(from, static_cast<std::uint32_t>(std::ceil(centre + radius)));
            out[i].first = lo;
            double sum = 0;
            for (std::uint32_t k = lo; k < hi; ++k) {
                double w = scale > 1 ? std::max(0.0, std::min(k + 1.0, centre + scale / 2) - std::max(double(k), centre - scale / 2))
                                     : std::max(0.0, 1 - std::abs(k + 0.5 - centre));
                out[i].weights.push_back(static_cast<float>(w));
                sum += w;
            }
            for (auto& w : out[i].weights) w = static_cast<float>(w / sum);
        }
        return out;
    };
    const auto tx = taps(img.width, width), ty = taps(img.height, height);
    std::vector<float> rows(std::size_t(width) * img.height * 4);
    for (std::uint32_t y = 0; y < img.height; ++y)
        for (std::uint32_t x = 0; x < width; ++x)
            for (std::size_t k = 0; k < tx[x].weights.size(); ++k)
                for (int c = 0; c < 4; ++c)
                    rows[(std::size_t(y) * width + x) * 4 + c] +=
                        tx[x].weights[k] * img.rgba[(std::size_t(y) * img.width + tx[x].first + k) * 4 + c];
    Image out{width, height, std::vector<std::uint8_t>(std::size_t(width) * height * 4)};
    std::vector<float> row(std::size_t(width) * 4);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::fill(row.begin(), row.end(), 0.0f);
        for (std::size_t k = 0; k < ty[y].weights.size(); ++k) {
            const float* in = rows.data() + (ty[y].first + k) * width * 4;
            for (std::size_t i = 0; i < row.size(); ++i) row[i] += ty[y].weights[k] * in[i];
        }
        for (std::size_t i = 0; i < row.size(); ++i)
            out.rgba[std::size_t(y) * width * 4 + i] = static_cast<std::uint8_t>(std::clamp(row[i] + 0.5f, 0.0f, 255.0f));
    }
    return out;
}

namespace {

std::uint32_t power_of_two(std::uint32_t v, std::uint32_t max_side) {
    const std::uint32_t down = std::bit_floor(std::max(v, 4u)), limit = std::bit_floor(std::max(max_side, 4u));
    return std::min(v >= down + down / 2 ? down * 2 : down, limit);  // the nearer one
}

// averaging shortens normals; without this small mip levels would look flat
void renormalize(Image& img) {
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
        float n[3];
        for (int c = 0; c < 3; ++c) n[c] = img.rgba[i + c] / 127.5f - 1;
        const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len < 1e-3f) continue;
        for (int c = 0; c < 3; ++c)
            img.rgba[i + c] = static_cast<std::uint8_t>(std::clamp((n[c] / len + 1) * 127.5f + 0.5f, 0.0f, 255.0f));
    }
}

}  // namespace

std::vector<std::uint8_t> write_dds(const Image& source, TextureKind kind, std::uint32_t max_side) {
    Image img = resample(source, power_of_two(source.width, max_side), power_of_two(source.height, max_side));
    const std::uint32_t mips = static_cast<std::uint32_t>(std::bit_width(std::max(img.width, img.height)));
    const std::size_t block = kind == TextureKind::Color || kind == TextureKind::Gray ? 8 : 16;
    std::vector<std::uint8_t> out;
    auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    const bool dx10 = kind == TextureKind::Normal;
    for (char c : std::string_view("DDS ")) out.push_back(static_cast<std::uint8_t>(c));
    u32(124);
    // caps, height, width, pixel format, mip count and, but for the DX10 ones, the first level's size
    u32(dx10 ? 0x21007 : 0xa1007);
    u32(img.height);
    u32(img.width);
    u32(dx10 ? 0 : static_cast<std::uint32_t>(std::size_t(img.width / 4) * (img.height / 4) * block));
    u32(0);
    u32(mips);
    for (int i = 0; i < 11; ++i) u32(0);
    u32(32);
    u32(4);  // a four-character code
    for (char c : std::string_view(dx10 ? "DX10" : kind == TextureKind::Gray ? "ATI1" : kind == TextureKind::Color ? "DXT1" : "DXT5"))
        out.push_back(static_cast<std::uint8_t>(c));
    for (int i = 0; i < 5; ++i) u32(0);
    u32(0x401008);  // texture, mip map, complex
    for (int i = 0; i < 4; ++i) u32(0);
    if (dx10)
        for (std::uint32_t v : {83u, 3u, 0u, 1u, 0u}) u32(v);  // BC5, a 2D texture, one of it

    for (std::uint32_t level = 0;; ++level) {
        const std::uint32_t bw = (img.width + 3) / 4, bh = (img.height + 3) / 4;
        std::size_t at = out.size();
        out.resize(at + std::size_t(bw) * bh * block);
        for (std::uint32_t by = 0; by < bh; ++by)
            for (std::uint32_t bx = 0; bx < bw; ++bx, at += block) {
                std::uint8_t px[64], gray[16], rg[32];
                for (std::uint32_t i = 0; i < 16; ++i) {
                    const std::size_t x = std::min(bx * 4 + i % 4, img.width - 1), y = std::min(by * 4 + i / 4, img.height - 1);
                    std::memcpy(px + i * 4, img.rgba.data() + (y * img.width + x) * 4, 4);
                    gray[i] = px[i * 4];
                    rg[i * 2] = px[i * 4];
                    rg[i * 2 + 1] = px[i * 4 + 1];
                }
                switch (kind) {
                case TextureKind::Color: stb_compress_dxt_block(out.data() + at, px, 0, STB_DXT_HIGHQUAL); break;
                case TextureKind::ColorAlpha: stb_compress_dxt_block(out.data() + at, px, 1, STB_DXT_HIGHQUAL); break;
                case TextureKind::Gray: stb_compress_bc4_block(out.data() + at, gray); break;
                case TextureKind::Normal: stb_compress_bc5_block(out.data() + at, rg); break;
                }
            }
        if (level + 1 == mips) break;
        img = resample(img, std::max(1u, img.width / 2), std::max(1u, img.height / 2));
        if (kind == TextureKind::Normal) renormalize(img);
    }
    return out;
}

std::vector<std::uint8_t> gzip(std::span<const std::uint8_t> bytes) {
    if (bytes.size() > 0x7fffffff) throw Error("gzip: too large");
    z_stream z{};
    if (deflateInit2(&z, 9, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) throw Error("gzip: could not start");
    std::vector<std::uint8_t> out(deflateBound(&z, static_cast<uLong>(bytes.size())) + 32);
    z.next_in = const_cast<Bytef*>(bytes.data());
    z.avail_in = static_cast<uInt>(bytes.size());
    z.next_out = out.data();
    z.avail_out = static_cast<uInt>(out.size());
    const int r = deflate(&z, Z_FINISH);
    out.resize(z.total_out);
    deflateEnd(&z);
    if (r != Z_STREAM_END) throw Error("gzip: could not compress");
    return out;
}

}  // namespace x4
