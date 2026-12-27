// XMF reader; every offset and count is checked against the file before use (docs/formats/xmf.md)
#include "x4/xmf.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

#include "x4/error.h"
#include "x4/inflate.h"

namespace x4 {
namespace {

constexpr std::size_t kHeaderSize = 0x40;        // what version 3 writes; desc_offset says where descriptors start
constexpr std::size_t kHeaderRead = 0x36;        // the fields this reader uses
constexpr std::size_t kDescSize = 0xBC;          // 0x3C fixed + 16 elements of 8 bytes
constexpr std::size_t kMaxElements = 16;
constexpr std::size_t kMaxBuffer = 512u << 20;   // decompressed bytes per buffer; far above any game file
constexpr std::size_t kDeflateRatio = 1032;      // deflate cannot expand more than this, so a bigger claim is a lie

std::uint32_t u32(std::span<const std::uint8_t> d, std::size_t o) {
    return std::uint32_t(d[o]) | std::uint32_t(d[o + 1]) << 8 | std::uint32_t(d[o + 2]) << 16 | std::uint32_t(d[o + 3]) << 24;
}
float f32(std::span<const std::uint8_t> d, std::size_t o) { return std::bit_cast<float>(u32(d, o)); }
void put32(std::vector<std::uint8_t>& d, std::size_t o, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) d[o + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

float half(std::uint16_t h) {
    int e = (h >> 10) & 0x1f, m = h & 0x3ff;
    float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(float(m | 0x400), e - 25);
    return (h & 0x8000) ? -v : v;
}

// one element of one item as up to 4 floats; false for a type this reader does not decode
bool decode(const std::uint8_t* p, std::uint32_t type, float out[4]) {
    auto s16 = [&](int i) { return std::int16_t(p[i * 2] | p[i * 2 + 1] << 8); };
    auto u16 = [&](int i) { return std::uint16_t(p[i * 2] | p[i * 2 + 1] << 8); };
    out[0] = out[1] = out[2] = 0;
    out[3] = 1;
    switch (type) {
    case kFloat1: case kFloat2: case kFloat3: case kFloat4:
        for (std::uint32_t i = 0; i <= type; ++i) std::memcpy(&out[i], p + 4 * i, 4);
        return true;
    case kD3dColor:  // ARGB in a little-endian dword: bytes B G R A, x is red; signed per byte (docs: "Normals")
        out[0] = p[2] / 127.5f - 1; out[1] = p[1] / 127.5f - 1; out[2] = p[0] / 127.5f - 1; out[3] = p[3] / 127.5f - 1;
        return true;
    case kUbyte4N:
        for (int i = 0; i < 4; ++i) out[i] = p[i] / 255.0f;
        return true;
    case kUbyte4:
        for (int i = 0; i < 4; ++i) out[i] = p[i];
        return true;
    case kShort2N: case kShort4N:
        for (int i = 0; i < (type == kShort2N ? 2 : 4); ++i) out[i] = std::max(-1.0f, s16(i) / 32767.0f);
        return true;
    case kUshort2N: case kUshort4N:
        for (int i = 0; i < (type == kUshort2N ? 2 : 4); ++i) out[i] = u16(i) / 65535.0f;
        return true;
    case kShort2: case kShort4:
        for (int i = 0; i < (type == kShort2 ? 2 : 4); ++i) out[i] = s16(i);
        return true;
    case kFloat16x2: case kFloat16x4:
        for (int i = 0; i < (type == kFloat16x2 ? 2 : 4); ++i) out[i] = half(u16(i));
        return true;
    case kDec3N: {
        std::uint32_t v = std::uint32_t(p[0]) | p[1] << 8 | p[2] << 16 | std::uint32_t(p[3]) << 24;
        for (int i = 0; i < 3; ++i) {
            int c = int((v >> (10 * i)) & 0x3ff);
            if (c & 0x200) c -= 0x400;
            out[i] = std::max(-1.0f, c / 511.0f);
        }
        return true;
    }
    default:
        return false;
    }
}

}  // namespace

const char* xmf_type_name(std::uint32_t t) {
    static const char* n[] = {"FLOAT1", "FLOAT2", "FLOAT3", "FLOAT4", "D3DCOLOR", "UBYTE4", "SHORT2", "SHORT4", "UBYTE4N",
                              "SHORT2N", "SHORT4N", "USHORT2N", "USHORT4N", "UDEC3", "DEC3N", "FLOAT16_2", "FLOAT16_4"};
    return t < std::size(n) ? n[t] : "?";
}

const char* xmf_usage_name(std::uint32_t u) {
    static const char* n[] = {"POSITION", "BLENDWEIGHT", "BLENDINDICES", "NORMAL", "PSIZE", "TEXCOORD",
                              "TANGENT", "BINORMAL", "TESSFACTOR", "POSITIONT", "COLOR"};
    return u < std::size(n) ? n[u] : "?";
}

std::size_t xmf_type_size(std::uint32_t t) {
    static const std::uint8_t s[] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8};
    return t < std::size(s) ? s[t] : 0;
}

std::vector<XmfElement> XmfBuffer::layout() const {
    if (!elements.empty() || is_index()) return elements;
    if (format == kXmfDeclared || xmf_type_size(format) == 0) return {};
    return {XmfElement{format, static_cast<std::uint8_t>(type <= kColor ? type : 0xff),
                       static_cast<std::uint8_t>(usage_index), 0}};
}

XmfFile read_xmf(std::span<const std::uint8_t> d, bool load_data) {
    if (d.size() < kHeaderRead) throw Error("xmf: file too short for the header");
    if (std::memcmp(d.data(), "XUMF", 4) != 0) throw Error("xmf: not an XMF file (magic)");
    XmfFile f;
    f.file_size = d.size();
    f.version = d[4];
    f.big_endian = d[5] != 0;
    f.desc_offset = d[6];
    std::size_t nbuf = d[8];
    f.desc_size = d[9];
    std::size_t nmat = d[10];
    f.material_size = d[11];
    f.culling_cw = d[12];
    f.right_hand = d[13];
    f.vertex_count = u32(d, 0x0e);
    f.index_count = u32(d, 0x12);
    f.primitive = u32(d, 0x16);
    f.optimization = u32(d, 0x1a);
    for (int i = 0; i < 3; ++i) {
        f.bbox_center[i] = f32(d, 0x1e + 4 * i);
        f.bbox_size[i] = f32(d, 0x2a + 4 * i);
    }
    if (f.big_endian) throw Error("xmf: big-endian files are not supported (none seen in X4)");
    if (f.version != 3) f.notes.push_back(std::format("version {} (3 expected)", f.version));
    if (f.desc_offset < kHeaderRead) throw Error(std::format("xmf: descriptor offset {} inside the header", f.desc_offset));
    if (nbuf && f.desc_size < kDescSize) throw Error(std::format("xmf: descriptor size {} < {}", f.desc_size, kDescSize));
    if (nmat && f.material_size < 8) throw Error(std::format("xmf: material size {} < 8", f.material_size));
    std::size_t mat_at = std::size_t(f.desc_offset) + nbuf * f.desc_size;
    f.data_start = mat_at + nmat * f.material_size;
    if (f.data_start > d.size()) throw Error("xmf: descriptors and materials run past the end of the file");

    for (std::size_t i = 0; i < nbuf; ++i) {
        std::size_t o = f.desc_offset + i * f.desc_size;
        XmfBuffer b;
        b.type = u32(d, o);
        b.usage_index = u32(d, o + 4);
        b.data_offset = u32(d, o + 8);
        std::uint32_t comp = u32(d, o + 0x0c);
        b.unknown[0] = u32(d, o + 0x10);
        b.format = u32(d, o + 0x14);
        b.stored_size = u32(d, o + 0x18);
        b.item_count = u32(d, o + 0x1c);
        b.item_size = u32(d, o + 0x20);
        b.sections = u32(d, o + 0x24);
        for (int k = 0; k < 4; ++k) b.unknown[1 + k] = u32(d, o + 0x28 + 4 * k);
        std::uint32_t nel = u32(d, o + 0x38);
        if (comp > 1) throw Error(std::format("xmf: buffer {}: compression flag {}", i, comp));
        b.compressed = comp == 1;
        if (nel > kMaxElements) throw Error(std::format("xmf: buffer {}: {} vertex elements (16 at most)", i, nel));
        std::uint32_t at = 0;
        for (std::uint32_t e = 0; e < nel; ++e) {
            std::size_t eo = o + 0x3c + e * 8;
            XmfElement el{u32(d, eo), d[eo + 4], d[eo + 5], at};
            std::size_t sz = xmf_type_size(el.type);
            if (sz == 0) throw Error(std::format("xmf: buffer {}: unknown element type {}", i, el.type));
            at += static_cast<std::uint32_t>(sz);
            b.elements.push_back(el);
        }
        bool usual = true;
        for (std::uint32_t e = 0; e < kMaxElements; ++e) {
            const std::size_t eo = o + 0x3c + e * 8;
            usual &= e < nel ? d[eo + 6] == 0 && d[eo + 7] == 0 : u32(d, eo) == 0xffffffffu && u32(d, eo + 4) == 0;
        }
        if (!usual) b.odd_slots.assign(d.begin() + static_cast<std::ptrdiff_t>(o + 0x3c), d.begin() + static_cast<std::ptrdiff_t>(o + 0x3c + kMaxElements * 8));
        if (b.is_index()) {
            std::uint32_t want = b.format == kXmfIndex16 ? 2 : 4;
            if (b.item_size != want) throw Error(std::format("xmf: buffer {}: index size {} for format {}", i, b.item_size, b.format));
        } else if (!b.elements.empty()) {
            if (at > b.item_size) throw Error(std::format("xmf: buffer {}: elements need {} bytes, items have {}", i, at, b.item_size));
            if (at < b.item_size) f.notes.push_back(std::format("buffer {}: {} unused bytes per item", i, b.item_size - at));
            if (b.format != kXmfDeclared) f.notes.push_back(std::format("buffer {}: elements with format {}", i, b.format));
        } else if (xmf_type_size(b.format) != b.item_size) {
            f.notes.push_back(std::format("buffer {}: no elements, format {}, item size {}", i, b.format, b.item_size));
        }
        if (b.sections != 1) f.notes.push_back(std::format("buffer {}: {} sections", i, b.sections));
        std::uint64_t raw = std::uint64_t(b.item_count) * b.item_size;
        if (raw > kMaxBuffer) throw Error(std::format("xmf: buffer {}: {} bytes declared", i, raw));
        std::uint64_t stored = b.compressed ? b.stored_size : raw;
        if (!b.compressed && b.stored_size != 0 && b.stored_size != raw)
            f.notes.push_back(std::format("buffer {}: stored size {} for {} plain bytes", i, b.stored_size, raw));
        if (b.compressed && raw > stored * kDeflateRatio + 64)
            throw Error(std::format("xmf: buffer {}: {} bytes cannot come from a {}-byte stream", i, raw, stored));
        std::uint64_t begin = f.data_start + std::uint64_t(b.data_offset);
        if (begin + stored > d.size()) throw Error(std::format("xmf: buffer {} runs past the end of the file", i));
        f.data_end = std::max<std::size_t>(f.data_end, static_cast<std::size_t>(begin + stored));
        if (load_data) {
            auto src = d.subspan(static_cast<std::size_t>(begin), static_cast<std::size_t>(stored));
            if (b.compressed) {
                try {
                    b.data = zlib_inflate(src, static_cast<std::size_t>(raw));
                } catch (const Error& e) {
                    throw Error(std::format("xmf: buffer {}: {}", i, e.what()));
                }
            } else {
                b.data.assign(src.begin(), src.end());
            }
        }
        f.buffers.push_back(std::move(b));
    }
    if (f.data_end == 0) f.data_end = f.data_start;
    if (f.data_end < d.size()) f.notes.push_back(std::format("{} trailing bytes", d.size() - f.data_end));

    for (std::size_t i = 0; i < nmat; ++i) {
        std::size_t o = mat_at + i * f.material_size;
        XmfMaterial m;
        m.first = u32(d, o);
        m.count = u32(d, o + 4);
        const char* s = reinterpret_cast<const char*>(d.data() + o + 8);
        m.name.assign(s, strnlen(s, f.material_size - 8));
        f.materials.push_back(std::move(m));
    }
    return f;
}

Mesh xmf_mesh(const XmfFile& f) {
    Mesh m;
    struct Pick {
        const XmfBuffer* buf = nullptr;
        XmfElement el;
    };
    Pick pos, nrm, uv, uv1, uv2, uv3, color[3];
    const XmfBuffer* ib = nullptr;
    for (auto& b : f.buffers) {
        if (b.is_index()) {
            if (!ib) ib = &b;
            continue;
        }
        for (auto& e : b.layout()) {
            if (e.usage == kPosition && !pos.buf) pos = {&b, e};
            else if (e.usage == kNormal && e.usage_index == 0 && !nrm.buf) nrm = {&b, e};
            else if (e.usage == kColor && e.usage_index < 3 && e.type == kD3dColor && !color[e.usage_index].buf)
                color[e.usage_index] = {&b, e};
            else if (e.usage == kTexcoord && e.usage_index == 0 && !uv.buf) uv = {&b, e};
            else if (e.usage == kTexcoord && e.usage_index == 1 && !uv1.buf) uv1 = {&b, e};
            else if (e.usage == kTexcoord && e.usage_index == 2 && !uv2.buf) uv2 = {&b, e};
            else if (e.usage == kTexcoord && e.usage_index == 3 && !uv3.buf) uv3 = {&b, e};
        }
    }
    if (!pos.buf) throw Error("xmf: no position element");
    const std::size_t n = pos.buf->item_count;
    auto fetch = [&](const Pick& p, std::vector<float>& out, int comps) {
        if (!p.buf) return;
        if (p.buf->data.size() < std::size_t(p.buf->item_count) * p.buf->item_size) throw Error("xmf: buffer data not loaded");
        if (p.buf->item_count < n) return;  // a buffer for fewer vertices cannot belong to these
        float v[4];
        if (!decode(p.buf->data.data(), p.el.type, v)) return;  // unknown encoding: leave the attribute out
        out.resize(n * comps);
        for (std::size_t i = 0; i < n; ++i) {
            decode(p.buf->data.data() + i * p.buf->item_size + p.el.offset, p.el.type, v);
            for (int c = 0; c < comps; ++c) out[i * comps + c] = v[c];
        }
    };
    if (pos.buf->item_count && pos.el.type != kFloat3 && pos.el.type != kFloat4 && pos.el.type != kFloat16x4 &&
        pos.el.type != kShort4N)
        throw Error(std::format("xmf: position type {} not supported", xmf_type_name(pos.el.type)));
    fetch(pos, m.positions, 3);
    if (m.positions.size() != n * 3) throw Error("xmf: positions could not be read");
    fetch(nrm, m.normals, 3);
    fetch(uv, m.uvs, 2);
    fetch(uv1, m.uvs1, 2);
    fetch(uv2, m.uvs2, 2);
    fetch(uv3, m.uvs3, 2);
    for (int c = 0; c < 3; ++c) {
        const Pick& p = color[c];
        if (!p.buf || p.buf->item_count < n || p.buf->data.size() < std::size_t(p.buf->item_count) * p.buf->item_size) continue;
        auto& out = c == 0 ? m.colors : c == 1 ? m.masks : m.finish;
        out.resize(n * 4);
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint8_t* q = p.buf->data.data() + i * p.buf->item_size + p.el.offset;  // B G R A
            for (int k = 0; k < 4; ++k) out[i * 4 + k] = q[k == 3 ? 3 : 2 - k];
        }
    }

