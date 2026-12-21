#pragma once
// EMotionFX actor files (*.xac, magic "XAC "), as X4 uses them for characters: nodes (skeleton), materials with
// texture layers, meshes with vertex attribute layers and submeshes, skinning influences, morph targets, levels of
// detail. Every byte is kept (also padding and unknown chunks), so write_xac(read_xac(f)) == f for every actor the game
// has. Layout and evidence: docs/formats/xac.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "x4/mesh.h"

namespace x4 {

// chunk types (EMotionFX's ids)
enum XacChunk : std::int32_t {
    kXacMesh = 1, kXacSkin = 2, kXacMaterial = 3, kXacInfo = 7, kXacLod = 8, kXacNodes = 11, kXacMorphs = 12,
    kXacMaterialTotals = 13,
};

// vertex attribute layer ids. kXacInfluenceRange holds the number of the original vertex a render vertex was split from
// (at UV seams, hard edges); skinning and morph targets go by original vertex
enum XacLayer : std::uint32_t {
    kXacPosition = 0, kXacNormal = 1, kXacTangent = 2, kXacUv = 3, kXacColor32 = 4, kXacInfluenceRange = 5,
    kXacColor128 = 6,
};

struct XacNode {
    std::string name;
    std::int32_t parent = -1;  // node index, -1 for a root
    std::uint32_t children = 0;
    std::array<float, 4> rotation{0, 0, 0, 1};  // x y z w
    std::array<float, 3> position{}, scale{1, 1, 1};
    std::array<float, 4> scale_rotation{0, 0, 0, 1};
    std::array<float, 3> shear{-1, -1, -1};            // -1 in every file
    std::uint32_t lods = 0xffffffff, unknown = 0xffffffff;  // all bits set in every file (skeletal LOD mask)
    std::uint32_t flags = 1;                           // bit 0: part of the bounds
    std::array<float, 16> obb{1, 0, 0, -3.4028234663852886e38f, 0, 1, 0, -3.4028234663852886e38f,
                              0, 0, 1, -3.4028234663852886e38f, 0, 0, 0, 1};  // this value: no box
    float importance = 1;
};

struct XacTextureLayer {
    std::string texture;   // name as written (no extension)
    std::uint8_t map_type = 0;  // 2: diffuse, 4: opacity (3ds Max's map slots)
    std::array<float, 6> transform{1, 0, 0, 1, 1, 0};  // amount, u/v offset, u/v tiling, rotation
    std::uint16_t material = 0;  // index of the material it belongs to
    std::uint8_t blend = 0;
};

struct XacMaterial {
    std::string name;
    std::vector<XacTextureLayer> layers;
    std::array<float, 16> colors{0.588f, 0.588f, 0.588f, 1, 0.588f, 0.588f, 0.588f, 1,
                                 0.9f, 0.9f, 0.9f, 1, 0, 0, 0, 1};  // ambient, diffuse, specular, emissive (RGBA)
    float shine = 5, shine_strength = 0, opacity = 1, ior = 1.5f;
    std::uint8_t double_sided = 0, wireframe = 0, transparency = 'F';
};

struct XacAttribute {
    std::uint32_t type = 0;  // XacLayer
    std::uint32_t size = 0;  // bytes per vertex
    std::vector<std::uint8_t> data;  // vertex_count * size
    // byte 0: follows deformations (set for positions, normals, tangents), byte 1: a scale; the rest is unset padding
    std::array<std::uint8_t, 4> flags{};
};

struct XacSubMesh {
    std::uint32_t material = 0;
    std::uint32_t vertex_start = 0;  // indices are relative to it
    std::uint32_t vertex_count = 0;
    std::vector<std::uint32_t> indices;
    std::uint32_t bones = 0;
    std::vector<std::uint32_t> bone_ids;  // `bones` node indices: those its vertices are weighted to
};

struct XacMesh {
    std::uint32_t node = 0;
    bool collision = false;
    std::uint32_t vertex_count = 0, index_count = 0, range_count = 0;
    std::vector<XacAttribute> attributes;
    std::vector<XacSubMesh> submeshes;
    std::array<std::uint8_t, 3> padding{};
    const XacAttribute* attribute(std::uint32_t type) const;
};

struct XacInfluence {
    float weight = 0;
    std::uint16_t bone = 0;  // node index
    std::uint16_t padding = 0;
};

struct XacRange {
    std::uint32_t first = 0, count = 0;  // into XacSkin::table
};

struct XacSkin {
    std::uint32_t node = 0;
    bool collision = false;
    std::uint32_t local_bones = 0, influences = 0, ranges = 0;
    std::vector<XacInfluence> table;     // `influences` of them
    std::vector<XacRange> range_table;   // one per original vertex of the mesh (its range_count)
    std::array<std::uint8_t, 3> padding{};
};

// position deltas of one mesh, by original vertex: 16 bits a component over [min, max]
struct XacDeform {
    std::uint32_t node = 0;
    float min = 0, max = 0;
    std::vector<std::uint16_t> positions;  // 3 per vertex
    std::vector<std::uint8_t> normals, tangents;  // 3 per vertex
    std::vector<std::uint32_t> vertices;  // original vertex numbers
};

struct XacMorphTarget {
    std::string name;
    float min = 0, max = 1;
    std::uint32_t lod = 0, phonemes = 0;
    std::vector<XacDeform> deforms;
    std::vector<std::array<std::uint32_t, 15>> transforms;  // node, then rotation, scale rotation, position, scale
};

struct XacMorphs {
    std::uint32_t lod = 0;
    std::vector<XacMorphTarget> targets;
};

struct XacLod {
    std::uint32_t level = 0;          // 1 is the first below the file's own meshes
    std::vector<std::uint8_t> file;   // a whole actor file of its own
};

struct XacChunkInfo {
    std::int32_t type = 0, version = 0;
    std::uint32_t length = 0;     // as declared
    std::size_t offset = 0;       // of the chunk header
    std::size_t used = 0;         // bytes the reader consumed after the header (materials run past `length`)
    std::size_t index = 0;        // which of the actor's meshes / skins / materials / morphs / lods it holds
    std::vector<std::uint8_t> raw;  // an unknown chunk's body; for a known one what followed the fields read
};

struct XacActor {
    std::uint8_t major = 1, minor = 0;
    std::uint8_t multiply_order = 1;
    // metadata chunk: repositioning mask, repositioning node, exporter version and unset padding, retarget offset
    std::uint32_t reposition_mask = 1;
    std::int32_t reposition_node = -1;
    std::array<std::uint8_t, 4> exporter{3, 28, 0, 0};
    float retarget_offset = 0;
    std::string source_app, original_file, export_date, actor_name;  // metadata chunk
    std::vector<XacNode> nodes;
    std::vector<XacMaterial> materials;
    std::uint32_t root_nodes = 0;
    std::int32_t material_total = -1;  // from the material totals chunk
    std::array<std::uint32_t, 2> material_kinds{};  // of those: standard, effect
    std::vector<XacMesh> meshes;
    std::vector<XacSkin> skins;
    std::size_t morph_targets = 0;
    std::vector<XacMorphs> morphs;
    std::vector<XacLod> lods;
    std::vector<XacChunkInfo> chunks;  // in file order; write_xac writes them in this order
    std::vector<std::string> notes;
};

// parses a whole actor; throws Error on anything that does not fit
XacActor read_xac(std::span<const std::uint8_t> file);

// the file: header and every chunk of `a.chunks` from the actor's data (lengths and counts from what is there). An actor
// built by hand gets its chunk list from set_xac_chunks. Throws Error when parts do not fit each other.
std::vector<std::uint8_t> write_xac(const XacActor& a);

// the chunk list the game's own files have: metadata, nodes, materials, meshes, skins, morph targets, LODs
void set_xac_chunks(XacActor& a);

// node indices so that every parent comes before its children; throws Error on a cycle
std::vector<std::uint32_t> xac_order(const XacActor& a);
// the topmost node above each node (itself for a root)
std::vector<std::uint32_t> xac_roots(const XacActor& a);

// each node's placement in the actor's space (column-major 4x4: rotation and scale, then translation), parents applied
using XacMatrix = std::array<float, 16>;
std::vector<XacMatrix> xac_global(const XacActor& a);

// one mesh's triangles (positions, normals, first UV layer, a group per submesh named after its material), in the
// file's own space, which is left-handed (docs/formats/xac.md); for showing it, see xac_mesh_right_handed
Mesh xac_mesh(const XacActor& a, const XacMesh& m);

// is this mesh without weights? Its vertices are then relative to its node; a skinned mesh's are in the actor's space
bool xac_rigid(const XacActor& a, const XacMesh& m);

// xac_mesh as OBJ, glTF and WebGL want it: a rigid mesh placed by its node, and right-handed. Actors are left-handed (the
// character faces -z with its left hand at +x), so z is negated and the corners of each triangle are turned round
Mesh xac_mesh_right_handed(const XacActor& a, const XacMesh& m);

}  // namespace x4
