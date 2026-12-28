// Economy: trade wares, inventory items and ware groups (libraries/wares.xml, waregroups.xml)
#include <algorithm>
#include <string_view>

#include "entities.h"

namespace x4 {

bool ware_is(const pugi::xml_node& ware, std::initializer_list<const char*> transports) {
    std::string_view t = ware.attribute("transport").value();
    return std::any_of(transports.begin(), transports.end(), [&](const char* x) { return t == x; });
}

// (what a price or a recipe leaves out comes from <defaults> at the top of wares.xml)
Section ware_price_section() {
    Section s{"price", L("Price"), "price", {}};
    s.fields = {
        {.key = "price_min", .label = L("Minimum price"), .type = FieldType::Integer, .path = "price/@min", .unit = L("Cr"),
         .help = L("The lowest price stations ask when their storage is full."), .fallback = "1", .min = 0},
        {.key = "price_average", .label = L("Average price"), .type = FieldType::Integer, .path = "price/@average", .unit = L("Cr"),
         .help = L("The reference price of the economy."), .fallback = "1", .min = 0},
        {.key = "price_max", .label = L("Maximum price"), .type = FieldType::Integer, .path = "price/@max", .unit = L("Cr"),
         .help = L("The highest price stations pay when they run out."), .fallback = "1", .min = 0},
    };
    return s;
}

static bool has_word(std::string_view list, std::string_view word) {
    for (std::size_t p = 0; p < list.size();) {
        auto end = list.find(' ', p);
        if (end == std::string_view::npos) end = list.size();
        if (list.substr(p, end - p) == word) return true;
        p = end + 1;
    }
    return false;
}

std::vector<FieldChoice> words(std::initializer_list<const char*> all) {
    std::vector<FieldChoice> out;
    for (auto* w : all) out.push_back({w, w});
    return out;
}

std::vector<FieldChoice> licences(std::initializer_list<const char*> first) {
    static const std::vector<FieldChoice> all = {
        {"generaluseship", L("General use ships")}, {"militaryship", L("Military ships")}, {"capitalship", L("Capital ships")},
        {"generaluseequipment", L("General use equipment")}, {"militaryequipment", L("Military equipment")}, {"capitalequipment", L("Capital ship equipment")},
        {"station_gen_basic", L("Basic products")}, {"station_gen_intermediate", L("Intermediate products")}, {"station_gen_advanced", L("Advanced products")},
        {"station_equip_sm", L("Equipment and ships, S and M")}, {"station_equip_lxl", L("Equipment and ships, L and XL")},
        {"station_illegal", L("Illegal wares")}, {"station_venture", L("Ventures")},
        {"ceremonyfriend", L("Friend of the faction")}, {"ceremonyally", L("Ally of the faction")},
        {"police", L("Police")}, {"shipsalecontract", L("Ship sale contract")}, {"subgroupfriend", L("Member of the secret service")},
        {"tradesubscription", L("Trade offer subscription")}};
    std::vector<FieldChoice> out{{"", L("not set")}};
    const auto is_first = [&](const FieldChoice& c) { return std::any_of(first.begin(), first.end(), [&](std::string_view f) { return c.value.starts_with(f); }); };
    std::copy_if(all.begin(), all.end(), std::back_inserter(out), is_first);
    std::remove_copy_if(all.begin(), all.end(), std::back_inserter(out), is_first);
    return out;
}

// the ways to build something the game knows; a mod may name others (Field::found_in)
static std::vector<FieldChoice> methods() {
    return {{"default", L("Standard")}, {"closedloop", L("Closed loop")}, {"terran", L("Terran")}, {"teladi", L("Teladi")}, {"boron", L("Boron")}, {"paranid", L("Paranid")},
            {"split", L("Split")}, {"xenon", L("Xenon")}, {"recycling", L("Recycling")}, {"processing", L("Processing")}};
}

Section ware_recipes_section() {
    Section s{"recipes", L("Production"), "recipes", {}};
    Field f{.key = "production", .label = L("Recipes"), .type = FieldType::Rows, .path = "production"};
    f.columns = {
        {.key = "method", .label = L("Method"), .type = FieldType::Choice, .path = "@method", .choices = methods(), .found_in = kMethodsIn},
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
        {.key = "time", .label = L("Cycle time"), .type = FieldType::Number, .path = "@time", .unit = L("s"), .fallback = "10", .min = 0},
        {.key = "amount", .label = L("Output"), .type = FieldType::Integer, .path = "@amount", .fallback = "1", .min = 0},
        {.key = "ingredients", .label = L("Ingredients"), .type = FieldType::Rows, .path = "primary/ware",
         .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"},
                     {.key = "amount", .label = L("Amount"), .type = FieldType::Integer, .path = "@amount", .min = 0}}},
        {.key = "workforce", .label = L("Extra output with a full workforce"), .type = FieldType::Number, .path = "effects/effect[@type='work']/@product", .fallback = "0", .min = 0, .percent = true},
        {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags"},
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
                                                       !std::string_view(w.attribute("id").value()).starts_with("module_") &&
                                                       // (a mod's modules are named as it likes; the tag and what they build tell)
                                                       !w.child("component") && (" " + std::string(w.attribute("tags").value()) + " ").find(" module ") == std::string::npos; };
    ware.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            {.key = "group", .label = L("Group"), .type = FieldType::Ref, .path = "@group", .ref = "waregroup", .optional = true},
            {.key = "transport", .label = L("Storage type"), .type = FieldType::Choice, .path = "@transport",
             .choices = {{"container", L("Container")}, {"liquid", L("Liquid")}, {"solid", L("Solid")}, {"condensate", L("Condensate")}}},
            {.key = "volume", .label = L("Volume"), .type = FieldType::Integer, .path = "@volume", .unit = L("m³"), .fallback = "1", .min = 0},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags",
             .choices = words({"economy", "equipment", "inventory", "crafting", "gift", "bribe", "research", "module", "ship", "paintmod", "equipmentmod", "clothingmod", "personalupgrade", "tradeonly", "missiononly",
                               "hidden", "noblueprint", "noplayerblueprint", "nocustomgamestart", "disallowdrop", "deprecated"})},
            {.key = "illegal", .label = L("Illegal for"), .type = FieldType::Tags, .path = "@illegal", .ref = "faction",
             .help = L("The police of these factions confiscate it and fine whoever carries it.")},
            {.key = "restriction", .label = L("Licence to buy it"), .type = FieldType::Choice, .path = "restriction/@licence",
             .help = L("Its owners sell it only to who holds this licence of theirs. Not set: to anyone they trade with."),
             .choices = licences({"generaluseequipment", "militaryequipment", "capitalequipment"}), .found_in = kLicencesIn},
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
    for (auto& s : item.sections)
        if (s.id == "recipes")
            for (auto& c : s.fields[0].columns)
                if (c.key == "ingredients") c.columns[0].ref = "item";  // items are crafted from items
    item.compare = {"volume", "price_min", "price_average", "price_max"};
    kinds.push_back(item);

