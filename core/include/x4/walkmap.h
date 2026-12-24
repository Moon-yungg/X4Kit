#pragma once
// Where people can walk on a station module: the game builds a Recast/Detour map while it runs, from the collision meshes
// of a dock and all that stands on it (docs/MODELS.md, "Own floors"). This is the same reckoning offline, with the game's
// figures, so that an own floor can be tried before the game sees it. What it cannot know is named there
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "x4/mesh.h"

namespace x4 {

class GameFs;
struct Model;

// libraries/parameters.xml, <platformnavigation>: <navmesh> and <crowd>; the defaults are the game's
struct WalkRules {
    float cell = 0.13f, height = 0.11f;     // cellwidth, cellheight
    float slope = 60, climb = 0.41f;        // maxslope in degrees, maxclimb
    float width = 0.15f, tall = 1.6f;       // of a person: maxwidth, maxheight
    float smallest = 64;                    // minregionarea: areas of fewer cells are left out
    // a step no higher than this is taken wherever it lies: the climb in whole cells, rounded up (X4.exe 9.00, 108bcb0)
    float step() const;
};
WalkRules walk_rules(const GameFs& fs);

// the half size over which the game leaves a component's own parts out, its children counted in (1088a60)
inline constexpr float kWalkLimit = 500;

struct WalkPiece {
    std::string name;  // "slot/part"
    Mesh mesh;         // a collision mesh, the game's winding
    Transform place;
};

struct WalkArea {
    float size = 0;     // square metres
    Bounds box;
    std::map<std::size_t, float> pieces;  // which pieces people stand on there, square metres each
};

struct WalkMap {
    WalkRules rules;
    std::vector<WalkArea> areas;  // largest first
    // the area within a person's reach of a place (0.5 m aside, 0.6 m up or down, <pickextents>), -1: none
    int at(const std::array<float, 3>& place) const;
    // how far the nearest walkable ground of an area other than `from`, not standing on any of `not_on`, is from that
    // area: metres aside and up (down: negative); within 6 m, else nothing
    struct Gap {
        float aside = 0, up = 0;
        std::array<float, 3> where{};
    };
    std::optional<Gap> gap(int from, const std::vector<std::size_t>& not_on) const;

    struct Ground {
        std::int32_t x, z;  // the cell: its corner lies at x * cell, z * cell
        float y;
        std::int32_t area;  // into `areas`
        std::uint32_t piece;
    };
    std::vector<Ground> ground;  // sorted by x, z, y
};

// Throws MessageError when the pieces (or `within`) reach over more than 2.2 km or hold too much ground. Triangles that are no numbers are left out
WalkMap walk_map(std::span<const WalkPiece> pieces, const WalkRules& rules, const std::optional<Bounds>& within = {});

// of a model loaded with ModelOptions{collision, connected}: what the game takes into its map. Left out: tags nocollision,
// nocollision_jolt, triggerpart, walk_exclude, and the own parts of components beyond kWalkLimit. The fence round a landing
// pad (anim_fence), which the game lowers while a ship stands there, counts as lowered
std::vector<WalkPiece> walk_pieces(const Model& model);

}  // namespace x4
