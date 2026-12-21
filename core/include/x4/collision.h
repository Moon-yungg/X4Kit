#pragma once
// The game's collision shapes (*.jcs beside each part's meshes): Jolt Physics' own files, a convex hull that a moving
// ship collides with and the triangle mesh that is hit. docs/formats/jcs.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "x4/mesh.h"

namespace x4 {

// "<part>-hull.jcs": the convex hull of the points, one per entry; several become a compound of hulls, which is how the
// game keeps the inside of a hollow or winged hull free. Throws Error when a hull has no volume
std::vector<std::uint8_t> write_hull_jcs(const std::vector<std::vector<float>>& points);

// "<part>-mesh.jcs"; `positions` 3 per vertex, `indices` a triangle list. Triangles without area are left out
std::vector<std::uint8_t> write_mesh_jcs(std::span<const float> positions, std::span<const std::uint32_t> indices);

// a mesh cut into at most `max_pieces` groups of points whose convex hulls follow it more closely than one hull would:
// each cut halves the piece whose hulls together lose the most volume by it, until no cut gains a seventh. The game's
// own hulls of wings and hangars are such compounds (docs/formats/jcs.md); how Egosoft cuts them is not known
std::vector<std::vector<float>> convex_pieces(std::span<const float> positions, std::span<const std::uint32_t> indices, std::size_t max_pieces);

struct JcsInfo {
    int type = 0;            // Jolt's sub type: 6 convex hull, 7 compound, 12 mesh
    std::size_t children = 0;  // of a compound
    std::size_t points = 0, triangles = 0;
    std::array<float, 3> min{}, max{};
};
// what a shape holds. For the game's and our own files only: Jolt believes the sizes in the file, so nothing from
// elsewhere may come here
JcsInfo read_trusted_jcs(std::span<const std::uint8_t> file);

}  // namespace x4
