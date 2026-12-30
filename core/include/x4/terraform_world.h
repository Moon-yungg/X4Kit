#pragma once
// A world of one's own to terraform: a planet of any cluster, with a mission the headquarters' scientist offers as he does for the game's
// (docs/ENTITIES.md, "Terraforming, diplomacy, rules of the game")
#include <cstdint>
#include <string>
#include <vector>

#include "x4/edited.h"

namespace x4 {

class EntityStore;

struct WorldPlace {
    struct Planet {
        std::string part, name;
        bool changes = false;  // its looks follow the values of terraforming; the others stay as they are
    };
    std::string cluster, name;  // the cluster's macro
    std::vector<Planet> planets;
};
// where a world can still be made: clusters with a planet or moon to be seen, and none of them a world yet
std::vector<WorldPlace> world_places(const EntityStore& store, int lang);

struct NewWorld {
    std::string id;           // of the step in the script: letters, digits, _
    std::string name;         // the mission's
    std::string description;  // may be empty: the name stands there
    std::string cluster, part;
    std::string like;         // the world (its id) whose values and projects it begins with
    std::string goal;         // the project that completes the mission
    std::int64_t people = 0;  // and so many have to live there; 0: as they like
    std::int64_t reward = 0;  // Cr
};
EditedFiles add_world(const EntityStore& store, const NewWorld& what, int lang);

}  // namespace x4
