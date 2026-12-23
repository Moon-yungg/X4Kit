// The game's basic lists: colours, loot, discounts, modifications, ship groups, crews, posts. Each stands in the area of
// its topic; "basics" holds only what belongs to none.
#include <algorithm>
#include <format>

#include "entities.h"

namespace x4 {

std::string colour_text(const pugi::xml_node& c) {
    const auto part = [&](const char* k) { return std::clamp(c.attribute(k).as_int(), 0, 255); };
    return std::format("#{:02x}{:02x}{:02x}", part("r"), part("g"), part("b"));
}

static EntityKind list(const char* id, const char* label, const char* plural, const char* area, const char* glyph, const char* file, const char* rows) {
    EntityKind k;
    k.id = id;
    k.label = label;
    k.plural = plural;
    k.area = area;
    k.glyph = glyph;
    k.file = file;
    k.rows = rows;
    return k;
}

static Field number(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .help = help};
}

static std::vector<FieldChoice> skills() {
    return {{"piloting", L("Piloting")}, {"management", L("Management")}, {"engineering", L("Engineering")}, {"boarding", L("Boarding")}, {"morale", L("Morale")}};
}

static void add_colours(std::vector<EntityKind>& kinds) {
    auto colour = list("colour", L("Colour"), L("Colours"), "factions", "Color", "libraries/colors.xml", "/colormap/colors/color");
    colour.name = "";
    colour.icon_of = colour_text;
    colour.sections = {{"general", L("General"), "colour", {
        {.key = "r", .label = L("Red"), .type = FieldType::Integer, .path = "@r", .min = 0, .max = 255},
        {.key = "g", .label = L("Green"), .type = FieldType::Integer, .path = "@g", .min = 0, .max = 255},
        {.key = "b", .label = L("Blue"), .type = FieldType::Integer, .path = "@b", .min = 0, .max = 255},
        {.key = "a", .label = L("Opacity"), .type = FieldType::Integer, .path = "@a", .help = L("0 is invisible, 255 is solid."), .fallback = "255", .min = 0, .max = 255},
        {.key = "glow", .label = L("Glow"), .type = FieldType::Number, .path = "@glow", .help = L("How much it shines, from 0 to 1."), .fallback = "0", .min = 0, .max = 1},
    }}};
    colour.compare = {"r", "g", "b", "a", "glow"};
    kinds.push_back(colour);
}

static void add_loot(std::vector<EntityKind>& kinds) {
    auto drops = list("droplist", L("Loot"), L("Loot lists"), "economy", "Boxes", "libraries/drops.xml", "/droplists/droplist");
    drops.name = "";
    drops.sections = {{"drops", L("What can be left behind"), "rows", {
        {.key = "drops", .label = L("What can be left behind"), .type = FieldType::Rows, .path = "drop",
         .columns = {{.key = "macro", .label = L("Container"), .path = "@macro"},
                     {.key = "basket", .label = L("Contents"), .type = FieldType::Ref, .path = "collectable/wares/@ref", .ref = "lootbasket", .optional = true},
                     {.key = "chance", .label = L("Chance"), .type = FieldType::Number, .path = "@chance", .unit = "%", .min = 0, .max = 100},
                     {.key = "min", .label = L("At least"), .type = FieldType::Integer, .path = "@min", .min = 0},
                     {.key = "max", .label = L("At most"), .type = FieldType::Integer, .path = "@max", .min = 0}}},
    }}};
    kinds.push_back(drops);

    auto basket = list("lootbasket", L("Loot contents"), L("Loot contents"), "economy", "Project", "libraries/drops.xml", "/droplists/wares");
    basket.name = "";
    basket.sections = {{"wares", L("Wares"), "rows", {
        {.key = "wares", .label = L("Wares"), .type = FieldType::Rows, .path = "select",
         .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "ware/@ware", .ref = "item"},
                     {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "@weight", .help = L("How often this one is drawn, compared to the others."), .min = 0, .share = true},
                     {.key = "min", .label = L("At least"), .type = FieldType::Integer, .path = "ware/@min", .min = 0},
                     {.key = "max", .label = L("At most"), .type = FieldType::Integer, .path = "ware/@max", .min = 0}}},
    }}};
    kinds.push_back(basket);
}

