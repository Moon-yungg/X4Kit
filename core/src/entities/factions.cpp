// Factions, their relations and licences, and races (libraries/factions.xml, races.xml)
#include "entities.h"

namespace x4 {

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
            {.key = "shortname", .label = L("Short name"), .type = FieldType::Name, .path = "@shortname"},
            {.key = "prefixname", .label = L("Ship prefix"), .type = FieldType::Name, .path = "@prefixname"},
            {.key = "race", .label = L("Main race"), .type = FieldType::Ref, .path = "@primaryrace", .ref = "race"},
            {.key = "police", .label = L("Police"), .type = FieldType::Ref, .path = "@policefaction", .ref = "faction"},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags"},
        }},
        {"relations", L("Relations"), "relations", {
            {.key = "relations", .label = L("Relations"), .type = FieldType::Rows, .path = "relations/relation",
             .help = L("How this faction starts out towards others: -1 is war, 1 is an alliance."),
             .columns = {{.key = "faction", .label = L("Faction"), .type = FieldType::Ref, .path = "@faction", .ref = "faction"},
                         {.key = "relation", .label = L("Relation"), .type = FieldType::Number, .path = "@relation", .min = -1, .max = 1}}},
        }},
        {"licences", L("Licences"), "licences", {
            {.key = "licences", .label = L("Licences"), .type = FieldType::Rows, .path = "licences/licence",
             .columns = {{.key = "type", .label = L("Licence"), .path = "@type"},
                         {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                         {.key = "minrelation", .label = L("Needed relation"), .type = FieldType::Number, .path = "@minrelation", .min = -1, .max = 1},
                         {.key = "price", .label = L("Price"), .type = FieldType::Integer, .path = "@price", .unit = L("Cr"), .min = 0}}},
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
        {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags"},
    }}};
    kinds.push_back(race);
}

}  // namespace x4
