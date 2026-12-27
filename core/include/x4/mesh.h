#pragma once
// A triangle mesh in the game's space (left-handed, Direct3D: y up, z forward, clockwise front faces) as the model
// readers produce it, and the OBJ/MTL writer that turns a set of placed meshes into one right-handed OBJ file.
// docs/formats/xmf.md ("To OBJ")
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace x4 {

struct MeshGroup {
    std::string material;
    std::uint32_t first = 0;  // into Mesh::indices
    std::uint32_t count = 0;  // indices (a multiple of 3)
};

struct Mesh {
    std::vector<float> positions;  // x y z per vertex
    std::vector<float> normals;    // x y z per vertex, or empty
    std::vector<float> uvs;        // u v per vertex (Direct3D: v down), or empty
    std::vector<std::uint32_t> indices;  // triangle list, every index < vertex_count()
    std::vector<MeshGroup> groups;       // index ranges per material; empty: one unnamed group
    // r g b a bytes per vertex, or empty. `colors` (COLOR0) tints the material; `masks` (COLOR1): red is where paint
    // goes, blue (alpha for the P2 shaders) where dirt goes, or a multimat's smoothness, metalness and layer; `finish`
    // (COLOR2) holds those three for p2_multimat (docs/formats/xmf.md, "Materials")
    std::vector<std::uint8_t> colors, masks, finish;
    std::vector<float> uvs3;        // fourth texture coordinates (a sky's flames: the second mask)
    std::vector<float> uvs1, uvs2;  // second and third texture coordinates (light effects; the dirt laid over a hull)
    std::size_t vertex_count() const { return positions.size() / 3; }
};

struct Bounds {
    std::array<float, 3> min{}, max{};
    bool empty = true;
    void add(const float* p);
};
Bounds bounds(const Mesh& m);

// a rigid placement: rotation (unit quaternion x y z w) then translation; child placements compose as parent * child
struct Transform {
    std::array<float, 3> pos{0, 0, 0};
    std::array<float, 4> rot{0, 0, 0, 1};
    std::array<float, 3> apply(const std::array<float, 3>& v) const;   // rotate + translate
    std::array<float, 3> rotate(const std::array<float, 3>& v) const;  // direction only
    Transform operator*(const Transform& child) const;                 // child placed inside this
    Transform inverse() const;                                         // t * t.inverse() places nothing
};

class ObjWriter {
public:
    // appends `m` placed by `t` as OBJ object `name`; materials keep their names (sanitized for OBJ).
    // `left_handed`: the mesh is in the game's Direct3D space (XMF) and gets mirrored (z negated); false for meshes
    // already right-handed (xac_mesh_right_handed)
    void add(const Mesh& m, const std::string& name, const Transform& t = {}, bool left_handed = true);
    // the OBJ text; `mtl_file`: the file name written into `mtllib` (empty: none)
    std::string obj(const std::string& mtl_file = {}) const;
    // one `newmtl` per material used; `describe` gives its lines for a name (as obj_material_name writes it), without
    // one, or where it returns nothing, a grey diffuse colour
    std::string mtl(const std::function<std::string(const std::string& material)>& describe = {}) const;
    // writes a mesh's tint behind each position ("v x y z r g b", which Blender and MeshLab read); off by default
    bool vertex_colors = false;

    std::size_t vertices() const { return vertices_; }
    std::size_t triangles() const { return triangles_; }
    const Bounds& bounds() const { return bounds_; }  // in OBJ space

private:
    std::string body_;
    std::vector<std::string> materials_;
    std::size_t vertices_ = 0, normals_ = 0, uvs_ = 0, triangles_ = 0;
    Bounds bounds_;
};

// a material name as OBJ/MTL can carry it: whitespace replaced by '_', empty -> "default"
std::string obj_material_name(const std::string& name);

}  // namespace x4
