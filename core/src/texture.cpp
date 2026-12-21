// gzip, DDS -> RGBA8 (block formats by third_party/bcdec), shrinking and PNG writing (docs/formats/texture.md)
#include "x4/texture.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

#include <zlib.h>

#include "x4/error.h"
#include "x4/inflate.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#pragma warning(disable : 4505)  // (static decoders we do not call)
#endif
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include <bcdec.h>
#ifdef _MSC_VER
#pragma warning(pop)
#pragma warning(disable : 4505)  // reported at the end of the file, past the pop
#endif

namespace x4 {
namespace {

// Direct3D 11's own limits; the game's largest texture is 8192
constexpr std::uint32_t kMaxSide = 16384, kMaxDepth = 2048, kMaxArray = 2048;

std::uint32_t u32(std::span<const std::uint8_t> b, std::size_t at) {
    if (at > b.size() || b.size() - at < 4) throw Error("texture: header ends early");
    return b[at] | std::uint32_t{b[at + 1]} << 8 | std::uint32_t{b[at + 2]} << 16 | std::uint32_t{b[at + 3]} << 24;
}

constexpr std::uint32_t fourcc(const char (&s)[5]) {
    return static_cast<std::uint32_t>(s[0]) | static_cast<std::uint32_t>(s[1]) << 8 |
           static_cast<std::uint32_t>(s[2]) << 16 | static_cast<std::uint32_t>(s[3]) << 24;
}

std::uint32_t block_bytes(PixelFormat f) {
    switch (f) {
        case PixelFormat::BC1:
        case PixelFormat::BC4: return 8;
        case PixelFormat::BC2:
        case PixelFormat::BC3:
        case PixelFormat::BC5:
        case PixelFormat::BC7: return 16;
        default: return 0;
    }
}

// bytes of one slice of w x h
std::uint64_t slice_bytes(const DdsInfo& d, std::uint32_t w, std::uint32_t h) {
    if (auto b = block_bytes(d.format)) return std::uint64_t{(w + 3) / 4} * ((h + 3) / 4) * b;
    return std::uint64_t{w} * (d.bits / 8) * h;
}

std::uint32_t mip_side(std::uint32_t side, std::uint32_t mip) { return mip > 31 ? 1 : std::max(1u, side >> mip); }

void set_masks(DdsInfo& d, std::uint32_t bits, std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a) {
    d.format = PixelFormat::Masks;
    d.bits = bits;
    d.masks[0] = r, d.masks[1] = g, d.masks[2] = b, d.masks[3] = a;
}

void set_dxgi(DdsInfo& d, std::uint32_t f) {
    d.format_name = std::format("dxgi {}", f);
    switch (f) {  // DXGI_FORMAT values; typeless, unorm and srgb of one layout decode alike. Signed ones are not used
        case 9: case 10: d.format = PixelFormat::Rgba16F; d.bits = 64; break;
        case 27: case 28: case 29: set_masks(d, 32, 0xff, 0xff00, 0xff0000, 0xff000000); break;
        case 48: case 49: set_masks(d, 16, 0xff, 0xff00, 0, 0); break;
        case 60: case 61: set_masks(d, 8, 0xff, 0xff, 0xff, 0); break;
        case 65: set_masks(d, 8, 0, 0, 0, 0xff); break;
        case 70: case 71: case 72: d.format = PixelFormat::BC1; break;
        case 73: case 74: case 75: d.format = PixelFormat::BC2; break;
        case 76: case 77: case 78: d.format = PixelFormat::BC3; break;
        case 79: case 80: d.format = PixelFormat::BC4; break;
        case 82: case 83: d.format = PixelFormat::BC5; break;
        case 87: case 90: case 91: set_masks(d, 32, 0xff0000, 0xff00, 0xff, 0xff000000); break;
        case 88: case 92: case 93: set_masks(d, 32, 0xff0000, 0xff00, 0xff, 0); break;
        case 97: case 98: case 99: d.format = PixelFormat::BC7; break;
        default: break;
    }
}

float half_to_float(std::uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    float v = 0;
    if (e == 31) v = m ? 0.0f : 65504.0f;  // NaN: black; infinity: the largest half
    else v = std::ldexp(static_cast<float>(e ? m | 1024 : m), e ? e - 25 : -24);
    return h & 0x8000 ? -v : v;
}

std::uint8_t to_byte(float v) { return static_cast<std::uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

float srgb(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
}

// a two-channel texture is a tangent-space normal map: z is what is left of the unit length
std::uint8_t normal_z(std::uint8_t r, std::uint8_t g) {
    const float x = r / 127.5f - 1, y = g / 127.5f - 1;
    return to_byte(std::sqrt(std::max(0.0f, 1 - x * x - y * y)) * 0.5f + 0.5f);
}

void decode_blocks(PixelFormat f, const std::uint8_t* in, Image& img) {
    const std::uint32_t step = block_bytes(f);
    for (std::uint32_t y = 0; y < img.height; y += 4)
        for (std::uint32_t x = 0; x < img.width; x += 4, in += step) {
            std::uint8_t px[64];
            switch (f) {
                case PixelFormat::BC1: bcdec_bc1(in, px, 16); break;
                case PixelFormat::BC2: bcdec_bc2(in, px, 16); break;
                case PixelFormat::BC3: bcdec_bc3(in, px, 16); break;
                case PixelFormat::BC7: bcdec_bc7(in, px, 16); break;
                case PixelFormat::BC4: {
                    std::uint8_t v[16];
                    bcdec_bc4(in, v, 4);
                    for (int i = 0; i < 16; ++i) {
                        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = v[i];
                        px[i * 4 + 3] = 255;
                    }
                    break;
                }
                default: {
                    std::uint8_t v[32];
                    bcdec_bc5(in, v, 8);
                    for (int i = 0; i < 16; ++i) {
                        px[i * 4] = v[i * 2];
                        px[i * 4 + 1] = v[i * 2 + 1];
                        px[i * 4 + 2] = normal_z(v[i * 2], v[i * 2 + 1]);
                        px[i * 4 + 3] = 255;
                    }
                }
            }
            // (blocks at the right and bottom edge reach past the picture)
            const std::uint32_t w = std::min(4u, img.width - x), h = std::min(4u, img.height - y);
            for (std::uint32_t row = 0; row < h; ++row)
                std::memcpy(&img.rgba[(std::size_t{y + row} * img.width + x) * 4], px + row * 16, w * 4);
        }
}

void decode_masks(const DdsInfo& d, const std::uint8_t* in, Image& img) {
    struct Channel {
        std::uint32_t mask, max;
        int shift;
    } ch[4];
    for (int c = 0; c < 4; ++c) {
        const std::uint32_t m = d.masks[c];
        const int shift = m ? std::countr_zero(m) : 0;
        ch[c] = {m, m >> shift, shift};
    }
    const bool no_colour = !d.masks[0] && !d.masks[1] && !d.masks[2];  // alpha only (fonts): white ink
    const std::uint32_t bytes = d.bits / 8;
    std::uint8_t* out = img.rgba.data();
    for (std::size_t i = 0, n = std::size_t{img.width} * img.height; i < n; ++i, in += bytes, out += 4) {
        std::uint32_t v = 0;
        for (std::uint32_t b = 0; b < bytes; ++b) v |= std::uint32_t{in[b]} << (8 * b);
        for (int c = 0; c < 4; ++c) {
            const std::uint32_t part = (v & ch[c].mask) >> ch[c].shift;
            if (!ch[c].mask) out[c] = c == 3 || no_colour ? 255 : 0;
            else if (ch[c].max == 255) out[c] = static_cast<std::uint8_t>(part);
            else out[c] = static_cast<std::uint8_t>((std::uint64_t{part} * 255 + ch[c].max / 2) / ch[c].max);
        }
    }
}

void be32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int sh = 24; sh >= 0; sh -= 8) out.push_back(static_cast<std::uint8_t>(v >> sh));
}

void png_chunk(std::vector<std::uint8_t>& out, const char* type, std::span<const std::uint8_t> body) {
    be32(out, static_cast<std::uint32_t>(body.size()));
    const std::size_t from = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), body.begin(), body.end());
    be32(out, static_cast<std::uint32_t>(crc32_z(0, out.data() + from, out.size() - from)));
}

}  // namespace

