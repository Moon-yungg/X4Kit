// The game's basic lists: colours, loot, discounts, modifications, ship groups, crews, posts. Each stands in the area of
// its topic.
#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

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

// a share the game counts from 0 to 1, or a change from -1 (nothing left of it) up
static Field percent(Field f, double min, double max = std::numeric_limits<double>::infinity()) {
    f.min = min, f.max = max;
    f.percent = true;
    f.bar = std::isfinite(max);
    return f;
}

static std::vector<FieldChoice> skills() {
    return {{"piloting", L("Piloting")}, {"management", L("Management")}, {"engineering", L("Engineering")}, {"boarding", L("Boarding")}, {"morale", L("Morale")}};
}

static void add_colours(std::vector<EntityKind>& kinds) {
    auto colour = list("colour", L("Colour"), L("Colours"), "interface", "Color", "libraries/colors.xml", "/colormap/colors/color");
    colour.name = "";
    colour.icon_of = colour_text;
    colour.sections = {{"general", L("General"), "colour", {
        {.key = "r", .label = L("Red"), .type = FieldType::Integer, .path = "@r", .min = 0, .max = 255},
        {.key = "g", .label = L("Green"), .type = FieldType::Integer, .path = "@g", .min = 0, .max = 255},
        {.key = "b", .label = L("Blue"), .type = FieldType::Integer, .path = "@b", .min = 0, .max = 255},
        {.key = "a", .label = L("Opacity"), .type = FieldType::Integer, .path = "@a", .help = L("0 is invisible, 255 is solid."), .fallback = "255", .min = 0, .max = 255, .bar = true},
        {.key = "glow", .label = L("Glow"), .type = FieldType::Number, .path = "@glow", .help = L("How much it shines, from 0 to 100 %."), .fallback = "0", .min = 0, .max = 1, .percent = true, .bar = true},
    }}};
    colour.compare = {"r", "g", "b", "a", "glow"};
    kinds.push_back(colour);
}

static void add_loot(std::vector<EntityKind>& kinds) {
    // what floats in space: boxes, crystals, the pieces an asteroid breaks into
    auto box = list("container", L("Container"), L("Container"), "", "Boxes", "index/macros.xml", "/index/entry");
    box.lookup = true;
    box.id_attribute = "name";
    box.name = "";
    box.accept = [](const pugi::xml_node& e) {
        const std::string_view n = e.attribute("name").value();
        return (n.starts_with("sm_gen_") && !n.starts_with("sm_gen_lock_")) || n.starts_with("collectable_") || (n.starts_with("env_ast_") && n.ends_with("_frac_macro"));
    };
    box.classes = {"collectablewares", "collectableammo", "collectabledata", "collectableshieldrestore", "collectableblueprints", "lockbox", "asteroid"};
    box.name_macro = [](const pugi::xml_node& e, const auto&) { return std::string(e.attribute("name").value()); };
    kinds.push_back(box);

    auto drops = list("droplist", L("Loot"), L("Loot lists"), "economy", "Boxes", "libraries/drops.xml", "/droplists/droplist");
    drops.name = "";
    drops.sections = {{"drops", L("What can be left behind"), "rows", {
        {.key = "drops", .label = L("What can be left behind"), .type = FieldType::Rows, .path = "drop", .repeats = true,  // (three crystals, each with a chance of its own)
         .columns = {{.key = "macro", .label = L("Container"), .type = FieldType::Ref, .path = "@macro", .ref = "container"},
                     {.key = "basket", .label = L("Contents"), .type = FieldType::Ref, .path = "collectable/wares/@ref", .ref = "lootbasket", .optional = true},
                     {.key = "ware", .label = L("Ware inside"), .type = FieldType::Ref, .path = "collectable/wares/ware/@ware", .ref = "item", .help = L("One ware instead of drawn contents."), .optional = true},
                     {.key = "ware_min", .label = L("Pieces, at least"), .type = FieldType::Integer, .path = "collectable/wares/ware/@min", .min = 0},
                     {.key = "ware_max", .label = L("Pieces, at most"), .type = FieldType::Integer, .path = "collectable/wares/ware/@max", .min = 1},
                     {.key = "ware_amount", .label = L("Pieces, exactly"), .type = FieldType::Integer, .path = "collectable/wares/ware/@amount", .min = 1},
                     {.key = "ammo", .label = L("Ammunition"), .type = FieldType::Ref, .path = "collectable/ammo/@macro", .ref = "supply", .ref_by = "component/@ref", .help = L("Missiles or mines instead of wares."), .optional = true},
                     {.key = "chance", .label = L("Chance"), .type = FieldType::Number, .path = "@chance", .unit = "%", .fallback = "100", .min = 0, .max = 100},
                     {.key = "min", .label = L("At least"), .type = FieldType::Integer, .path = "@min", .fallback = "1", .min = 0},
                     {.key = "max", .label = L("At most"), .type = FieldType::Integer, .path = "@max", .min = 1}}},
    }}};
    kinds.push_back(drops);

    auto basket = list("lootbasket", L("Loot contents"), L("Loot contents"), "economy", "Project", "libraries/drops.xml", "/droplists/wares");
    basket.name = "";
    basket.sections = {{"wares", L("Wares"), "rows", {
        {.key = "wares", .label = L("Wares"), .type = FieldType::Rows, .path = "select",
         .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "ware/@ware", .ref = "item"},
                     {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "@weight", .help = L("How often this one is drawn, compared to the others."), .min = 0, .share = true},
                     {.key = "min", .label = L("At least"), .type = FieldType::Integer, .path = "ware/@min", .min = 0},
                     {.key = "max", .label = L("At most"), .type = FieldType::Integer, .path = "ware/@max", .min = 1}}},
    }}};
    kinds.push_back(basket);
}