    if (ib) {
        if (ib->data.size() < std::size_t(ib->item_count) * ib->item_size) throw Error("xmf: index data not loaded");
        std::vector<std::uint32_t> idx(ib->item_count);
        for (std::size_t i = 0; i < idx.size(); ++i) {
            idx[i] = ib->item_size == 2 ? std::uint32_t(ib->data[i * 2] | ib->data[i * 2 + 1] << 8)
                                        : u32(ib->data, i * 4);
            if (idx[i] >= n) throw Error(std::format("xmf: index {} = {} >= {} vertices", i, idx[i], n));
        }
        if (f.primitive == 4) {
            m.indices = std::move(idx);
            m.indices.resize(m.indices.size() / 3 * 3);
        } else if (f.primitive == 5) {  // strip -> list, every other triangle flipped to keep the winding
            for (std::size_t i = 2; i < idx.size(); ++i) {
                std::uint32_t a = idx[i - 2], b = idx[i - 1], c = idx[i];
                if (i % 2) std::swap(a, b);
                m.indices.insert(m.indices.end(), {a, b, c});
            }
        } else {
            throw Error(std::format("xmf: primitive type {} not supported", f.primitive));
        }
    } else if (f.primitive == 4) {  // no index buffer: vertices in order
        for (std::uint32_t i = 0; i + 2 < n; i += 3) m.indices.insert(m.indices.end(), {i, i + 1, i + 2});
    }
    // material ranges index the triangle list; clamp a range that runs past it (noted by the caller via counts)
    if (f.primitive == 4)
        for (auto& mat : f.materials) {
            std::uint64_t end = std::min<std::uint64_t>(std::uint64_t(mat.first) + mat.count, m.indices.size());
            if (mat.first >= end) continue;
            m.groups.push_back({mat.name, mat.first, static_cast<std::uint32_t>(end - mat.first)});
        }
    // indices no material covers (2 game files leave a gap) go into an unnamed group, so nothing is dropped
    if (!m.groups.empty()) {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> spans;
        for (auto& g : m.groups) spans.push_back({g.first, g.first + g.count});
        std::sort(spans.begin(), spans.end());
        std::uint32_t at = 0;
        std::vector<MeshGroup> gaps;
        auto gap = [&](std::uint32_t from, std::uint32_t to) {
            MeshGroup g;
            g.first = from / 3 * 3;  // whole triangles
            g.count = to > g.first ? (to - g.first) / 3 * 3 : 0;
            if (g.count) gaps.push_back(std::move(g));
        };
        for (auto& [b, e] : spans) {
            if (b > at) gap(at, b);
            at = std::max(at, e);
        }
        if (at < m.indices.size()) gap(at, static_cast<std::uint32_t>(m.indices.size()));
        m.groups.insert(m.groups.end(), gaps.begin(), gaps.end());
    }
    return m;
}

