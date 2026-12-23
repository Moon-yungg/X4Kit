#pragma once
// the entity descriptions by area; each file adds its kinds (docs/ENTITIES.md "Adding a kind")
#include <vector>

#include "x4/entity.h"

namespace x4 {

void add_economy_kinds(std::vector<EntityKind>& kinds);
void add_station_kinds(std::vector<EntityKind>& kinds);
void add_universe_kinds(std::vector<EntityKind>& kinds);
void add_job_kinds(std::vector<EntityKind>& kinds);
void add_ship_kinds(std::vector<EntityKind>& kinds);
void add_faction_kinds(std::vector<EntityKind>& kinds);
void add_gamestart_kinds(std::vector<EntityKind>& kinds);
void add_lookup_kinds(std::vector<EntityKind>& kinds);
void add_masterdata_kinds(std::vector<EntityKind>& kinds);
std::string colour_text(const pugi::xml_node& c);         // a <color>'s r, g, b as "#0055a0"
std::string mapped_colour(const pugi::xml_node& mapping);  // what a <mapping> of colors.xml ends at
void add_interface_kinds(std::vector<EntityKind>& kinds);

// start_scripts.cpp: the mission scripts' conditions on game start `from` also take `to`; and back (`game`: the script
// without the project). True when something changed.
bool join_start_scripts(pugi::xml_document& script, std::string_view from, std::string_view to);
bool leave_start_scripts(pugi::xml_document& script, const pugi::xml_document& game, std::string_view id);

// parts several kinds share (economy.cpp): every entity that is a <ware> has a price, recipes and owners
Section ware_price_section();
Section ware_recipes_section();
Section ware_owners_section();
bool ware_is(const pugi::xml_node& ware, std::initializer_list<const char*> transports);

}  // namespace x4