static void add_unlocks(std::vector<EntityKind>& kinds) {
    const auto unlock = [&](const char* id, const char* label, const char* plural, const char* rows, const char* wares, const char* least, const char* most, double limit) {
        auto k = list(id, label, plural, "economy", "Money", "libraries/unlocks.xml", rows);
        k.sections = {
            {"general", L("General"), "", {
                {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                {.key = "wares", .label = L("Wares"), .type = FieldType::Tags, .path = wares, .ref = "ware", .help = L("Empty: for every ware.")},
                {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "conditions/@weight", .help = L("How often this one is drawn, compared to the others."), .fallback = "1", .min = 1},
            }},
            {"amount", label, "", {
                {.key = "amount_min", .label = least, .type = FieldType::Number, .path = "actions/amount/@min", .unit = "%", .min = 0, .max = limit},
                {.key = "amount_max", .label = most, .type = FieldType::Number, .path = "actions/amount/@max", .unit = "%", .min = 0, .max = limit},
                {.key = "duration_min", .label = L("Lasts at least"), .path = "actions/duration/@min", .help = L("With its unit: 24h, 30min.")},
                {.key = "duration_max", .label = L("Lasts at most"), .path = "actions/duration/@max", .help = L("With its unit: 24h, 30min.")},
            }},
            {"finding", L("Finding it by scanning"), "", {
                {.key = "distance", .label = L("Distance"), .path = "conditions/distance/@exact", .help = L("With its unit: 600m.")},
                {.key = "view_angle", .label = L("Within the view"), .type = FieldType::Integer, .path = "conditions/viewangle/@max", .unit = L("°"),
                 .help = L("How far from the middle of the view the source may be while scanning."), .fallback = "180", .min = 1, .max = 180, .bar = true},
                {.key = "recheck_min", .label = L("There again after, at least"), .path = "rechecktime/@min", .help = L("Time until the same station can offer it again, with its unit: 24h, 30min.")},
                {.key = "recheck_max", .label = L("There again after, at most"), .path = "rechecktime/@max", .help = L("Time until the same station can offer it again, with its unit: 24h, 30min.")},
                {.key = "scanner_min", .label = L("Scanner level, at least"), .type = FieldType::Integer, .path = "conditions/scannerlevel/@min", .min = 0},
                {.key = "scanner_max", .label = L("Scanner level, at most"), .type = FieldType::Integer, .path = "conditions/scannerlevel/@max", .min = 0},
            }}};
        k.compare = {"weight", "amount_min", "amount_max"};
        kinds.push_back(k);
    };
    unlock("discount", L("Discount"), L("Discounts"), "/unlocks/discount", "conditions/wares/@sells", L("Discount, at least"), L("Discount, at most"), 100);
    unlock("commission", L("Commission"), L("Commissions"), "/unlocks/commission", "conditions/wares/@buys", L("Commission, at least"), L("Commission, at most"), std::numeric_limits<double>::infinity());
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
        number("min", L("Effect, at least"), "@min", L("A factor: 1.2 is 20 % more, 0.8 is 20 % less. For capacities a number of pieces, for “Harder to see on radar” a number below 0.")),
        number("max", L("Effect, at most"), "@max", L("A factor: 1.2 is 20 % more, 0.8 is 20 % less. For capacities a number of pieces, for “Harder to see on radar” a number below 0.")),
        {.key = "bonus_chance", .label = L("Chance of extra effects"), .type = FieldType::Number, .path = "bonus/@chance", .help = L("100 % is always."), .min = 0, .max = 1, .percent = true, .bar = true},
        {.key = "bonus_max", .label = L("Extra effects, at most"), .type = FieldType::Integer, .path = "bonus/@max", .min = 0},
    }}, {"bonus", L("Extra effects"), "rows", {
        {.key = "bonus", .label = L("Extra effects"), .type = FieldType::Rows, .path = "bonus/*",
         .help = L("From these the game draws when a piece is modified. Without any here, the chance above does nothing."),
         .columns = {{.key = "effect", .label = L("Effect"), .type = FieldType::Choice, .path = "name()", .help = L("The game takes only effects that suit what is modified: a weapon, an engine, a shield or a ship."),
                      .choices = {{"damage", L("Damage"), "Weapons"}, {"cooling", L("Cooling"), "Weapons"}, {"reload", L("Rate of fire"), "Weapons"}, {"speed", L("Speed of the shots"), "Weapons"}, {"lifetime", L("Lifetime of the shots"), "Weapons"}, {"chargetime", L("Charge time"), "Weapons"}, {"mining", L("Mining"), "Weapons"}, {"rotationspeed", L("Turn rate"), "Weapons"}, {"sticktime", L("Time a mine sticks"), "Weapons"}, {"beamlength", L("Length of the beam"), "Weapons"}, {"surfaceelement", L("Damage to equipment"), "Weapons"}, {"forwardthrust", L("Forward thrust"), "Engines"}, {"strafethrust", L("Sideways thrust"), "Engines"}, {"rotationthrust", L("Turning thrust"), "Engines"}, {"strafeacc", L("Sideways acceleration"), "Engines"}, {"boostacc", L("Boost acceleration"), "Engines"}, {"boostduration", L("Boost duration"), "Engines"}, {"boostthrust", L("Boost thrust"), "Engines"}, {"travelattacktime", L("Travel drive: time to full speed"), "Engines"}, {"travelchargetime", L("Travel drive: charge time"), "Engines"}, {"travelstartthrust", L("Travel drive: thrust at the start"), "Engines"}, {"travelthrust", L("Travel drive: thrust"), "Engines"}, {"capacity", L("Capacity"), "Shields"}, {"rechargerate", L("Recharge rate"), "Shields"}, {"rechargedelay", L("Recharge delay"), "Shields"}, {"maxhull", L("Hull"), "Ships"}, {"drag", L("Drag"), "Ships"}, {"mass", L("Mass"), "Ships"}, {"radarrange", L("Radar range"), "Ships"}, {"radarcloak", L("Harder to see on radar"), "Ships"}, {"countermeasurecapacity", L("Countermeasure storage"), "Ships"}, {"deployablecapacity", L("Deployable storage"), "Ships"}, {"missilecapacity", L("Missile storage"), "Ships"}, {"unitcapacity", L("Drone storage"), "Ships"}}},
                     number("min", L("At least"), "@min", L("A factor: 1.2 is 20 % more, 0.8 is 20 % less. For capacities a number of pieces, for “Harder to see on radar” a number below 0.")),
                     number("max", L("At most"), "@max", L("A factor: 1.2 is 20 % more, 0.8 is 20 % less. For capacities a number of pieces, for “Harder to see on radar” a number below 0.")),
                     {.key = "weight", .label = L("Weight"), .type = FieldType::Number, .path = "@weight", .help = L("How often this one is drawn, compared to the others."), .fallback = "1", .min = 0, .share = true}}},
    }}};
    mod.compare = {"quality", "min", "max", "bonus_max"};
    kinds.push_back(mod);

    auto paint = list("paint", L("Paint"), L("Paints"), "ships", "Paint", "libraries/paintmods.xml", "/paintmods/paint");
    paint.id_attribute = "ware";
    paint.name = "";
    paint.name_text = [](const pugi::xml_node& m, const auto& name) { return name("item", m.attribute("ware").value()); };
    const auto change = [](const char* key, const char* label, const char* path, double max = std::numeric_limits<double>::infinity()) {
        auto f = percent(number(key, label, path), -1, max);
        f.fallback = "0";
        return f;
    };
    // (what the program takes for a pattern's missing values: ff00ff, scale 5, strength 1, sharpness 100)
    paint.sections = {
        {"general", L("Colour"), "", {
            {.key = "quality", .label = L("Quality"), .type = FieldType::Choice, .path = "@quality", .choices = qualities},
            {.key = "hue", .label = L("Hue"), .type = FieldType::Number, .path = "@hue", .unit = L("°"), .fallback = "0", .min = 0, .max = 360, .bar = true},
            change("saturation", L("Saturation"), "@saturation"), change("brightness", L("Brightness"), "@brightness"),
            change("metal", L("Metallic"), "@metal", 1), change("smooth", L("Smoothness"), "@smooth", 1),
            change("dirt", L("Dirt"), "@dirt", 1), change("extradirt", L("Extra dirt"), "@extradirt", 1),
        }},
        {"pattern", L("Pattern"), "paintpattern", {
            {.key = "pattern", .label = L("Picture"), .path = "@pattern", .help = L("Laid over the painted places of the hull in the colour below.")},
            {.key = "red", .label = L("Red"), .type = FieldType::Integer, .path = "@red", .fallback = "255", .min = 0, .max = 255},
            {.key = "green", .label = L("Green"), .type = FieldType::Integer, .path = "@green", .fallback = "0", .min = 0, .max = 255},
            {.key = "blue", .label = L("Blue"), .type = FieldType::Integer, .path = "@blue", .fallback = "255", .min = 0, .max = 255},
            {.key = "scale", .label = L("Scale"), .type = FieldType::Number, .path = "@scale", .unit = L("m"), .fallback = "5", .min = 0},
            {.key = "strength", .label = L("Strength"), .type = FieldType::Number, .path = "@strength", .fallback = "1", .min = 0, .max = 1, .percent = true, .bar = true},
            {.key = "sharpness", .label = L("Sharpness"), .type = FieldType::Number, .path = "@sharpness", .fallback = "100", .min = 0},
            {.key = "invert", .label = L("Inverted"), .type = FieldType::Bool, .path = "@invert"},
        }}};
    paint.compare = {"quality", "hue", "saturation", "brightness"};
    kinds.push_back(paint);
}

