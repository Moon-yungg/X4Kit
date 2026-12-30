#pragma once
// A new faction that lives: what the game has of a faction besides its row in factions.xml, made after one there is.
// docs/ENTITIES.md, "A new faction"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "x4/edited.h"

namespace x4 {

// a faction of the game another can be made after: it has stations with a defence, jobs and a logic of its own (md/factionlogic.xml)
struct FactionTemplate {
    std::string id, name;
    std::vector<std::string> stations;  // the kinds it begins with besides a defence, as god.xml's tags: "shipyard", "wharf", "equipmentdock" ...
    int jobs = 0, factories = 0;        // those a new one gets, too
};
std::vector<FactionTemplate> faction_templates(const EntityStore& store, int lang);

struct StartStation {
    std::string kind, sector;  // "defence" or one of FactionTemplate::stations; a macro of NewFaction::sectors
};
// a defence in each sector (it makes the sector the faction's), and one of every other kind, one after the other over the sectors
std::vector<StartStation> suggested_stations(const FactionTemplate& like, const std::vector<std::string>& sectors);

struct NewFaction {
    std::string id, name, prefix;       // prefix: what stands before its ships' names ("ARG")
    std::string description;            // empty: none
    std::string like;                   // FactionTemplate::id
    std::vector<std::string> sectors;   // macros; the first is its capital
    int r = -1, g = -1, b = -1;         // its colour; -1: the template's
    double strength = 0.25;             // of the template's ships and factories, above 0 to 1; one of each stays
    std::optional<std::vector<StartStation>> stations;  // nothing: as suggested_stations has them
};
struct FactionEdit {
    EditedFiles files;
    int ships = 0, stations = 0, factories = 0, jobs = 0;  // kinds of ships, stations with a place, sorts of factories, jobs
};
// All it takes is rows of its own beside the game's, as the DLCs do it: other mods' changes to the same lists stay. Only a ware's list of
// those it is illegal for is one attribute, and changed
FactionEdit add_faction(const EntityStore& store, const NewFaction& what, int lang);

// A job of one's own for a faction: ships that fly by themselves. Its task, crew and cargo are like those of the game's jobs of that sort
struct NewJob {
    std::string id, name, faction;
    std::string task;    // the order: "Patrol", "TradeRoutine", "MiningRoutine", "Recon", "Plunder"
    std::string size;    // "ship_s" to "ship_xl"; may be empty with `ship`
    std::string ship;    // one certain ship by its id; empty: any of the faction's for that task and size
    std::string sector;  // macro; empty: wherever the faction has its space
    int count = 5;       // ships in the galaxy at a time
};
extern const std::vector<std::string> kJobTasks;
EditedFiles add_job(const EntityStore& store, const NewJob& what, int lang);
// what add_job made besides the job itself (its entry in ships.xml and shipgroups.xml), unless another job names it
void drop_job_ship(const EntityStore& store, std::string_view job, EditedFiles& files);

// everything that names a faction of the project, out of `files` (EntityStore::remove has taken its row)
void drop_faction(const EntityStore& store, std::string_view id, EditedFiles& files);

}  // namespace x4