const char* to_string(PixelFormat f) {
    switch (f) {
        case PixelFormat::BC1: return "BC1";
        case PixelFormat::BC2: return "BC2";
        case PixelFormat::BC3: return "BC3";
        case PixelFormat::BC4: return "BC4";
        case PixelFormat::BC5: return "BC5";
        case PixelFormat::BC7: return "BC7";
        case PixelFormat::Masks: return "uncompressed";
        case PixelFormat::Rgba16F: return "RGBA16F";
        case PixelFormat::Unknown: break;
    }
    return "unknown";
}

bool is_gzip(std::span<const std::uint8_t> b) { return b.size() >= 2 && b[0] == 0x1f && b[1] == 0x8b; }

std::vector<std::uint8_t> gunzip(std::span<const std::uint8_t> b) {
    if (!is_gzip(b) || b.size() < 18) throw Error("gzip: not a gzip file");
    if (b[2] != 8) throw Error("gzip: unknown compression method");
    const std::uint8_t flags = b[3];
    if (flags & 0xe0) throw Error("gzip: reserved flags set");
    const std::size_t end = b.size() - 8;  // the trailer: CRC-32, size
    std::size_t p = 10;
    if (flags & 4) {  // extra field
        if (end - p < 2) throw Error("gzip: header ends early");
        const std::size_t n = b[p] | std::size_t{b[p + 1]} << 8;
        p += 2;
        if (end - p < n) throw Error("gzip: header ends early");
        p += n;
    }
    for (int text : {8, 16})  // file name, comment: zero-terminated
        if (flags & text) {
            while (p < end && b[p]) ++p;
            if (p == end) throw Error("gzip: header ends early");
            ++p;
        }
    if (flags & 2) {  // header checksum
        if (end - p < 2) throw Error("gzip: header ends early");
        p += 2;
    }
    std::size_t used = 0;
    auto out = raw_inflate(b.subspan(p, end - p), u32(b, end + 4), &used);
    if (used != end - p) throw Error("gzip: data behind the first member");
    if (crc32_z(0, out.data(), out.size()) != u32(b, end)) throw Error("gzip: checksum mismatch");
    return out;
}