// the encyclopedia's timeline
static void add_history(std::vector<EntityKind>& kinds) {
    auto event = list("history", L("Event in history"), L("History"), "gamestarts", "History", "libraries/timeline.xml", "/timeline/entry");
    event.sections = {{"general", L("General"), "", {
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
        {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
        {.key = "date", .label = L("Year"), .type = FieldType::Number, .path = "@date", .help = L("By this the events are sorted. 763.1 comes after 763.0, both are the year 763."), .ungrouped = true},
        {.key = "group", .label = L("Era"), .type = FieldType::Integer, .path = "@group", .help = L("Events with the same number stand together."), .min = 0},
        {.key = "voice", .label = L("Voice"), .type = FieldType::Ref, .path = "@voice", .ref = "voicesequence", .optional = true},
        {.key = "video", .label = L("Film"), .type = FieldType::Ref, .path = "@video", .ref = "film", .optional = true},
    }}};
    event.compare = {"date", "group"};
    kinds.push_back(event);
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
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "fill_min", .label = L("Filled, at least"), .type = FieldType::Number, .path = "fillpercent/@min", .unit = "%", .min = 0, .max = 100, .bar = true},
            {.key = "fill_max", .label = L("Filled, at most"), .type = FieldType::Number, .path = "fillpercent/@max", .unit = "%", .min = 0, .max = 100, .bar = true},
            {.key = "fill", .label = L("Filled exactly"), .type = FieldType::Number, .path = "fillpercent/@exact", .unit = "%", .min = 0, .max = 100, .bar = true},
        }},
        {"persons", L("Who is aboard"), "rows", {
            {.key = "persons", .label = L("Who is aboard"), .type = FieldType::Rows, .path = "person",
             .columns = {{.key = "role", .label = L("Role"), .type = FieldType::Ref, .path = "@role", .ref = "role"},
                         {.key = "weight", .label = L("Weight"), .type = FieldType::Integer, .path = "@weight", .help = L("How often this one is drawn, compared to the others."), .min = 0, .share = true},
                         {.key = "faction", .label = L("Faction"), .type = FieldType::Ref, .path = "select/@faction", .ref = "faction", .optional = true},
                         {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "select/@tags",
                          .choices = words({"service", "marine", "passenger", "prisoner", "rookie", "regular", "veteran", "elite"}), .bracketed = true}}},
        }}};
    kinds.push_back(people);

    const auto job = [&](const char* id, const char* label, const char* plural, const char* file, const char* rows) {
        auto k = list(id, label, plural, "characters", "People", file, rows);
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
        if (std::string_view(id) == "role")
            k.sections.push_back({"tiers", L("Names by skill"), "rows", {
                {.key = "tiers", .label = L("Names by skill"), .type = FieldType::Rows, .path = "tiers/tier",
                 .help = L("What people in this role are called once they are skilled enough."),
                 .columns = {{.key = "level", .label = L("From skill"), .type = FieldType::Integer, .path = "@level", .unit = L("%"), .help = L("From which skill on, in percent, the name counts."), .min = 0, .max = 100},
                             {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"}}},
            }});
        kinds.push_back(k);
    };
    job("role", L("Crew role"), L("Crew roles"), "libraries/roles.xml", "/roles/role");
    job("post", L("Post"), L("Posts"), "libraries/posts.xml", "/posts/post");
}

// The rooms behind the doors of stations and ships are put there while the game runs: a script asks for a kind of room by tag
// and race (rooms.xml), and one of its group (roomgroups.xml) is drawn.
static void add_rooms(std::vector<EntityKind>& kinds) {
    auto room = list("room", L("Kind of room"), L("Kinds of rooms"), "stations", "Building", "libraries/rooms.xml", "/rooms/room");
    room.name = "";
    room.group = "@group";  // (shown below the selection it is drawn from)
    room.under = "roomgroup";
    room.sections = {{"general", L("General"), "", {
        {.key = "group", .label = L("Drawn from"), .type = FieldType::Ref, .path = "@group", .ref = "roomgroup", .help = L("The selection one room is drawn from when a script asks for this kind.")},
        {.key = "race", .label = L("Races"), .type = FieldType::Tags, .path = "category/@race", .ref = "race", .help = L("On whose stations and ships it is found."), .bracketed = true},
        {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "category/@tags", .help = L("What scripts ask for: room or corridor, and what it is used for, such as bar, office or crewquarters."),
         .choices = words({"room", "corridor", "bar", "casino", "crewquarters", "embassy", "factionrep", "generatorroom", "infrastructure", "intelligenceoffice", "livingroom", "office",
                           "playeroffice", "prison", "security", "serverroom", "serviceroom", "shady", "throneroom", "trafficcontrol", "warroom"}), .bracketed = true},
    }}};
    room.compare = {"group"};
    kinds.push_back(room);

    auto group = list("roomgroup", L("Room selection"), L("Room selections"), "stations", "Boxes", "libraries/roomgroups.xml", "/groups/group");
    group.id_attribute = "name";
    group.name = "";
    group.sections = {{"rooms", L("Rooms"), "rows", {
        {.key = "rooms", .label = L("Rooms"), .type = FieldType::Rows, .path = "select", .help = L("One of these is drawn, each as likely as the others."),
         .columns = {{.key = "macro", .label = L("Room"), .type = FieldType::Ref, .path = "@macro", .ref = "roommodel", .help = L("The room or corridor itself. \"Look at cockpits and rooms\" shows what it looks like.")}}},
    }}};
    kinds.push_back(group);
}

void add_masterdata_kinds(std::vector<EntityKind>& kinds) {
    add_colours(kinds);
    add_loot(kinds);
    add_unlocks(kinds);
    add_modifications(kinds);
    add_history(kinds);
    add_crews(kinds);
    add_rooms(kinds);
}

}  // namespace x4
