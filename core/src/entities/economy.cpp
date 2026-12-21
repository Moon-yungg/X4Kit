// Economy: trade wares, inventory items and ware groups (libraries/wares.xml, waregroups.xml)
#include <algorithm>
#include <string_view>

#include "entities.h"

namespace x4 {

bool ware_is(const pugi::xml_node& ware, std::initializer_list<const char*> transports) {
    std::string_view t = ware.attribute("transport").value();
    return std::any_of(transports.begin(), transports.end(), [&](const char* x) { return t == x; });
}

Section ware_price_section() {
    Section s{"price", L("Price"), "price", {}};
    s.fields = {
        {.key = "price_min", .label = L("Minimum price"), .type = FieldType::Integer, .path = "price/@min", .unit = L("Cr"),
         .help = L("The lowest price stations ask when their storage is full."), .min = 0},
        {.key = "price_average", .label = L("Average price"), .type = FieldType::Integer, .path = "price/@average", .unit = L("Cr"),
         .help = L("The reference price of the economy."), .min = 0},
        {.key = "price_max", .label = L("Maximum price"), .type = FieldType::Integer, .path = "price/@max", .unit = L("Cr"),
         .help = L("The highest price stations pay when they run out."), .min = 0},
    };
    return s;
}

Section ware_recipes_section() {
    Section s{"recipes", L("Production"), "recipes", {}};
    Field f{.key = "production", .label = L("Recipes"), .type = FieldType::Rows, .path = "production"};
    f.columns = {
        {.key = "method", .label = L("Method"), .path = "@method"},
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
        {.key = "time", .label = L("Cycle time"), .type = FieldType::Number, .path = "@time", .unit = L("s"), .min = 0},
        {.key = "amount", .label = L("Output"), .type = FieldType::Integer, .path = "@amount", .min = 0},
        {.key = "ingredients", .label = L("Ingredients"), .type = FieldType::Rows, .path = "primary/ware",
         .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"},
                     {.key = "amount", .label = L("Amount"), .type = FieldType::Integer, .path = "@amount", .min = 0}}},
    };
    s.fields = {f};
    return s;
}

Section ware_owners_section() {
    Section s{"owners", L("Sold by"), "owners", {}};
    s.fields = {{.key = "owners", .label = L("Factions"), .type = FieldType::Rows, .path = "owner",
                 .help = L("The factions that offer this at their stations and wharfs."),
                 .columns = {{.key = "faction", .label = L("Faction"), .type = FieldType::Ref, .path = "@faction", .ref = "faction"}}}};
    return s;
}

void add_economy_kinds(std::vector<EntityKind>& kinds) {
    EntityKind ware;
    ware.id = "ware";
    ware.label = L("Ware");
    ware.plural = L("Wares");
    ware.area = "economy";
    ware.glyph = "Assets";
    ware.file = "libraries/wares.xml";
    ware.rows = "/wares/ware";
    ware.description = "@description";
    ware.icon = "icon/@active";
    ware.group = "@group";
    ware.accept = [](const pugi::xml_node& w) { return ware_is(w, {"container", "liquid", "solid", "condensate"}) &&
                                                       !std::string_view(w.attribute("id").value()).starts_with("module_"); };
    ware.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            {.key = "group", .label = L("Group"), .type = FieldType::Ref, .path = "@group", .ref = "waregroup"},
            {.key = "transport", .label = L("Storage type"), .type = FieldType::Choice, .path = "@transport",
             .choices = {{"container", L("Container")}, {"liquid", L("Liquid")}, {"solid", L("Solid")}, {"condensate", L("Condensate")}}},
            {.key = "volume", .label = L("Volume"), .type = FieldType::Integer, .path = "@volume", .unit = L("m³"), .min = 0},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags"},
        }},
        ware_price_section(),
        ware_recipes_section(),
        ware_owners_section(),
    };
    ware.compare = {"transport", "volume", "price_min", "price_average", "price_max"};
    kinds.push_back(ware);

    EntityKind item = ware;
    item.id = "item";
    item.label = L("Inventory item");
    item.plural = L("Inventory items");
    item.glyph = "Project";
    item.accept = [](const pugi::xml_node& w) { return ware_is(w, {"inventory"}); };
    std::erase_if(item.sections[0].fields, [](auto& f) { return f.key == "transport"; });
    item.compare = {"volume", "price_min", "price_average", "price_max"};
    kinds.push_back(item);

    EntityKind group;
    group.id = "waregroup";
    group.label = L("Ware group");
    group.plural = L("Ware groups");
    group.area = "economy";
    group.glyph = "Group";
    group.file = "libraries/waregroups.xml";
    group.rows = "/groups/group";
    group.icon = "@factorymapicon";  // (@icon is a 512 px button picture with the symbol in its corner)
    group.sections = {{"general", L("General"), "", {
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
        {.key = "tier", .label = L("Tier"), .type = FieldType::Integer, .path = "@tier", .min = 0},
        {.key = "priority", .label = L("Priority"), .type = FieldType::Integer, .path = "@priority", .min = 0},
        {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags"},
    }}};
    group.compare = {"tier", "priority"};
    kinds.push_back(group);

    EntityKind basket;
    basket.id = "basket";
    basket.label = L("Ware list");
    basket.plural = L("Ware lists");
    basket.area = "economy";
    basket.glyph = "Boxes";
    basket.file = "libraries/baskets.xml";
    basket.rows = "/baskets/basket";
    basket.sections = {
        {"general", L("General"), "", {
            {.key = "title", .label = L("Name"), .path = "@name", .help = L("Players never see this name.")},
            {.key = "comment", .label = L("Description"), .path = "@description"},
        }},
        {"wares", L("Wares"), "rows", {
            {.key = "wares", .label = L("Wares"), .type = FieldType::Rows, .path = "wares/ware",
             .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"}}},
        }},
    };
    kinds.push_back(basket);
}

}  // namespace x4