DdsInfo dds_info(std::span<const std::uint8_t> b) {
    if (b.size() < 128 || std::memcmp(b.data(), "DDS ", 4) != 0) throw Error("dds: not a DDS file");
    if (u32(b, 4) != 124 || u32(b, 76) != 32) throw Error("dds: bad header size");
    DdsInfo d;
    d.height = u32(b, 12);
    d.width = u32(b, 16);
    const std::uint32_t depth = u32(b, 24), pf_flags = u32(b, 80), cc = u32(b, 84), bits = u32(b, 88);
    const std::uint32_t caps2 = u32(b, 112);
    d.mips = std::max(1u, u32(b, 28));  // 0 in hundreds of the game's files: one level
    d.data_offset = 128;
    bool volume = (caps2 & 0x200000) != 0;
    std::uint32_t faces = 1, array = 1;
    if (caps2 & 0x200) {
        d.cube = true;
        faces = static_cast<std::uint32_t>(std::popcount(caps2 & 0xfc00));
        if (!faces) faces = 6;
    }
    if (pf_flags & 4) {
        const std::string name(reinterpret_cast<const char*>(b.data()) + 84, 4);
        const bool printable = std::all_of(name.begin(), name.end(), [](char c) { return c >= ' ' && c < 127; });
        d.format_name = printable ? name : std::format("d3dfmt {}", cc);
        if (cc == fourcc("DXT1")) d.format = PixelFormat::BC1;
        else if (cc == fourcc("DXT2") || cc == fourcc("DXT3")) d.format = PixelFormat::BC2;
        else if (cc == fourcc("DXT4") || cc == fourcc("DXT5")) d.format = PixelFormat::BC3;
        else if (cc == fourcc("ATI1") || cc == fourcc("BC4U")) d.format = PixelFormat::BC4;
        else if (cc == fourcc("ATI2") || cc == fourcc("BC5U")) d.format = PixelFormat::BC5;
        else if (cc == 113) d.format = PixelFormat::Rgba16F, d.bits = 64;  // D3DFMT_A16B16G16R16F
        else if (cc == fourcc("DX10")) {
            set_dxgi(d, u32(b, 128));
            volume = u32(b, 132) == 4;  // D3D10_RESOURCE_DIMENSION_TEXTURE3D
            if (u32(b, 136) & 4) d.cube = true, faces = 6;
            array = std::max(1u, u32(b, 140));
            d.data_offset = 148;
        }
    } else if (bits == 8 || bits == 16 || bits == 24 || bits == 32) {
        std::uint32_t r = u32(b, 92), g = u32(b, 96), bl = u32(b, 100), a = u32(b, 104);
        if (pf_flags & 0x20000) g = bl = r;  // luminance
        if (pf_flags & 2) r = g = bl = 0;    // alpha only
        if (!(pf_flags & 3)) a = 0;          // (the mask means nothing without the flag)
        set_masks(d, bits, r, g, bl, a);
        d.format_name = std::format("{}-bit {:x}/{:x}/{:x}/{:x}", bits, r, g, bl, a);
    }
    if (volume) d.depth = std::max(1u, depth), d.cube = false, faces = array = 1;
    if (!d.width || !d.height || d.width > kMaxSide || d.height > kMaxSide || d.depth > kMaxDepth || array > kMaxArray)
        throw Error(std::format("dds: impossible size {}x{}x{}, {} layers", d.width, d.height, d.depth, array));
    if (d.mips > 15) throw Error("dds: too many mip levels");
    d.layers = array * faces;
    return d;
}

