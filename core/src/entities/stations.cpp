// Stations: the modules one builds (a ware plus its macro) and how the factions plan their own stations with them
#include <string_view>

#include "entities.h"

namespace x4 {

namespace {

// "module_arg_prod_foodrations_01", "module_gen_stor_...": the kind of module is the third word of the id
const char* module_group(const pugi::xml_node& w) {
    std::string_view id = w.attribute("id").value();
    for (int skip = 0; skip < 2; ++skip) {
        auto at = id.find('_');
        if (at == std::string_view::npos) return L("Other");
        id.remove_prefix(at + 1);
    }
    auto word = id.substr(0, id.find('_'));
    if (word == "prod" || word == "proc") return L("Production");
    if (word == "stor") return L("Storage");
    if (word == "hab" || word == "welfare") return L("Habitats");
    if (word == "conn") return L("Connections");
    if (word == "dock" || word == "pier") return L("Docks and piers");
    if (word == "def") return L("Defence");
    if (word == "build" || word == "equip") return L("Shipyards and wharfs");
    if (word == "tradestation") return L("Trading stations");
    return L("Other");
}

bool has_word(std::string_view list, std::string_view word) {
    for (std::size_t p = 0; p < list.size();) {
        auto end = list.find(' ', p);
        if (end == std::string_view::npos) end = list.size();
        if (list.substr(p, end - p) == word) return true;
        p = end + 1;
    }
    return false;
}

const std::vector<FieldChoice> kShipSizes = {{"ship_xs", L("Very small (XS)")}, {"ship_s", L("Small (S)")}, {"ship_m", L("Medium (M)")}, {"ship_l", L("Large (L)")}, {"ship_xl", L("Very large (XL)")}};

Field whole(Field f) {
    f.type = FieldType::Integer;
    return f;
}

Field stat(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Number, .path = std::string("properties/") + path, .part = 1,
            .unit = unit, .help = help, .min = 0};
}

}  // namespace

