#pragma once
// The moving parts of a weapon or turret of the game (x4/ship.h, WeaponPart; docs/MODELS.md, "Weapons")
#include <map>
#include <set>
#include <string>

#include <pugixml.hpp>

#include "x4/model.h"
#include "x4/ship.h"

namespace x4 {

// where each part of the weapon stands when it is ready to fire: the component's places plus what "turret_active" adds
bool ready_pose(std::string_view animation);  // the one a turret stands in while it may fire
std::map<std::string, Transform> weapon_pose(const Model& model, const std::vector<AniTrack>& animations, bool (*stands)(std::string_view) = ready_pose);
bool rest_pose(std::string_view animation);  // the one a ship's moving part stands in during flight: "landinggears_inactive", "cockpit_closed"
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

// ---- ships: landing gear, canopies, ramps, hatches (docs/SHIPS.md, "Moving parts") ----

// the hull, then every part of the component's own that an animation moves and that is seen or carries one that is (`seen`: the
// parts with a mesh that is drawn); empty when nothing moves. Not: doors, lifts, buttons, effects, which belong to the inside
std::vector<WeaponPart> moving_parts(const pugi::xml_node& component, const std::map<std::string, Transform>& pose, const std::vector<AniTrack>& animations,
                                     const std::set<std::string>& seen);
// those a new ship has: with a mesh, or carrying one that has (then a hidden stand-in); without the hull, with their final parents
std::vector<WeaponPart> kept_moving_parts(const ShipFit& fit);
// for each part of the template the nearest of `kept` it is or hangs on
std::map<std::string, std::string> moving_carriers(const pugi::xml_node& component, const std::vector<WeaponPart>& kept);
// their connections as the template has them, appended to the new `component`; the parts are left to be filled
void build_moving_connections(pugi::xml_node component, const pugi::xml_node& from, const std::vector<WeaponPart>& kept, const std::vector<AniTrack>& animations,
                              const std::set<std::string>& filled);
// the same for the parts of the modder's own (x4/ship.h, OwnPart)
void build_own_connections(pugi::xml_node component, const std::vector<WeaponPart>& kept, const std::vector<ShipFit::OwnPart>& own, const std::set<std::string>& filled);
// their tracks: the template's, the ways as long as `scale` makes them
std::vector<AniTrack> build_moving_animations(const std::vector<AniTrack>& animations, const std::vector<WeaponPart>& kept, float scale);

}  // namespace x4
