#pragma once
// The movements a ship's parts have in the game (landing gear, canopy and ramp, hatches): read from the .ani beside its
// geometry, and changed there: how long one takes, and how far each part goes. docs/SHIPS.md ("Movements of the game's ships")
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "x4/ani.h"
#include "x4/xml.h"

namespace x4 {

class GameFs;

// "landinggears_activating": which movement an animation belongs to, and which piece of it it is
struct MotionState {
    enum Piece { There, Held, Back, Loop } piece = There;
    std::string id;  // "landinggears"
};
// nothing for what is no movement of the hull: doors and lifts (ModelDoor), turrets, flames, targets to look at
std::optional<MotionState> motion_state(std::string_view animation);

// the tracks of a component by its <source geometry>; empty when there are none or a mod's file is broken
std::vector<AniTrack> component_tracks(const GameFs& fs, const std::string& geometry);

// One <motion> per movement and part, below <motions>: name "landinggears/anim_main", there and back in seconds, x y z the way
// in metres and turn the three angles in degrees between how the part rests and how it is held, as its keys count them.
// `game`: the tracks without the project; what moves is asked of them, so that a part set still can be moved again
XmlDoc motion_document(const pugi::xml_node& component, const std::vector<AniTrack>& now, const std::vector<AniTrack>& game);

// The game's tracks changed to what the document says. A row as the game has it leaves its tracks byte for byte; else every key
// keeps its share of the way, so that what swings past its end or waits for a hatch still does. Throws Error
std::vector<AniTrack> moved_tracks(const std::vector<AniTrack>& game, const pugi::xml_document& motions);

// The frames of the component's <animation>s for these times (30 a second); `game`: the component without the project; of a copy
// the one it was copied from, whose movements it shares
void set_motion_frames(pugi::xml_node component, const pugi::xml_node& game, const pugi::xml_document& motions, const std::vector<AniTrack>& game_tracks);

}  // namespace x4