static void add_unlocks(std::vector<EntityKind>& kinds) {
    const auto unlock = [&](const char* id, const char* label, const char* plural, const char* rows, const char* wares, const char* amount) {
        auto k = list(id, label, plural, "economy", "Money", "libraries/unlocks.xml", rows);
        k.sections = {
            {"general", L("General"), "", {
                {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                {.key = "wares", .label = L("Wares"), .type = FieldType::Tags, .path = wares, .ref = "ware", .help = L("Empty: for every ware.")},
                {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "conditions/@weight", .help = L("How often this one is drawn, compared to the others."), .min = 0},
            }},
            {"amount", amount, "", {
                {.key = "amount_min", .label = L("At least"), .type = FieldType::Number, .path = "actions/amount/@min", .unit = "%", .min = 0},
                {.key = "amount_max", .label = L("At most"), .type = FieldType::Number, .path = "actions/amount/@max", .unit = "%", .min = 0},
                {.key = "duration_min", .label = L("Lasts at least"), .path = "actions/duration/@min", .help = L("With its unit: 24h, 30min.")},
                {.key = "duration_max", .label = L("Lasts at most"), .path = "actions/duration/@max", .help = L("With its unit: 24h, 30min.")},
            }},
            {"finding", L("Finding it by scanning"), "", {
                {.key = "distance", .label = L("Distance"), .path = "conditions/distance/@exact", .help = L("With its unit: 600m.")},
                {.key = "scanner_min", .label = L("Scanner level, at least"), .type = FieldType::Integer, .path = "conditions/scannerlevel/@min", .min = 0},
                {.key = "scanner_max", .label = L("Scanner level, at most"), .type = FieldType::Integer, .path = "conditions/scannerlevel/@max", .min = 0},
            }}};
        k.compare = {"weight", "amount_min", "amount_max"};
        kinds.push_back(k);
    };
    unlock("discount", L("Discount"), L("Discounts"), "/unlocks/discount", "conditions/wares/@sells", L("Discount"));
    unlock("commission", L("Commission"), L("Commissions"), "/unlocks/commission", "conditions/wares/@buys", L("Commission"));
}

static void add_modifications(std::vector<EntityKind>& kinds) {
    const std::vector<FieldChoice> qualities = {{"1", L("Basic")}, {"2", L("Enhanced")}, {"3", L("Exceptional")}};
    auto mod = list("equipmentmod", L("Equipment modification"), L("Equipment modifications"), "ships", "Settings", "libraries/equipmentmods.xml", "/equipmentmods/*/*");
    mod.id_attribute = "ware";
    mod.name = "";
    mod.name_text = [](const pugi::xml_node& m, const auto& name) { return name("item", m.attribute("ware").value()); };
    mod.group_of = [](const pugi::xml_node& m) {
        const std::string_view of = m.parent().name();
        return of == "weapon" ? L("Weapons") : of == "engine" ? L("Engines") : of == "shield" ? L("Shields") : L("Ships");
    };
    mod.sections = {{"general", L("General"), "", {
        {.key = "quality", .label = L("Quality"), .type = FieldType::Choice, .path = "@quality", .choices = qualities},
        number("min", L("Effect, at least"), "@min", L("A factor: 1.2 is 20 % more. For capacities a number of pieces.")),
        number("max", L("Effect, at most"), "@max", L("A factor: 1.2 is 20 % more. For capacities a number of pieces.")),
        {.key = "bonus_chance", .label = L("Chance of extra effects"), .type = FieldType::Number, .path = "bonus/@chance", .help = L("From 0 to 1; 1 is always."), .min = 0, .max = 1},
        {.key = "bonus_max", .label = L("Extra effects, at most"), .type = FieldType::Integer, .path = "bonus/@max", .min = 0},
    }}};
    mod.compare = {"quality", "min", "max", "bonus_max"};
    kinds.push_back(mod);

    auto paint = list("paint", L("Paint"), L("Paints"), "ships", "Paint", "libraries/paintmods.xml", "/paintmods/paint");
    paint.id_attribute = "ware";
    paint.name = "";
    paint.name_text = [](const pugi::xml_node& m, const auto& name) { return name("item", m.attribute("ware").value()); };
    paint.sections = {
        {"general", L("Colour"), "", {
            {.key = "quality", .label = L("Quality"), .type = FieldType::Choice, .path = "@quality", .choices = qualities},
            number("hue", L("Hue"), "@hue"), number("saturation", L("Saturation"), "@saturation"), number("brightness", L("Brightness"), "@brightness"),
            number("metal", L("Metallic"), "@metal"), number("smooth", L("Smoothness"), "@smooth"), number("dirt", L("Dirt"), "@dirt"), number("extradirt", L("Extra dirt"), "@extradirt"),
        }},
        {"pattern", L("Pattern"), "", {
            {.key = "pattern", .label = L("Picture"), .path = "@pattern"},
            {.key = "red", .label = L("Red"), .type = FieldType::Integer, .path = "@red", .min = 0, .max = 255},
            {.key = "green", .label = L("Green"), .type = FieldType::Integer, .path = "@green", .min = 0, .max = 255},
            {.key = "blue", .label = L("Blue"), .type = FieldType::Integer, .path = "@blue", .min = 0, .max = 255},
            number("scale", L("Scale"), "@scale"), number("strength", L("Strength"), "@strength"), number("sharpness", L("Sharpness"), "@sharpness"),
            {.key = "invert", .label = L("Inverted"), .type = FieldType::Bool, .path = "@invert"},
        }}};
    paint.compare = {"quality", "hue", "saturation", "brightness"};
    kinds.push_back(paint);
}

static void add_crews(std::vector<EntityKind>& kinds) {
    auto group = list("shipgroup", L("Ship selection"), L("Ship selections"), "jobs", "Ship", "libraries/shipgroups.xml", "/groups/group");
    group.id_attribute = "name";
    group.name = "";
    group.sections = {{"ships", L("Ships"), "rows", {
        {.key = "ships", .label = L("Ships"), .type = FieldType::Rows, .path = "select",
         .columns = {{.key = "macro", .label = L("Ship"), .type = FieldType::Ref, .path = "@macro", .ref = "ship", .ref_by = "component/@ref"},
                     {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "@weight", .help = L("How often this one is drawn, compared to the others."), .min = 0, .share = true}}},
    }}};
    kinds.push_back(group);

    auto people = list("people", L("Crew template"), L("Crew templates"), "jobs", "People", "libraries/people.xml", "/peopledefinitions/people");
    people.name = "";
    people.sections = {
        {"general", L("General"), "", {
            {.key = "fill_min", .label = L("Filled, at least"), .type = FieldType::Number, .path = "fillpercent/@min", .unit = "%", .min = 0, .max = 100},
            {.key = "fill_max", .label = L("Filled, at most"), .type = FieldType::Number, .path = "fillpercent/@max", .unit = "%", .min = 0, .max = 100},
            {.key = "fill", .label = L("Filled exactly"), .type = FieldType::Number, .path = "fillpercent/@exact", .unit = "%", .min = 0, .max = 100},
        }},
        {"persons", L("Who is aboard"), "rows", {
            {.key = "persons", .label = L("Who is aboard"), .type = FieldType::Rows, .path = "person",
             .columns = {{.key = "role", .label = L("Role"), .type = FieldType::Ref, .path = "@role", .ref = "role"},
                         {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "@weight", .help = L("How often this one is drawn, compared to the others."), .min = 0, .share = true},
                         {.key = "faction", .label = L("Faction"), .type = FieldType::Ref, .path = "select/@faction", .ref = "faction"},
                         {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "select/@tags", .bracketed = true}}},
        }}};
    kinds.push_back(people);

    const auto job = [&](const char* id, const char* label, const char* plural, const char* file, const char* rows) {
        auto k = list(id, label, plural, "basics", "People", file, rows);
        k.description = "@description";
        k.sections = {
            {"general", L("General"), "", {
                {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                {.key = "femalename", .label = L("Name for a woman"), .type = FieldType::Name, .path = "@femalename"},
                {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            }},
            {"skills", L("Which skills count"), "rows", {
                {.key = "skills", .label = L("Which skills count"), .type = FieldType::Rows, .path = "skills/skill",
                 .columns = {{.key = "ref", .label = L("Skill"), .type = FieldType::Choice, .path = "@ref", .choices = skills()},
                             {.key = "relevance", .label = L("Share"), .type = FieldType::Integer, .path = "@relevance", .unit = "%", .min = 0, .max = 100}}},
            }}};
        kinds.push_back(k);
    };
    job("role", L("Crew role"), L("Crew roles"), "libraries/roles.xml", "/roles/role");
    job("post", L("Post"), L("Posts"), "libraries/posts.xml", "/posts/post");
}

void add_masterdata_kinds(std::vector<EntityKind>& kinds) {
    add_colours(kinds);
    add_loot(kinds);
    add_unlocks(kinds);
    add_modifications(kinds);
    add_crews(kinds);
}

}  // namespace x4
