#pragma once
// Templates that keep their working parts: docks, shipyards, bridges, cockpits, rooms (x4/ship.h, ShellPart; docs/MODELS.md,
// "Docks, shipyards and interiors"). Which part is skin and which works, what has to stay free, and the component of a
// new hull round the old parts
#include <map>
#include <set>
#include <string>
#include <vector>

#include <pugixml.hpp>

#include "x4/model.h"
#include "x4/ship.h"

namespace x4 {

class GameFs;
class AssetIndex;

// every own part of a component, told apart by its connection's tags, animations and materials. `cls`: the macro's
// class; `moved`: parts the .ani has keys for (an <animation> without any names a state of a part that never moves)
std::vector<ShellPart> shell_parts(const pugi::xml_node& component, const Model& model, const std::set<std::string>& effects, const std::string& cls,
                                   const std::set<std::string>& moved);
// the parts a small ship's seat needs: cockpit, glass, chair, way in, and what those hang on. false: only as something to hang on
std::map<std::string, bool> cockpit_parts(const pugi::xml_node& component);
// landing places, build bays, people's places and the pilot's eye, each as large as the template leaves free (never larger
// than the largest ship of its size)
std::vector<ShellZone> shell_zones(const GameFs& fs, const AssetIndex& index, const pugi::xml_node& component, const std::string& macro, const ShipTemplate& like);
// in words: what of it the new hull covers
std::vector<Message> shell_checks(const ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& options);

// the connection a bridge hangs on its ship by ("con_cockpit"): what the ship's macro names beside the bridge; empty: it is none
std::string bridge_connection(const GameFs& fs, const AssetIndex& index, std::string_view macro);

// half of the largest ship of the sizes ("dock_s", "dock_m" ...): width, height, length
std::array<float, 3> ship_room(const std::set<std::string>& sizes);
bool zone_reached(const Mesh& hull, const ShellZone& zone);  // whether the hull lies in it
std::set<std::string> tags_of_connection(const pugi::xml_node& connection);
Transform place_of_connection(const pugi::xml_node& component, const pugi::xml_node& connection);  // through the parts it hangs on
void place_connection(pugi::xml_node connection, const Transform& place);
// the part "part_main" of the component `hull` as a part of this one
void add_hull(pugi::xml_node connections, const std::string& hull, const std::string& tags);

ShellFate shell_fate(const ShellPart& part, const ShipImportOptions& options);
// with nothing to stand for it the template's skin stays, unless a part was chosen by hand
ShipImportOptions shell_options(const ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& options);
// of what gives way, the largest a person bumps into: the new hull is walked on and lit as this was
const ShellPart* stood_for(const ShipTemplate& like, const ShipImportOptions& options);

// the template's component with the parts that go taken out or made unseen, and the new hull as another component's part.
// Its <source geometry> stays the template's: that is where the parts that stay have their meshes and animations
void build_shell(pugi::xml_node component, const ShipTemplate& like, const ShipImportOptions& options, const std::string& name, const std::string& hull);
// a small ship's component with a new hull but the template's cockpit
void build_with_cockpit(pugi::xml_node component, const ShipTemplate& like, const ShipFit& fit, const std::string& name, const std::string& hull);
// with the template's cockpit: the room round the seat and the way down its ladder, where the new hull must not be solid
std::vector<Bounds> cockpit_room(const pugi::xml_node& component, const ShipTemplate& like, const ShipFit& fit);
bool on_ladder(std::string_view tags);  // where people climb in: a point that belongs to the cockpit, not to the hull
// the component the hull lies in, which others may take parts of ("referenceable"); returns its part to be filled
pugi::xml_node hull_component(pugi::xml_node components, const std::string& name, const std::string& geometry);

// ---- own floors (floor.cpp; docs/MODELS.md, "Own floors") ----
bool floor_name(std::string_view node);  // "floor", "floor.001", "Floor_deck", not "floorlamp"
std::vector<Message> floor_checks(const ShipFit& fit, const ShipTemplate& like, const ShipImportOptions& options);
// the room the floor lies in, with its people's places; returns its part to be filled
pugi::xml_node floor_component(pugi::xml_node components, const std::string& name, const std::string& geometry, const std::vector<ShipFit::Person>& people);
// hangs the room `floor` ("" : none) on the module's component and macro, in place of an earlier import's
void hang_floor(pugi::xml_node component, pugi::xml_node macro, const std::string& floor);

}  // namespace x4
