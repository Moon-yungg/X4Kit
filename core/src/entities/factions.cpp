// Factions, their relations and licences, and races (libraries/factions.xml, races.xml)
#include "entities.h"

namespace x4 {

// one part of a colour written in place (<color r="0" g="85" b="255"/>, as mods still do)
static Field channel(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Integer, .path = path, .min = 0, .max = 255};
}

static Field number(const char* key, const char* label, const char* path, const char* unit) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .unit = unit, .min = 0};
}

// how much of the usual: 1 in the file, and where nothing is set (races.xsd)
static Field factor(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .fallback = "1", .min = 0, .percent = true};
}

void add_faction_kinds(std::vector<EntityKind>& kinds) {
    EntityKind faction;
    faction.id = "faction";
    faction.label = L("Faction");
    faction.plural = L("Factions");
    faction.area = "factions";
    faction.glyph = "Flag";
    faction.file = "libraries/factions.xml";
    faction.rows = "/factions/faction";
    faction.description = "@description";
    faction.icon = "icon/@active";
    faction.group = "@primaryrace";
    faction.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            {.key = "shortname", .label = L("Ship prefix"), .type = FieldType::Name, .path = "@shortname"},
            {.key = "prefixname", .label = L("Short form of the name"), .type = FieldType::Name, .path = "@prefixname"},
            {.key = "race", .label = L("Main race"), .type = FieldType::Ref, .path = "@primaryrace", .ref = "race", .optional = true},
            {.key = "police", .label = L("Police"), .type = FieldType::Ref, .path = "@policefaction", .ref = "faction", .optional = true},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags",  // (factions.xsd)
             .choices = words({"aggressive", "barterships", "barterwares", "claimspace", "economic", "extrarepair", "hidden", "noblueprintsale", "nobuildunits", "nodiplomacyselection",
                               "nolicencesale", "noplayerbuyships", "noplayersellships", "noresupply", "notradeoffer", "pirate", "plunder", "police", "privateloadout", "privateship",
                               "protective", "publicloadout", "publicship", "standard", "visitor", "watchdoguser"})},
            {.key = "spacename", .label = L("Name of its space"), .type = FieldType::Name, .path = "@spacename"},
            {.key = "homespacename", .label = L("Name of its home space"), .type = FieldType::Name, .path = "@homespacename"},
            {.key = "behaviourset", .label = L("Flight behaviour"), .type = FieldType::Choice, .path = "@behaviourset",
             .choices = {{"default", L("Usual")}, {"khaak", L("Kha'ak")}, {"xenon", L("Xenon")}}},
            {.key = "active", .label = L("Active from the start"), .type = FieldType::Bool, .path = "@active", .fallback = "true"},
            {.key = "relations_locked", .label = L("Relations never change"), .type = FieldType::Bool, .path = "relations/@locked"},
            {.key = "money", .label = L("Money"), .type = FieldType::Integer, .path = "account/@amount", .unit = L("Cr"),
             .help = L("What it has at the start of a game. Empty: it never has to count its money."), .min = 0},
            // (factions.xsd: "use range 0.1 to 10.0", 0 is the race's)
            {.key = "construction_bias", .label = L("Shape of its stations"), .type = FieldType::Number, .path = "@constructionbias",
             .help = L("Below 1 its stations grow upwards, above 1 sideways; from 0.1 to 10. Empty: as its race builds."), .min = 0, .max = 10},
            {.key = "build_method", .label = L("Way of building"), .type = FieldType::Choice, .path = "buildrules/@method",
             .help = L("Which recipes its shipyards and stations build by. Usual: those of its race."),
             .choices = {{"", L("Usual")}, {"default", L("Standard")}, {"closedloop", L("Closed loop")}, {"recycling", L("Recycling")}, {"boron", L("Boron")},
                         {"paranid", L("Paranid")}, {"split", L("Split")}, {"teladi", L("Teladi")}, {"terran", L("Terran")}, {"xenon", L("Xenon")}}},
        }},
        {"look", L("Symbol and colour"), "factionlook", {
            {.key = "icon", .label = L("Symbol"), .type = FieldType::Ref, .path = "icon/@active", .ref = "factionicon"},
            {.key = "icon_inactive", .label = L("Symbol, dimmed"), .type = FieldType::Ref, .path = "icon/@inactive", .ref = "factionicon"},
            {.key = "banner", .label = L("Banner"), .type = FieldType::Ref, .path = "icon/@banner", .ref = "factionbanner", .optional = true},
            {.key = "color", .label = L("Colour"), .type = FieldType::Ref, .path = "color/@ref", .ref = "factioncolor"},
            channel("color_r", L("Red"), "color/@r"),
            channel("color_g", L("Green"), "color/@g"),
            channel("color_b", L("Blue"), "color/@b"),
        }},
        {"relations", L("Relations"), "relations", {
            {.key = "relations", .label = L("Relations"), .type = FieldType::Rows, .path = "relations/relation",
             .help = L("How this faction starts out towards others, in the points of the game's menu: -30 is war, 30 an alliance."),
             .columns = {{.key = "faction", .label = L("Faction"), .type = FieldType::Ref, .path = "@faction", .ref = "faction"},
                         {.key = "relation", .label = L("Relation"), .type = FieldType::Number, .path = "@relation", .min = -1, .max = 1}}},
        }},
        {"licences", L("Licences"), "licences", {
            {.key = "licences", .label = L("Licences"), .type = FieldType::Rows, .path = "licences/licence",
             .columns = {{.key = "type", .label = L("Licence"), .path = "@type"},
                         {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                         {.key = "minrelation", .label = L("Needed relation"), .type = FieldType::Number, .path = "@minrelation", .min = -1, .max = 1, .standing = true},
                         {.key = "price", .label = L("Price"), .type = FieldType::Integer, .path = "@price", .unit = L("Cr"), .min = 0},
                         {.key = "granted", .label = L("Granted to it by"), .type = FieldType::Tags, .path = "@factions", .ref = "faction"},
                         {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description",
                          .help = L("What players read about the licence.")},
                         {.key = "precursor", .label = L("Needs before it"), .type = FieldType::Choice, .path = "@precursor", .help = L("The licence one must have to get this one."),
                          .choices = {{"", L("not set")}, {"ceremonyfriend", L("Friend of the faction")}, {"ceremonyally", L("Ally of the faction")},
                                      {"generaluseship", L("General use ships")}, {"militaryship", L("Military ships")}, {"capitalship", L("Capital ships")},
                                      {"generaluseequipment", L("General use equipment")}, {"militaryequipment", L("Military equipment")},
                                      {"capitalequipment", L("Capital ship equipment")}, {"station_gen_basic", L("Basic products")},
                                      {"station_gen_intermediate", L("Intermediate products")}, {"station_gen_advanced", L("Advanced products")}}}}},
        }},
    };
    faction.compare = {"shortname", "prefixname", "race", "police"};
    kinds.push_back(faction);

    EntityKind race;
    race.id = "race";
    race.label = L("Race");
    race.plural = L("Races");
    race.area = "factions";
    race.glyph = "People";
    race.file = "libraries/races.xml";
    race.rows = "/races/race";
    race.description = "@description";
    race.icon = "icon/@active";
    race.sections = {{"general", L("General"), "", {
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
        {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
        {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags", .choices = words({"hidden", "nocockpitview", "workforce"})},
        {.key = "shortname", .label = L("Short name"), .type = FieldType::Name, .path = "@shortname"},
        {.key = "spacename", .label = L("Name of its space"), .type = FieldType::Name, .path = "@spacename"},
        {.key = "homespacename", .label = L("Name of its home space"), .type = FieldType::Name, .path = "@homespacename"},
        {.key = "names", .label = L("Names of its people"), .type = FieldType::Choice, .path = "@names", .help = L("Whose names the game gives its people."),
         .choices = {{"", L("none")}, {"20301", L("Argon names")}, {"20305", L("Boron names")}, {"20306", L("Paranid names")},
                     {"20302", L("Split names")}, {"20303", L("Teladi names")}, {"20304", L("Terran names")}}},
    }},
    {"look", L("Symbol and engine trail"), "stats", {
        {.key = "icon", .label = L("Symbol"), .type = FieldType::Ref, .path = "icon/@active", .ref = "raceicon"},
        {.key = "icon_inactive", .label = L("Symbol, dimmed"), .type = FieldType::Ref, .path = "icon/@inactive", .ref = "raceicon"},
        {.key = "trail_hue", .label = L("Trail: hue"), .type = FieldType::Number, .path = "trail/@hue", .unit = L("°"), .fallback = "0", .min = 0, .max = 360, .bar = true},
        factor("trail_saturation", L("Trail: saturation"), "trail/@saturation"),
        factor("trail_brightness", L("Trail: brightness"), "trail/@brightness"),
        factor("trail_contrast", L("Trail: contrast"), "trail/@contrast"),
    }},
    {"body", L("People"), "stats", {
        number("height", L("Height"), "character/@height", L("m")),
        number("walk", L("Walking speed"), "character/speed/@walk", L("m/s")),
        number("slowwalk", L("Strolling speed"), "character/speed/@slowwalk", L("m/s")),
        number("run", L("Running speed"), "character/speed/@run", L("m/s")),
    }},
    {"relations", L("Relations"), "rows", {
        {.key = "relations", .label = L("Relations"), .type = FieldType::Rows, .path = "relations/relation",
         .columns = {{.key = "race", .label = L("Race"), .type = FieldType::Ref, .path = "@race", .ref = "race"},
                     {.key = "relation", .label = L("Relation"), .type = FieldType::Choice, .path = "@relation",
                      .choices = {{"-1", L("Dislike")}, {"0", L("Neutral")}, {"1", L("Like")}}}}},
    }}};
    kinds.push_back(race);
}

}  // namespace x4
