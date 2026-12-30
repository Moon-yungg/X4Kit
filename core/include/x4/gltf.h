#pragma once
// glTF 2.0 (.glb, or .gltf with everything embedded): the model exchange format every 3D program writes. Read: meshes,
// node tree, skins, materials with embedded pictures. Write: the same, for characters (docs/CHARACTERS.md).
// Space as glTF defines it: right-handed, y up, characters face +z, metres, counter-clockwise front faces, v down.
#include <array>
#include <functional>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "x4/message.h"

namespace x4 {

using GltfMatrix = std::array<float, 16>;  // column-major

struct GltfImage {
    std::string name;
    std::vector<std::uint8_t> bytes;  // PNG or JPEG file; empty when it is not in the file (see notes)
};

struct GltfMaterial {
    std::string name;
    std::array<float, 4> base_color{1, 1, 1, 1};
    float metallic = 1, roughness = 1, normal_scale = 1;
    std::array<float, 3> emissive{};
    // image indices, -1: none. metal_rough: green is roughness, blue is metalness
    int base_image = -1, metal_rough_image = -1, normal_image = -1, emissive_image = -1;
    // one-channel pictures (red) as FBX and OBJ give them (x4/scene.h); -1: none
    int roughness_image = -1, metallic_image = -1, occlusion_image = -1;
    bool double_sided = false;
    bool alpha = false;  // alpha mode MASK or BLEND
    bool blend = false;  // written as BLEND (see-through by its alpha), not MASK
    bool of_game = false;  // `name` is a material of the game: an import wears that one (x4/scene.h, the game's own models)
};

// what one morph target moves: only the vertices it moves, in rising order
struct GltfTarget {
    std::vector<std::uint32_t> vertices;
    std::vector<float> positions, normals, tangents;  // 3 per entry; normals and tangents may be empty
};

struct GltfPrimitive {
    std::vector<float> positions;  // 3 per vertex
    std::vector<float> normals;    // 3 per vertex, or empty
    std::vector<float> tangents;   // 4 per vertex, or empty
    std::vector<float> uvs;        // 2 per vertex (the first set), or empty
    std::vector<float> uvs1;       // 2 per vertex (the second set), or empty
    std::vector<std::uint8_t> colors;  // r g b a per vertex (the first set of vertex colours), or empty
    std::vector<std::uint8_t> masks;   // of a model of X4 alone: Mesh::masks; then `colors` is Mesh::colors, sRGB
    std::uint32_t influences = 0;  // per vertex, a multiple of 4; 0: not skinned
    std::vector<std::uint16_t> joints;  // influences per vertex, into the skin's joints
    std::vector<float> weights;
    std::vector<std::uint32_t> indices;  // triangle list; every index < vertex_count()
    int material = -1;
    std::vector<GltfTarget> targets;  // as many as GltfMesh::targets
    std::size_t vertex_count() const { return positions.size() / 3; }
};

struct GltfMesh {
    std::string name;
    std::vector<GltfPrimitive> primitives;
    std::vector<std::string> targets;  // names of the morph targets (shape keys)
};

struct GltfNode {
    std::string name;
    int parent = -1, mesh = -1, skin = -1;
    GltfMatrix local{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // for write_glb: rotation (x y z w) and translation instead of `local`, which some programs do not take for bones
    std::array<float, 4> rotation{0, 0, 0, 1};
    std::array<float, 3> translation{};
    std::array<float, 3> scale{1, 1, 1};  // as read; write_glb leaves it out
};

// one thing that moves over time, in straight lines between keys (read_gltf turns steps and curves into such)
struct GltfChannel {
    int node = -1;
    enum class Path { Translation, Rotation, Scale, Weights } path = Path::Rotation;
    std::vector<float> times;   // seconds, rising
    std::vector<float> values;  // 3, 4 (x y z w) or 3 per time; Weights: one per shape key of the node's mesh
};
struct GltfAnimation {
    std::string name;
    std::vector<GltfChannel> channels;
};

struct GltfSkin {
    std::string name;
    std::vector<std::uint32_t> joints;     // node indices
    std::vector<GltfMatrix> inverse_bind;  // one per joint
};

struct GltfFile {
    std::string generator;
    std::vector<GltfNode> nodes;
    std::vector<GltfMesh> meshes;
    std::vector<GltfSkin> skins;
    std::vector<GltfMaterial> materials;
    std::vector<GltfImage> images;
    std::size_t animations = 0;
    std::vector<GltfAnimation> clips;  // read only when asked for
    std::vector<Message> notes;  // what was left out, in plain words
};

// throws Error on malformed input and on what it cannot read (compressed meshes, files split over several)
// `clips`: the animations, too (GltfFile::clips)
GltfFile read_gltf(std::span<const std::uint8_t> file, bool clips = false);
// the same for a .gltf whose buffers and pictures are files of their own: `files` gives the bytes of a uri as written
// (relative to the model; it decides what may be read), or throws Error
using GltfFiles = std::function<std::vector<std::uint8_t>(const std::string& uri)>;
GltfFile read_gltf(std::span<const std::uint8_t> file, const GltfFiles& files, bool clips = false);

GltfMatrix gltf_mul(const GltfMatrix& a, const GltfMatrix& b);

// each node's placement in the scene (from `local`); throws Error on a cycle
std::vector<GltfMatrix> gltf_global(const GltfFile& g);

// a .glb; nodes use `rotation` and `translation`
std::vector<std::uint8_t> write_glb(const GltfFile& g);

}  // namespace x4