Image decode_dds(std::span<const std::uint8_t> b, std::uint32_t mip, std::uint32_t layer) {
    const DdsInfo d = dds_info(b);
    if (d.format == PixelFormat::Unknown) throw Error("dds: unsupported pixel format " + d.format_name);
    if (mip >= d.mips) throw Error("dds: no such mip level");
    // the file holds each layer's whole mip chain in turn; a volume has one chain whose levels lose depth too
    std::uint64_t before = 0, chain = 0;
    for (std::uint32_t m = 0; m < d.mips; ++m) {
        const auto n = slice_bytes(d, mip_side(d.width, m), mip_side(d.height, m)) * mip_side(d.depth, m);
        if (m < mip) before += n;
        chain += n;
    }
    const bool volume = d.depth > 1;
    if (layer >= (volume ? mip_side(d.depth, mip) : d.layers)) throw Error("dds: no such layer");
    Image img;
    img.width = mip_side(d.width, mip);
    img.height = mip_side(d.height, mip);
    const std::uint64_t size = slice_bytes(d, img.width, img.height);
    const std::uint64_t at = d.data_offset + before + layer * (volume ? size : chain);
    if (at > b.size() || b.size() - at < size) throw Error("dds: pixel data ends early");
    img.rgba.resize(std::size_t{img.width} * img.height * 4);  // at most 8 times `size`, which is there
    const std::uint8_t* in = b.data() + at;
    if (block_bytes(d.format)) decode_blocks(d.format, in, img);
    else if (d.format == PixelFormat::Masks) decode_masks(d, in, img);
    else
        for (std::size_t i = 0; i < img.rgba.size(); ++i) {
            const float v = half_to_float(static_cast<std::uint16_t>(in[i * 2] | in[i * 2 + 1] << 8));
            img.rgba[i] = to_byte(i % 4 == 3 ? v : srgb(v));
        }
    return img;
}

Image read_texture(std::span<const std::uint8_t> file, std::uint32_t min_side) {
    std::vector<std::uint8_t> plain;
    if (is_gzip(file)) {
        plain = gunzip(file);
        file = plain;
    }
    std::uint32_t mip = 0;
    if (min_side) {
        const DdsInfo d = dds_info(file);
        const std::uint32_t side = std::max(d.width, d.height);
        while (mip + 1 < d.mips && mip_side(side, mip + 1) >= min_side) ++mip;
    }
    return decode_dds(file, mip);
}