std::vector<std::uint8_t> write_xmf(const XmfFile& f) {
    const std::size_t nbuf = f.buffers.size(), nmat = f.materials.size();
    if (nbuf > 255 || nmat > 255) throw Error("xmf: at most 255 buffers and materials");
    const std::size_t data_start = kHeaderSize + nbuf * kDescSize + nmat * 136;
    std::vector<std::vector<std::uint8_t>> blobs;
    for (auto& b : f.buffers) blobs.push_back(b.compressed ? zlib_deflate(b.data) : b.data);
    std::vector<std::uint8_t> d(data_start, 0);
    std::memcpy(d.data(), "XUMF", 4);
    d[4] = f.version ? f.version : 3;
    d[6] = kHeaderSize;
    d[8] = static_cast<std::uint8_t>(nbuf);
    d[9] = kDescSize;
    d[10] = static_cast<std::uint8_t>(nmat);
    d[11] = nmat ? 136 : static_cast<std::uint8_t>(f.material_size ? f.material_size : 136);
    d[12] = f.culling_cw;
    d[13] = f.right_hand;
    put32(d, 0x0e, f.vertex_count);
    put32(d, 0x12, f.index_count);
    put32(d, 0x16, f.primitive);
    put32(d, 0x1a, f.optimization);
    for (std::size_t i = 0; i < 3; ++i) {
        put32(d, 0x1e + 4 * i, std::bit_cast<std::uint32_t>(f.bbox_center[i]));
        put32(d, 0x2a + 4 * i, std::bit_cast<std::uint32_t>(f.bbox_size[i]));
    }
    std::uint32_t off = 0;
    for (std::size_t i = 0; i < nbuf; ++i) {
        auto& b = f.buffers[i];
        if (b.elements.size() > kMaxElements) throw Error("xmf: 16 elements at most");
        std::size_t o = kHeaderSize + i * kDescSize;
        put32(d, o, b.type);
        put32(d, o + 4, b.usage_index);
        put32(d, o + 8, off);
        put32(d, o + 0x0c, b.compressed);
        put32(d, o + 0x10, b.unknown[0]);
        put32(d, o + 0x14, b.format);
        put32(d, o + 0x18, static_cast<std::uint32_t>(blobs[i].size()));
        put32(d, o + 0x1c, b.item_count);
        put32(d, o + 0x20, b.item_size);
        put32(d, o + 0x24, b.sections ? b.sections : 1);
        for (std::size_t k = 0; k < 4; ++k) put32(d, o + 0x28 + 4 * k, b.unknown[1 + k]);
        put32(d, o + 0x38, static_cast<std::uint32_t>(b.elements.size()));
        const bool odd = b.odd_slots.size() == kMaxElements * 8;
        if (odd) std::copy(b.odd_slots.begin(), b.odd_slots.end(), d.begin() + static_cast<std::ptrdiff_t>(o + 0x3c));
        for (std::size_t e = 0; e < kMaxElements; ++e) {  // unused slots: type 0xffffffff, as the game's files
            std::size_t eo = o + 0x3c + e * 8;
            if (e < b.elements.size()) {
                put32(d, eo, b.elements[e].type);
                d[eo + 4] = b.elements[e].usage;
                d[eo + 5] = b.elements[e].usage_index;
            } else if (!odd) {
                put32(d, eo, 0xffffffffu);
            }
        }
        off += static_cast<std::uint32_t>(blobs[i].size());
    }
    for (std::size_t i = 0; i < nmat; ++i) {
        std::size_t o = kHeaderSize + nbuf * kDescSize + i * 136;
        put32(d, o, f.materials[i].first);
        put32(d, o + 4, f.materials[i].count);
        std::memcpy(d.data() + o + 8, f.materials[i].name.data(), std::min<std::size_t>(f.materials[i].name.size(), 127));
    }
    for (auto& b : blobs) d.insert(d.end(), b.begin(), b.end());
    return d;
}

}  // namespace x4