    // what the player researches at their headquarters. The research menu makes its rows of these alone: one without a
    // predecessor begins a row, the others stand right of theirs, rows sorted by the place in the menu, a gap between
    // hundreds (menu_research.lua)
    EntityKind research = ware;
    research.id = "research";
    research.label = L("Research");
    research.plural = L("Research");
    research.glyph = "Lightbulb";
    research.group = "";
    research.accept = [](const pugi::xml_node& w) { return ware_is(w, {"research"}); };
    research.group_of = [](const pugi::xml_node& w) {
        const std::string_view tags = w.attribute("tags").value();
        if (has_word(tags, "missiononly")) return L("Set by missions");
        if (has_word(tags, "hidden")) return L("Not in the menu");
        return L("In the research menu");
    };
    research.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            {.key = "time", .label = L("Research time"), .type = FieldType::Number, .path = "research/@time", .unit = L("s"), .min = 0},
            {.key = "place", .label = L("Place in the menu"), .type = FieldType::Integer, .path = "@sortorder",
             .help = L("Rows are sorted by this number. Research that needs another stands behind it; each hundred is a block of its own."), .min = 0},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags",
             .help = L("hidden: not in the menu. missiononly: only a mission or script grants it. nocustomgamestart: not offered in custom game starts."),
             .choices = words({"research", "hidden", "missiononly", "nocustomgamestart"})},
        }},
        {"needs", L("What must be researched first"), "warechips", {
            {.key = "needs", .label = L("What must be researched first"), .type = FieldType::Rows, .path = "research/research/ware",
             .columns = {{.key = "ware", .label = L("Research"), .type = FieldType::Ref, .path = "@ware", .ref = "research"}}},
        }},
        {"cost", L("What it costs"), "rows", {
            {.key = "cost", .label = L("Wares"), .type = FieldType::Rows, .path = "research/primary/ware",
             .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"},
                         {.key = "amount", .label = L("Amount"), .type = FieldType::Integer, .path = "@amount", .min = 0}}},
        }},
    };
    research.compare = {"time", "place"};
    kinds.push_back(research);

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
        {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags", .choices = words({"tradable", "buildable", "craftable"})},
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
             .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "basketware"}}},
        }},
    };
    kinds.push_back(basket);

    // what such a list may hold: a third of the game's entries are inventory items, some are research
    EntityKind any;
    any.id = "basketware";
    any.label = L("Ware");
    any.plural = L("Wares");
    any.glyph = "Assets";
    any.lookup = true;
    any.file = ware.file;
    any.rows = ware.rows;
    any.icon = ware.icon;
    any.accept = [trade = ware.accept](const pugi::xml_node& w) { return trade(w) || ware_is(w, {"inventory", "research"}); };
    kinds.push_back(any);
}

}  // namespace x4
