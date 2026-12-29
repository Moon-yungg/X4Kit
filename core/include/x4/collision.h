#pragma once
// The game's collision shapes (*.jcs beside each part's meshes): Jolt Physics' own files, a convex hull that a moving
// ship collides with and the triangle mesh that is hit. docs/formats/jcs.md
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "x4/mesh.h"

namespace x4 {

// "<part>-hull.jcs": the convex hull of the points, one per entry; several become a compound of hulls, which is how the
// game keeps the inside of a hollow or winged hull free. Throws Error when a hull has no volume. In 8.00's layout, as the
// next one: jcs_for makes the one the game reads
std::vector<std::uint8_t> write_hull_jcs(const std::vector<std::vector<float>>& points);

// "<part>-mesh.jcs"; `positions` 3 per vertex, `indices` a triangle list. Triangles without area are left out
std::vector<std::uint8_t> write_mesh_jcs(std::span<const float> positions, std::span<const std::uint32_t> indices);

// a mesh cut into at most `max_pieces` groups of points whose convex hulls follow it more closely than one hull would:
// each cut halves the piece whose hulls together lose the most volume by it, until no cut gains a seventh. The game's
// own hulls of wings and hangars are such compounds (docs/formats/jcs.md); how Egosoft cuts them is not known
// `closes`: a piece it is true for (its points; the hull of a ring's half fills the middle) is cut on however little that saves
std::vector<std::vector<float>> convex_pieces(std::span<const float> positions, std::span<const std::uint32_t> indices, std::size_t max_pieces,
                                              const std::function<bool(const std::vector<float>&)>& closes = {});

// What of a triangle mesh lies outside the boxes, cut along their faces, in groups that each lie on one side of every box:
// the convex hull of a group reaches into none (room for a pilot in an own hull, docs/SHIPS.md)
std::vector<Mesh> outside_boxes(const Mesh& mesh, std::span<const Bounds> boxes);

// The layout changed with 9.00 (32-bit sizes, one more word in a mesh's tree), under the same names and without a mark: a
// game that reads the other one crashes. Which one a file has: 800, 900, or 0 when it is neither
int jcs_layout(std::span<const std::uint8_t> file);
// The file in the layout of this game version (docs/formats/jcs.md); throws Error for one that is neither. Lossless both
// ways, and safe for files from anywhere: every size is checked
std::vector<std::uint8_t> jcs_for(std::span<const std::uint8_t> file, int game_version);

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
