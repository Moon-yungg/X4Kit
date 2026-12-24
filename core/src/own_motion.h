#pragma once
// A ship's moving parts of the modder's own: from the animations of a model file, or from two poses (x4/ship.h, OwnClip, OwnPose;
// docs/SHIPS.md, "Moving parts of your own")
#include <vector>

#include "x4/ship.h"

namespace x4 {

struct OwnMotions {
    struct Part {
        int node = -1, clip = -1;  // of the model; clip -1: a pose
        int parent = -1;           // into `parts`, which has parents first
        std::string name;          // "part_own_wing_left"
        std::string object, clip_name;
        MoveWhen when = MoveWhen::Landing;
        bool reverse = false;
        OwnPose pose;
    };
    std::vector<Part> parts;
    std::vector<int> part_at;          // per node: the part it is, or -1
    std::vector<GltfMatrix> global;    // per node: its place in flight, each chosen animation at its beginning
    std::vector<ShipFit::Clip> clips;  // of the file, chosen or not
    std::vector<Message> checks;
};
// what the options choose. Throws MessageError for an animation that is too long or for too many parts
OwnMotions read_own_motions(const GltfFile& model, const ShipImportOptions& options);
// the parts' places, tracks and ways, once the fit's scale and place are known: appended to fit.parts, fit.own and fit.points
void place_own_motions(const OwnMotions& own, const GltfFile& model, const ShipImportOptions& options, ShipFit& fit);

// the states of an occasion as the component lists them, the one at rest first; Always has one
std::vector<std::string> move_states(MoveWhen when);
std::string move_group(MoveWhen when);  // the connection group a script names; empty where the game itself plays it

}  // namespace x4
