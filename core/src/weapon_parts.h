#pragma once
// The moving parts of a weapon or turret of the game (x4/ship.h, WeaponPart; docs/MODELS.md, "Weapons")
#include <map>
#include <string>

#include <pugixml.hpp>

#include "x4/model.h"
#include "x4/ship.h"

namespace x4 {

// where each part of the weapon stands when it is ready to fire: the component's places plus what "turret_active" adds
bool ready_pose(std::string_view animation);  // the one a turret stands in while it may fire
std::map<std::string, Transform> weapon_pose(const Model& model, const std::vector<AniTrack>& animations);
// which parts a new weapon keeps: the still one, those with a <restriction> and the ones its muzzles hang on
std::vector<WeaponPart> weapon_parts(const pugi::xml_node& component, const Model& model, const std::map<std::string, Transform>& pose);
// the animations of the parts, from the component's .ani; empty without one
std::vector<AniTrack> weapon_animations(const GameFs& fs, const Model& model);

// "part_gun" for "Part_Gun.001" and the like; empty when no part has that name
std::string weapon_part_named(const std::vector<WeaponPart>& parts, std::string_view name);

// Turns the template's component into a new weapon's: the kept parts with their limits and animations, `filled` telling
// which have a mesh; a part without one that turns or tilts stays as a hidden stand-in (as the game's destroyer guns
// have, "detail_xs_rotator"), others go. Returns the parts now in the component, with their final parents
std::vector<WeaponPart> build_weapon_connections(pugi::xml_node component, const ShipTemplate& like, const ShipFit& fit,
                                                 const std::map<std::string, bool>& filled);
// the .ani of a new weapon: its parts keep the template's animations by name but stand still in them, except that what
// recoils when firing still does, by as much as `scale` makes of it; empty: no animations
std::vector<AniTrack> build_weapon_animations(const ShipTemplate& like, const std::vector<WeaponPart>& parts, const pugi::xml_node& component, float scale);

}  // namespace x4