void add_station_kinds(std::vector<EntityKind>& kinds) {
    EntityKind module;
    module.id = "module";
    module.label = L("Station module");
    module.plural = L("Station modules");
    module.area = "stations";
    module.glyph = "Factory";
    module.file = "libraries/wares.xml";
    module.rows = "/wares/ware";
    module.description = "@description";
    module.macro_ref = "component/@ref";
    module.icon_prefix = "module_";
    module.group_of = module_group;
    module.accept = [](const pugi::xml_node& w) { return has_word(w.attribute("tags").value(), "module"); };
    auto recipes = ware_recipes_section();
    recipes.label = L("Construction cost");
    for (auto& c : recipes.fields[0].columns)
        if (c.key == "time") c.label = L("Construction time"), c.help = L("How long building this module takes.");
    auto owners = ware_owners_section();
    owners.label = L("Blueprint sold by");
    module.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            {.key = "maker", .label = L("Built by"), .type = FieldType::Ref, .path = "properties/identification/@makerrace", .part = 1, .ref = "race", .optional = true},
            {.key = "licence", .label = L("Licence"), .type = FieldType::Choice, .path = "restriction/@licence", .help = L("The licence the player needs for the blueprint."),
             .choices = {{"", L("not set")}, {"station_gen_basic", L("Basic products")}, {"station_gen_intermediate", L("Intermediate products")},
                         {"station_gen_advanced", L("Advanced products")}, {"station_equip_sm", L("Equipment and ships, S and M")},
                         {"station_equip_lxl", L("Equipment and ships, L and XL")}, {"station_illegal", L("Illegal wares")}, {"station_venture", L("Ventures")}}},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags"},
            {.key = "shortname", .label = L("Short name"), .type = FieldType::Name, .path = "properties/identification/@shortname", .part = 1,
             .help = L("Shown where there is little room.")},
        }},
        {"stats", L("Properties"), "stats", {
            stat("hull", L("Hull"), "hull/@max", L("MJ")),
            {.key = "produces", .label = L("Produces"), .type = FieldType::Ref, .path = "properties/production/queue/@ware", .part = 1,
             .ref = "ware", .readonly = true},
            stat("cargo", L("Storage space"), "cargo/@max", L("m³")),
            {.key = "cargo_tags", .label = L("Stores"), .type = FieldType::Tags, .path = "properties/cargo/@tags", .part = 1,
             .help = L("container, liquid, solid or condensate"),
             .choices = {{"container", L("Container")}, {"liquid", L("Liquid")}, {"solid", L("Solid")}, {"condensate", L("Condensate")}}},
            whole(stat("workers", L("Workers needed"), "workforce/@max", "", L("With all of them the module works at its best."))),
            whole(stat("housing", L("Housing for workers"), "workforce/@capacity")),
            {.key = "housing_race", .label = L("Home of"), .type = FieldType::Ref, .path = "properties/workforce/@race", .part = 1, .ref = "race", .optional = true},
            whole(stat("units", L("Drone storage"), "storage/@unit")),
            stat("radar", L("Radar range"), "radar/@range", L("m")),
            whole(stat("secrecy", L("Secrecy level"), "secrecy/@level")),
            stat("explosion", L("Explosion damage"), "explosiondamage/@value", L("MJ"), L("Damage to its surroundings when it is destroyed.")),
            stat("explosion_shield", L("Explosion damage to shields"), "explosiondamage/@shield", L("MJ")),
            stat("growth", L("Workforce growth"), "workforce/@growthrate"),
            {.key = "claim", .label = L("Claims the sector"), .type = FieldType::Bool, .path = "properties/ownership/@claim", .part = 1,
             .help = L("Counts when the game decides who owns the sector."), .fallback = "false", .if_there = true},
            {.key = "builds", .label = L("Builds ships of"), .type = FieldType::Tags, .path = "properties/builder/@classes", .part = 1,
             .help = L("The sizes of ship it can build, e.g. ship_s and ship_m."), .choices = kShipSizes, .if_there = true},
            {.key = "equips", .label = L("Equips ships of"), .type = FieldType::Tags, .path = "properties/equip/@classes", .part = 1,
             .help = L("The sizes of ship it can equip and repair, e.g. ship_s and ship_m."), .choices = kShipSizes, .if_there = true},
            {.key = "supplies", .label = L("Supplies ships of"), .type = FieldType::Tags, .path = "properties/supply/@classes", .part = 1,
             .help = L("The sizes of ship it can supply with ammunition and drones, e.g. ship_s and ship_m."), .choices = kShipSizes, .if_there = true},
        }},
        {"research", L("Research for the blueprint"), "rows", {
            {.key = "research", .label = L("Research for the blueprint"), .type = FieldType::Rows, .path = "research/research/ware",
             .columns = {{.key = "ware", .label = L("Research"), .type = FieldType::Ref, .path = "@ware", .ref = "research"}}},
        }},
        {"research_time", L("Research time"), "", {
            {.key = "research_time", .label = L("Research time"), .type = FieldType::Number, .path = "research/@time", .unit = L("s"),
             .help = L("How long the player's researchers need for the blueprint."), .min = 0},
        }},
        {"sets", L("Building sets"), "rows", {
            {.key = "sets", .label = L("Building sets"), .type = FieldType::Rows, .path = "properties/build/sets/set", .part = 1,
             .help = L("The kinds of station that can have this module, e.g. factory or headquarters_player."),
             .columns = {{.key = "ref", .label = L("Set"), .type = FieldType::Ref, .path = "@ref", .ref = "moduleset"}}},
        }},
        ware_price_section(),
        recipes,
        owners,
    };
    module.compare = {"maker", "hull", "cargo", "workers", "housing", "price_average"};
    kinds.push_back(module);

    EntityKind set;
    set.id = "moduleset";
    set.label = L("Kind of station");
    set.plural = L("Building sets");
    set.glyph = "Factory";
    set.lookup = true;
    set.file = "libraries/modulesets.xml";
    set.rows = "/modulesets/set";
    kinds.push_back(set);

    EntityKind plan;
    plan.id = "moduleplan";
    plan.label = L("Station planning");
    plan.plural = L("Station planning");
    plan.area = "stations";
    plan.glyph = "Boxes";
    plan.file = "libraries/modules.xml";
    plan.rows = "/modules/module";
    plan.name_macro = [](const pugi::xml_node& m, const std::function<std::shared_ptr<const pugi::xml_document>(const std::string&)>& open) {
        auto groups = open("libraries/modulegroups.xml");
        auto group = groups->document_element().find_child_by_attribute("group", "name", m.attribute("group").value());
        return std::string(group.child("select").attribute("macro").value());
    };
    plan.icon_prefix = "module_";
    plan.sections = {
        {"general", L("Who builds it"), "", {
            {.key = "factions", .label = L("Factions"), .type = FieldType::Tags, .path = "category/@faction", .ref = "faction",
             .help = L("The factions that use this module for their own stations."), .bracketed = true},
            {.key = "races", .label = L("Races"), .type = FieldType::Tags, .path = "category/@race", .ref = "race", .bracketed = true},
            {.key = "ware", .label = L("Produces"), .type = FieldType::Ref, .path = "category/@ware", .ref = "ware", .optional = true},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "category/@tags",
             .choices = words({"module", "production", "processing", "recycling", "storage", "habitation", "welfare", "defence", "dockarea", "pier", "build", "equip", "connection", "claim", "radar"}), .bracketed = true},
            {.key = "group", .label = L("Module group"), .path = "@group", .readonly = true},
        }},
        // each DLC adds its factions as an element of its own, so that the base game's list stays as it is
        {"extensions", L("Also used by"), "rows", {
            {.key = "extensions", .label = L("Also used by"), .type = FieldType::Rows, .path = "category/extension",
             .help = L("The expansions add their factions and races here, one row each."),
             .columns = {{.key = "factions", .label = L("Factions"), .type = FieldType::Tags, .path = "@faction", .ref = "faction", .bracketed = true},
                         {.key = "races", .label = L("Races"), .type = FieldType::Tags, .path = "@race", .ref = "race", .bracketed = true}}},
        }},
        {"limits", L("How many"), "", {
            {.key = "limit", .label = L("Production modules at the start"), .type = FieldType::Integer, .path = "compatibilities/limits/@production", .min = 0},
            {.key = "maxlimit", .label = L("Production modules later"), .type = FieldType::Integer, .path = "compatibilities/maxlimits/@production", .min = 0},
        }},
        {"together", L("Built together with"), "rows", {
            {.key = "together", .label = L("Built together with"), .type = FieldType::Rows, .path = "compatibilities/production",
             .columns = {{.key = "ware", .label = L("Production of"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"},
                         {.key = "chance", .label = L("Chance"), .type = FieldType::Integer, .path = "@chance", .unit = L("%"), .min = 0}}},
        }},
    };
    plan.compare = {"ware", "limit", "maxlimit"};
    kinds.push_back(plan);

    // the stations a new game places before anything is built (libraries/god.xml)
    EntityKind start;
    start.id = "startstation";
    start.label = L("Station at the start");
    start.plural = L("Stations at the start");
    start.area = "stations";
    start.glyph = "Factory";
    start.file = "libraries/god.xml";
    start.rows = "/god/stations/station";
    start.name = "";
    start.group = "@owner";
    start.sections = {
        {"general", L("General"), "", {
            {.key = "owner", .label = L("Owner"), .type = FieldType::Ref, .path = "@owner", .ref = "faction", .twins = {"design_faction"}},
            {.key = "race", .label = L("Race"), .type = FieldType::Ref, .path = "@race", .ref = "race"},
            {.key = "type", .label = L("Type"), .type = FieldType::Choice, .path = "@type",
             .choices = {{"factory", L("Factory")}, {"tradingstation", L("Trading station")}, {"defence", L("Defence station")},
                         {"shipyard", L("Shipyard")}, {"wharf", L("Wharf")}, {"piratebase", L("Pirate base")}, {"headquarters", L("Headquarters")}, {"yakistation", L("Yaki station")}}},
            {.key = "active", .label = L("Active from the start"), .type = FieldType::Bool, .path = "@startactive", .fallback = "true"},
        }},
        {"location", L("Where"), "place", {
            {.key = "location_class", .label = L("Area"), .type = FieldType::Choice, .path = "location/@class",
             .choices = {{"galaxy", L("Galaxy")}, {"cluster", L("Cluster")}, {"sector", L("Sector")}, {"zone", L("Zone")}}},
            {.key = "location_macro", .label = L("Place"), .type = FieldType::Ref, .path = "location/@macro", .ref = "sector"},
            {.key = "location_faction", .label = L("In space of"), .type = FieldType::Tags, .path = "location/@faction",
             .ref = "faction", .bracketed = true, .since = 900},
            {.key = "location_comparison", .label = L("Relation to it"), .type = FieldType::Choice, .path = "location/@comparison",
             .choices = {{"ge", L("At least")}, {"exact", L("Exactly")}, {"gt", L("More than")}, {"lt", L("Less than")}, {"le", L("At most")}, {"not", L("Not")}}, .since = 900},
            {.key = "location_relation", .label = L("Standing"), .type = FieldType::Choice, .path = "location/@relation",
             .choices = {{"self", L("Own space")}, {"ally", L("Allied")}, {"member", L("Member")}, {"friend", L("Friendly")}, {"dock", L("Allowed to dock")}, {"neutral", L("Neutral")}, {"enemy", L("Hostile")}, {"kill", L("At war")}}, .since = 900},
            {.key = "x", .label = L("East"), .type = FieldType::Number, .path = "position/@x", .unit = L("m"),
             .help = L("Metres from the centre of the sector or zone.")},
            {.key = "y", .label = L("Height"), .type = FieldType::Number, .path = "position/@y", .unit = L("m")},
            {.key = "z", .label = L("North"), .type = FieldType::Number, .path = "position/@z", .unit = L("m")},
            {.key = "yaw", .label = L("Turned by"), .type = FieldType::Number, .path = "position/@yaw", .unit = L("°")},
            {.key = "pitch", .label = L("Pitch"), .type = FieldType::Number, .path = "position/@pitch", .unit = L("°")},
            {.key = "roll", .label = L("Roll"), .type = FieldType::Number, .path = "position/@roll", .unit = L("°")},
            {.key = "safepos", .label = L("Move to a safe position"), .type = FieldType::Bool, .path = "position/@safepos",
             .help = L("The game shifts the station when something is in the way."), .fallback = "true"},
            {.key = "solitary", .label = L("Alone in its zone"), .type = FieldType::Bool, .path = "location/@solitary"},
            {.key = "match_extension", .label = L("Only where its own mod or DLC is"), .type = FieldType::Bool, .path = "location/@matchextension",
             .help = L("On, as always when nothing is set: only sectors from the same mod or DLC as this entry, or of the base game if it is from there. Off for a mod's station in a sector of the game."), .fallback = "true"},
            {.key = "hazardous", .label = L("Hazardous regions allowed"), .type = FieldType::Bool, .path = "location/region/@allowhazardous", .fallback = "false"},
            {.key = "core_min", .label = L("Distance to the core, at least"), .type = FieldType::Number, .path = "location/corerange/@min",
             .help = L("Up to 100 % is within the sector's core, more lies beyond it by that much."), .min = 0, .percent = true},
            {.key = "core_max", .label = L("Distance to the core, at most"), .type = FieldType::Number, .path = "location/corerange/@max", .min = 0, .percent = true},
        }},
        {"design", L("What it looks like"), "", {
            {.key = "design_faction", .label = L("Design of"), .type = FieldType::Ref, .path = "station/select/@faction", .ref = "faction",
             .help = L("The game picks one of this faction's designs that has the tags below."), .optional = true},
            {.key = "design_tags", .label = L("Kind of station"), .type = FieldType::Tags, .path = "station/select/@tags",
             .choices = words({"factory", "defence", "wharf", "shipyard", "equipmentdock", "tradestation", "piratebase"}), .bracketed = true},
            {.key = "plan", .label = L("Construction plan"), .type = FieldType::Ref, .path = "station/@constructionplan", .ref = "stationplan", .help = L("One certain design instead."), .quoted = true, .optional = true},
            {.key = "macro", .label = L("Finished station"), .path = "station/@macro", .help = L("The internal name of a station that is not built from modules.")},
            {.key = "loadout", .label = L("Quality of the equipment"), .type = FieldType::Number, .path = "station/loadout/level/@exact",
             .help = L("0 % is the weakest equipment, 100 % the best."), .min = 0, .max = 1, .percent = true, .bar = true},
            {.key = "loadout_variation", .label = L("Equipment variation"), .type = FieldType::Number, .path = "station/loadout/variation/@exact",
             .help = L("How much the equipment may stray from that level, 0 to 100 %."), .min = 0, .max = 1, .percent = true, .bar = true},
            {.key = "respawnable", .label = L("Comes back when destroyed"), .type = FieldType::Bool, .path = "@respawnable"},
            {.key = "plan_loadout", .label = L("Equipment as in the plan"), .type = FieldType::Bool, .path = "station/loadout/@useplanloadout",
             .help = L("On: turrets and shields as the construction plan has them; the level above does not count."), .fallback = "false"},
            {.key = "encyclopedia", .label = L("In the encyclopedia"), .type = FieldType::Bool, .path = "@encyclopedia",
             .help = L("The player can read about this station in the encyclopedia."), .fallback = "false"},
        }},
        {"quota", L("How many"), "", {
            {.key = "quota_galaxy", .label = L("In the whole galaxy"), .type = FieldType::Integer, .path = "quotas/quota/@galaxy", .min = 0},
            {.key = "quota_sector", .label = L("Per sector"), .type = FieldType::Integer, .path = "quotas/quota/@sector", .min = 0},
            {.key = "quota_zone", .label = L("Per zone"), .type = FieldType::Integer, .path = "quotas/quota/@zone", .min = 0},
            {.key = "quota_start", .label = L("Only in this game start"), .type = FieldType::Ref, .path = "quotas/quota/@gamestart", .ref = "gamestart",
             .help = L("The station is placed only when the player chose this start. Empty: in all."), .optional = true},
        }},
    };
    start.compare = {"owner", "race", "type", "active", "quota_galaxy", "quota_sector"};
    kinds.push_back(start);
}

}  // namespace x4
