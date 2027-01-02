// Evidence (docs/KNOWLEDGE.md, "Savegames"): a savegame of 9.00 names macros, wares, jobs and factions and holds of each only what a
// game changes. What is listed as held was seen in the file; what is listed as Now has no place in it
#include "x4/in_save.h"

#include <algorithm>
#include <iterator>

#include "entities.h"

namespace x4 {
namespace {

constexpr std::string_view kFiles = L("A savegame holds only the name of the thing. Its values come from the files each time the game starts.");
constexpr std::string_view kStart = L("Read only while a new game is set up.");
constexpr std::string_view kFirst = L("Read only when a job is filled for the first time.");
constexpr std::string_view kHeld = L("A savegame holds this value itself.");
constexpr std::string_view kShips = L("Ships that already fly stay as they are. Ships built from now on have the change.");
constexpr std::string_view kStations = L("Stations that already stand stay as they are. What is built from now on has the change.");
constexpr std::string_view kPeople = L("People who are already there stay as they are. New ones have the change.");
constexpr std::string_view kMods = L("A modification that is already installed keeps its values. New ones have the change.");
constexpr std::string_view kMap = L("The savegame holds the places on the map as they were. Whether it takes over the change was not tried.");
constexpr std::string_view kFields = L("The savegame holds the resource areas with their place and yield. New fields can be mined as soon as they lie within one.");
constexpr std::string_view kScript = L("The savegame remembers how far each script is. What already ran does not run again.");
constexpr std::string_view kGone = L("What a savegame still has of it can get lost when it is loaded.");
constexpr std::string_view kUntried = L("Neither the game's files nor a savegame tell. It was not tried.");
constexpr std::string_view kWorld = L("The values of a planet are set when terraforming is unlocked. Before that the change counts in a savegame too.");
constexpr std::string_view kProject = L("A savegame that already knows the project takes the change only when its version is raised.");
constexpr std::string_view kParts = L("Ships that already fly keep the parts they were built with. Whether they take over the change was not tried.");

struct Rule {
    std::string_view kinds, fields;  // blank separated; no fields: the kind as a whole
    InSave reach;
    std::string_view why;
};

// the first that fits counts: fields before their kind
constexpr Rule kRules[] = {
    {"ship", "cargo cargo_tags bridge software", InSave::Later, kShips},
    {"ship", "mounts pads motions", InSave::Unsure, kParts},
    {"module", "mounts pads produces", InSave::Unsure, kUntried},
    {"faction", "money active relations relations_locked licences", InSave::NewGame, kHeld},
    {"faction", "known behaviourset", InSave::Unsure, kUntried},
    {"race", "relations", InSave::Unsure, kUntried},
    {"race", "names", InSave::Later, kPeople},
    {"sector", "god", InSave::NewGame, kStart},
    {"sector", "resourceareas", InSave::Unsure, kFields},
    {"sector", "bounds_x bounds_y bounds_z centre_x centre_y centre_z", InSave::Unsure, kMap},
    {"job", "startactive", InSave::NewGame, kHeld},
    {"job", "preferbuilding", InSave::NewGame, kFirst},
    {"gamerules", "production", InSave::NewGame, kStart},
    {"gamerules", "station_scrap_min station_scrap_max", InSave::Later, kStations},
    {"gamerules", "ship_scrap_min ship_scrap_max equip_level equip_variation mod_chance", InSave::Later, kShips},

    {"ware item research waregroup basket basketware weapon shield engine module blueprint software supply drone paintmod clothing "
     "shipmod enginemod shieldmod weaponmod droplist lootbasket discount commission paint painttheme role post film influence shoteffect "
     "voicesequence music colour uiplace factionicon raceicon factionbanner factioncolor startpicture ship faction race sector cluster "
     "gamerules gatherspeed behaviourset experience scaninfo entitytype compatibility purpose startmenu startscene news notification emote effect particleeffect particledistance trail lenseffect fogmedium fogvolume stardust detaildistance sound reverb soundspace shipcamera usualcamera gfxlow gfxmedium gfxultra font mousecursor gamelanguage controlkey controls inputfeedback", "", InSave::Now, kFiles},
    {"startstation gamestart startgroup dockstation playercharacter", "", InSave::NewGame, kStart},
    {"job trafficships shipgroup loadout", "", InSave::Later, kShips},
    {"moduleset moduleplan stationplan stationgroup", "", InSave::Later, kStations},
    {"people", "", InSave::Later, kPeople},
    {"equipmentmod", "", InSave::Later, kMods},
    {"region asteroidfield regionyield resourceyield resourcesize regionplace", "", InSave::Unsure, kFields},
    {"clusterposition gate highway", "", InSave::Unsure, kMap},
    {"terraforming", "", InSave::Unsure, kProject},
    {"terraformingworld terraformingstat", "", InSave::Unsure, kWorld},
    {"mission script", "", InSave::Unsure, kScript},
    // what stands outside the forms: pictures, sounds, looks
    {"sky animation recording voiceline ownmusic uipicture uimenu uipanel uihud", "", InSave::Now, kFiles},
    {"traffic room roomgroup roommodel bridge container history terraforminggroup diplomacyaction diplomacyevent diplomacyoption "
     "diplomacygift diplomacyrules padpoints cockpit character mycharacter findrules findplace adsign sign prop propgroup targetpoint assignment stat missionquota clothingmod chapter", "", InSave::Unsure, kUntried},
};

bool among(std::string_view list, std::string_view word) {
    for (std::size_t at = 0; at < list.size();) {
        const auto end = std::min(list.find(' ', at), list.size());
        if (list.substr(at, end - at) == word) return true;
        at = end + 1;
    }
    return false;
}

}  // namespace

SaveReach in_save(std::string_view kind, std::string_view field, std::string_view action) {
    if (action == "removed") return {InSave::Unsure, kGone};
    if (action == "added") {
        if (kind == "faction") return {InSave::NewGame, kStart};  // (its stations and jobs' first ships)
        if (kind == "sector" || kind == "cluster") return {InSave::Unsure, kMap};
        if (kind == "terraformingworld") return {InSave::Unsure, kUntried};  // (written to join a running game, x4/terraform_world.h)
        field = {};
    }
    field = field.substr(0, field.find('/'));
    const auto rule = std::ranges::find_if(kRules, [&](const Rule& r) { return among(r.kinds, kind) && (r.fields.empty() || !field.empty() && among(r.fields, field)); });
    return rule == std::end(kRules) ? SaveReach{InSave::Unsure, {}} : SaveReach{rule->reach, rule->why};
}

std::string_view in_save_name(InSave reach) {
    constexpr std::string_view names[] = {"now", "later", "unsure", "newgame"};
    return names[static_cast<int>(reach)];
}

}  // namespace x4
