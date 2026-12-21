#pragma once
// X4 geometry files (*.xmf, magic "XUMF"): header, buffer descriptors with Direct3D 9 style vertex declarations,
// zlib-compressed or plain vertex/index buffers, material index ranges. Layout and evidence: docs/formats/xmf.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "x4/mesh.h"

namespace x4 {

// D3DDECLTYPE values, as the files use them
enum XmfDeclType : std::uint32_t {
    kFloat1 = 0, kFloat2 = 1, kFloat3 = 2, kFloat4 = 3, kD3dColor = 4, kUbyte4 = 5, kShort2 = 6, kShort4 = 7,
    kUbyte4N = 8, kShort2N = 9, kShort4N = 10, kUshort2N = 11, kUshort4N = 12, kUdec3 = 13, kDec3N = 14,
    kFloat16x2 = 15, kFloat16x4 = 16,
};
// D3DDECLUSAGE values
enum XmfUsage : std::uint8_t {
    kPosition = 0, kBlendWeight = 1, kBlendIndices = 2, kNormal = 3, kPsize = 4, kTexcoord = 5, kTangent = 6,
    kBinormal = 7, kTessFactor = 8, kPositionT = 9, kColor = 10,
};

constexpr std::uint32_t kXmfIndex16 = 30;  // buffer format of 16-bit indices (and the index buffer's type)
constexpr std::uint32_t kXmfIndex32 = 31;  // 32-bit indices
constexpr std::uint32_t kXmfDeclared = 32; // vertex buffer whose layout is its element list

const char* xmf_type_name(std::uint32_t t);   // "FLOAT3", "D3DCOLOR", ... or "?"
const char* xmf_usage_name(std::uint32_t u);  // "POSITION", ... or "?"
std::size_t xmf_type_size(std::uint32_t t);   // bytes, 0 for an unknown type

struct XmfElement {
    std::uint32_t type = 0;      // XmfDeclType
    std::uint8_t usage = 0;      // XmfUsage
    std::uint8_t usage_index = 0;
    std::uint32_t offset = 0;    // within the item, from the element order (no explicit offsets in the file)
};

struct XmfBuffer {
    std::uint32_t type = 0;         // 30: index buffer; else the usage of a buffer without elements (0: POSITION)
    std::uint32_t usage_index = 0;
    std::uint32_t data_offset = 0;  // from the end of the material table
    bool compressed = false;        // zlib stream
    std::uint32_t format = 0;       // 30/31: index width; 32: elements; else the D3DDECLTYPE of its single value
    std::uint32_t stored_size = 0;  // bytes in the file (the zlib stream's size when compressed)
    std::uint32_t item_count = 0;
    std::uint32_t item_size = 0;
    std::uint32_t sections = 0;     // 1 in every file seen
    std::array<std::uint32_t, 5> unknown{};  // +0x10 and +0x28..0x37: zero or floats, meaning unknown
    std::vector<XmfElement> elements;
    // the 16 element slots as they lie in the file, where unused ones or the padding hold something else than usual
    // (leftovers of the exporter in older files); empty: as usual
    std::vector<std::uint8_t> odd_slots;
    std::vector<std::uint8_t> data;  // item_count * item_size bytes, decompressed (empty when not loaded)

    bool is_index() const { return format == kXmfIndex16 || format == kXmfIndex32; }
    // the layout a reader uses: the elements, or for a buffer without them one element of type `format`
    std::vector<XmfElement> layout() const;
};

struct XmfMaterial {
    std::uint32_t first = 0;  // first index
    std::uint32_t count = 0;  // indices
    std::string name;         // "generic.generic_p1_hulltexture": library.material
};

struct XmfFile {
    std::uint8_t version = 0;
    bool big_endian = false;
    std::uint8_t culling_cw = 0, right_hand = 0;  // named after Egosoft's XRConverters; 0 in every file seen
    std::uint32_t vertex_count = 0, index_count = 0;
    std::uint32_t primitive = 0;     // D3DPRIMITIVETYPE: 4 triangle list, 5 strip
    std::uint32_t optimization = 0;
    std::array<float, 3> bbox_center{}, bbox_size{};
    std::uint32_t desc_offset = 0, desc_size = 0, material_size = 0;
    std::vector<XmfBuffer> buffers;
    std::vector<XmfMaterial> materials;
    std::size_t data_start = 0;  // end of the material table
    std::size_t data_end = 0;    // end of the last buffer; bytes after it are trailing
    std::size_t file_size = 0;
    std::vector<std::string> notes;  // things that read but look unusual (sizes that disagree, unknown values)
};

// parses `file`; `load_data`: also decompress the buffers (false: header, descriptors, materials only, still checked
// against the file size). Throws Error for anything that does not fit the file or the format.
XmfFile read_xmf(std::span<const std::uint8_t> file, bool load_data = true);

// the triangles of a loaded file: positions, normals, first texture coordinates, material groups. Throws Error when
// there is no readable position element or an index is out of range.
Mesh xmf_mesh(const XmfFile& f);

// the file bytes of `f`, from its fields and its buffers' data (sizes and offsets are worked out anew). A file read with
// its data comes out byte for byte, for every file of the game (x4kit-cli mesh --rewrite)
std::vector<std::uint8_t> write_xmf(const XmfFile& f);

}  // namespace x4