Image shrink(const Image& img, std::uint32_t max_side) {
    const std::uint32_t side = std::max(img.width, img.height);
    if (!max_side || side <= max_side) return img;
    if (!img.width || !img.height || img.rgba.size() != std::size_t{img.width} * img.height * 4)
        throw Error("image: size does not match its pixels");
    Image out;
    auto scaled = [&](std::uint32_t s) {
        return static_cast<std::uint32_t>(std::max<std::uint64_t>(1, (std::uint64_t{s} * max_side + side / 2) / side));
    };
    out.width = scaled(img.width);
    out.height = scaled(img.height);
    // which source columns or rows an output one covers, and how much of it each fills
    struct Span {
        std::uint32_t first = 0;
        std::vector<float> weight;
    };
    auto spans = [](std::uint32_t from, std::uint32_t to) {
        std::vector<Span> v(to);
        const double r = static_cast<double>(from) / to;
        for (std::uint32_t i = 0; i < to; ++i) {
            const double a = i * r, b = std::min<double>(from, (i + 1) * r);
            v[i].first = std::min(from - 1, static_cast<std::uint32_t>(a));
            for (std::uint32_t s = v[i].first; s < from && s < b; ++s)
                v[i].weight.push_back(static_cast<float>((std::min<double>(b, s + 1.0) - std::max<double>(a, s)) / r));
        }
        return v;
    };
    const auto cols = spans(img.width, out.width), rows = spans(img.height, out.height);
    std::vector<float> narrow(std::size_t{out.width} * img.height * 4);  // columns done; colour times alpha
    for (std::uint32_t y = 0; y < img.height; ++y)
        for (std::uint32_t x = 0; x < out.width; ++x) {
            float* o = &narrow[(std::size_t{y} * out.width + x) * 4];
            const std::uint8_t* p = &img.rgba[(std::size_t{y} * img.width + cols[x].first) * 4];
            for (float w : cols[x].weight) {
                const float a = p[3] * w;
                for (int c = 0; c < 3; ++c) o[c] += p[c] * a;
                o[3] += a;
                p += 4;
            }
        }
    out.rgba.resize(std::size_t{out.width} * out.height * 4);
    const std::size_t stride = std::size_t{out.width} * 4;
    for (std::uint32_t y = 0; y < out.height; ++y)
        for (std::uint32_t x = 0; x < out.width; ++x) {
            float s[4] = {};
            std::size_t p = rows[y].first * stride + std::size_t{x} * 4;
            for (float w : rows[y].weight) {
                for (int c = 0; c < 4; ++c) s[c] += narrow[p + c] * w;
                p += stride;
            }
            std::uint8_t* o = &out.rgba[y * stride + std::size_t{x} * 4];
            for (int c = 0; c < 3; ++c)
                o[c] = s[3] > 0 ? static_cast<std::uint8_t>(std::clamp(s[c] / s[3] + 0.5f, 0.0f, 255.0f)) : 0;
            o[3] = static_cast<std::uint8_t>(std::clamp(s[3] + 0.5f, 0.0f, 255.0f));
        }
    return out;
}

std::vector<std::uint8_t> write_png(const Image& img) {
    const std::size_t stride = std::size_t{img.width} * 4;
    if (!img.width || !img.height || img.rgba.size() != stride * img.height)
        throw Error("png: size does not match the pixels");
    // each row starts with its filter: Up on every row packs drawn icons and photos well without trying all five
    std::vector<std::uint8_t> raw((stride + 1) * img.height);
    if (raw.size() > 0x7fffffff) throw Error("png: picture too large");
    for (std::uint32_t y = 0; y < img.height; ++y) {
        const std::uint8_t* row = img.rgba.data() + y * stride;
        std::uint8_t* o = raw.data() + y * (stride + 1);
        *o++ = y ? 2 : 0;
        for (std::size_t i = 0; i < stride; ++i)
            o[i] = y ? static_cast<std::uint8_t>(row[i] - row[static_cast<std::ptrdiff_t>(i) - static_cast<std::ptrdiff_t>(stride)])
                     : row[i];
    }
    uLongf packed = compressBound(static_cast<uLong>(raw.size()));
    std::vector<std::uint8_t> z(packed);
    if (compress2(z.data(), &packed, raw.data(), static_cast<uLong>(raw.size()), 6) != Z_OK)
        throw Error("png: could not compress");
    z.resize(packed);
    std::vector<std::uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    std::vector<std::uint8_t> head;
    be32(head, img.width);
    be32(head, img.height);
    head.insert(head.end(), {8, 6, 0, 0, 0});  // 8 bits a channel, RGBA, no interlace
    png_chunk(out, "IHDR", head);
    png_chunk(out, "IDAT", z);
    png_chunk(out, "IEND", {});
    return out;
}

}  // namespace x4
