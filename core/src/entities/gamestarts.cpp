// Game starts (libraries/gamestarts.xml) and the named loadouts they and the missions equip ships with
// (libraries/loadouts.xml)
#include <algorithm>
#include <string>
#include <string_view>

#include "entities.h"
#include "x4/station.h"

namespace x4 {

namespace {

bool has_tag(const pugi::xml_node& ware, std::initializer_list<std::string_view> any) {
    std::string_view list = ware.attribute("tags").value();
    for (std::size_t i = 0; i < list.size();) {
        const auto end = std::min(list.find(' ', i), list.size());
        if (std::find(any.begin(), any.end(), list.substr(i, end - i)) != any.end()) return true;
        i = end + 1;
    }
    return false;
}

// where a ware's entry names its macro: loadouts and starts write the macro, not the ware
constexpr const char* kByMacro = "component/@ref";

// the game's picture of a ware, by the rules the menus use: its own, a module's or an equipment macro's
std::string ware_icon(const pugi::xml_node& w) {
    if (std::string own = w.child("icon").attribute("active").value(); !own.empty()) return own;
    const std::string macro = w.child("component").attribute("ref").value();
    if (macro.empty()) return {};
    return (has_tag(w, {"module"}) ? "module_" : "upgrade_") + macro;
}

// wares of one sort, only to be picked and named
EntityKind some_wares(const char* id, const char* label, const char* plural, const char* glyph,
                      std::function<bool(const pugi::xml_node&)> accept) {
    EntityKind k;
    k.id = id;
    k.label = label;
    k.plural = plural;
    k.glyph = glyph;
    k.lookup = true;
    k.file = "libraries/wares.xml";
    k.rows = "/wares/ware";
    k.macro_ref = kByMacro;
    k.icon_of = ware_icon;
    k.accept = std::move(accept);
    return k;
}

Field ware_ref(const char* key, const char* label, const char* kind, const char* path = "@ware") {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = path, .ref = kind};
}

Field macro_ref(const char* key, const char* label, const char* kind, const char* path = "@macro") {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = path, .ref = kind, .ref_by = kByMacro};
}

Field amount(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Integer, .path = path, .min = 0};
}

// What a loadout holds, in a start's ship and in loadouts.xml alike (the page copies one into the other by these keys).
// Slots are named by their connection ("../con_engine_01"); a large ship's turrets and their shields by slot group.
std::vector<Field> loadout_fields(const std::string& at) {
    auto slots = [&](const char* key, const char* label, const char* element, const char* kind) {
        return Field{.key = key, .label = label, .type = FieldType::Rows, .path = at + "macros/" + element,
                     .columns = {{.key = "slot", .label = L("Slot"), .path = "@path"}, macro_ref("macro", L("Equipment"), kind)}};
    };
    auto groups = [&](const char* key, const char* label, const char* element, const char* kind) {
        return Field{.key = key, .label = label, .type = FieldType::Rows, .path = at + "groups/" + element,
                     .columns = {{.key = "group", .label = L("Slot group"), .path = "@group"}, macro_ref("macro", L("Equipment"), kind),
                                 amount("exact", L("Amount"), "@exact")}};
    };
    auto load = [&](const char* key, const char* label, const char* element, const char* kind) {
        return Field{.key = key, .label = label, .type = FieldType::Rows, .path = at + "ammunition/" + element,
                     .columns = {macro_ref("macro", L("Ware"), kind), amount("exact", L("Amount"), "@exact")}};
    };
    std::vector<Field> fields = {
        slots("engines", L("Engines"), "engine", "engine"),
        slots("weapons", L("Weapons"), "weapon", "weapon"),
        slots("turrets", L("Turrets"), "turret", "weapon"),
        slots("shields", L("Shield generators"), "shield", "shield"),
        groups("turret_groups", L("Turret groups"), "turrets", "weapon"),
        groups("shield_groups", L("Shield groups"), "shields", "shield"),
        macro_ref("thruster", L("Thrusters"), "engine", (at + "virtualmacros/thruster/@macro").c_str()),
        {.key = "software", .label = L("Software"), .type = FieldType::Rows, .path = at + "software/software",
         .columns = {ware_ref("ware", L("Software"), "software")}},
        load("supplies", L("Ammunition and deployables"), "ammunition", "supply"),
        load("drones", L("Drones"), "unit", "drone"),
        amount("crew_service", L("Service crew"), (at + "crew/crew[@role='service']/@exact").c_str()),
        amount("crew_marines", L("Marines"), (at + "crew/crew[@role='marine']/@exact").c_str()),
    };
    // another ship comes with other equipment; what else is aboard may stay
    for (auto& f : fields)
        if (f.key != "software" && f.key != "supplies") f.goes_with = "ship";
    return fields;
}

const std::vector<std::string> kLoadoutOrder = {"macros", "groups", "ammunition", "software", "values", "virtualmacros", "crew"};

Field world_switch(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Bool, .path = path, .help = help, .fallback = "true"};
}

Field quota(const char* key, const char* label, const char* path, const char* help) {
    return {.key = key, .label = label, .type = FieldType::Rows, .path = path, .help = help, .repeats = true,  // (a faction once for each tag)
            .columns = {ware_ref("faction", L("Faction"), "faction", "@faction"),
                        {.key = "tag", .label = L("Tag"), .path = "@tag", .help = L("Only entries with this tag. Empty: all of the faction.")},
                        {.key = "factor", .label = L("Factor"), .type = FieldType::Number, .path = "@factor",
                         .help = L("200 % is twice as many, 50 % half as many, 0 % none."), .fallback = "1", .min = 0, .percent = true}}};
}

Field station_is(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Bool, .path = path, .goes_with = "aboard"};
}

Field crew_fill(const char* path) {
    return {.key = "crew_fill", .label = L("Crew quarters filled"), .type = FieldType::Integer, .path = path, .unit = L("%"),
            .help = L("How much of the ship's room for crew the template fills."), .min = 0, .max = 100, .bar = true};
}

Field coordinate(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .unit = L("m")};
}

Field angle(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .unit = L("°")};
}

// a ship or station the player owns besides the one they begin in: where it is
std::vector<Field> property_place() {
    return {{.key = "sector", .label = L("Sector"), .type = FieldType::Ref, .path = "location/@sector", .ref = "sector", .optional = true},
            coordinate("x", L("East"), "location/position/@x"),
            coordinate("y", L("Height"), "location/position/@y"),
            coordinate("z", L("North"), "location/position/@z"),
            angle("yaw", L("Heading"), "location/rotation/@yaw")};
}

Field modification(const char* key, const char* label, const char* path, const char* kind) {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = path, .ref = kind, .optional = true};
}

// what a ship or a station of the start has in its storage
Field cargo(const char* path) {
    return {.key = "cargo", .label = L("Cargo"), .type = FieldType::Rows, .path = path, .help = L("What it has in its storage from the start."),
            .columns = {ware_ref("ware", L("Ware"), "ware"), {.key = "amount", .label = L("Amount"), .type = FieldType::Integer, .path = "@amount", .fallback = "1", .min = 0}}};
}

// who flies a ship of the start, the player's own or a further one, or runs a station: the same element everywhere (gamestartperson)
std::vector<Field> pilot_fields(const std::string& at, bool manager = false) {
    auto skill = [&](const char* key, const char* label, const char* type) {
        return Field{.key = key, .label = label, .type = FieldType::Integer, .path = at + "skills/skill[@type='" + type + "']/@value",
                     .help = L("From 0 to 15; three make a star."), .fallback = "0", .min = 0, .max = 15, .bar = true};
    };
    return {{.key = manager ? "manager_race" : "pilot_race", .label = manager ? L("Race of the manager") : L("Race of the pilot"), .type = FieldType::Ref, .path = at + "@race",
             .ref = "race", .help = manager ? "" : L("Who flies the ship when the player does not."), .optional = true},
            {.key = manager ? "manager_name" : "pilot_name", .label = manager ? L("Name of the manager") : L("Name of the pilot"), .type = FieldType::Name, .path = at + "@name",
             .optional = true},
            skill("skill_piloting", L("Piloting"), "piloting"),
            skill("skill_morale", L("Morale"), "morale"),
            skill("skill_management", L("Management"), "management"),
            skill("skill_engineering", L("Engineering"), "engineering"),
            skill("skill_boarding", L("Boarding"), "boarding")};
}

// A budget of the custom editor: what the player did in earlier games fills it. The one for money counts in credits (customgame.lua)
Section budget(const char* id, const char* label, const std::string& path, bool money = false) {
    const char* unit = money ? L("Cr") : "";
    return {id, label, "startbudget", {{.key = id, .label = label, .type = FieldType::Rows, .path = path,
        .help = L("What the player did in earlier games fills the budget: points for each time, at most the limit. With a value, only once."),
        .columns = {{.key = "ref", .label = L("What counts"), .path = "@ref"},
                    {.key = "score", .label = money ? L("Money") : L("Points"), .type = FieldType::Number, .path = "@score", .unit = unit, .fallback = "1"},
                    {.key = "limit", .label = L("Limit"), .type = FieldType::Number, .path = "@limit", .unit = unit},
                    {.key = "value", .label = L("Value"), .type = FieldType::Integer, .path = "@value"}}}}};
}

Section ware_list(const char* id, const char* label, const char* path, const char* kind, const char* help) {
    return {id, label, "warechips", {{.key = id, .label = label, .type = FieldType::Rows, .path = path, .help = help,
                                      .columns = {ware_ref("ware", L("Ware"), kind)}}}};
}

void add_references(std::vector<EntityKind>& kinds) {
    kinds.push_back(some_wares("blueprint", L("Blueprint"), L("Blueprints"), "Build", [](const pugi::xml_node& w) {
        return has_tag(w, {"module", "paintmod", "clothingmod", "equipment", "ship"}) && !has_tag(w, {"noblueprint", "noplayerblueprint"});
    }));
    kinds.push_back(some_wares("software", L("Software"), L("Software"), "Code", [](const pugi::xml_node& w) {
        return (std::string_view(w.attribute("id").value()).starts_with("software_") || has_tag(w, {"software"}) || ware_is(w, {"software"}) || std::string_view(w.attribute("group").value()) == "software") && !ware_is(w, {"inventory"});
    }));
    kinds.push_back(some_wares("supply", L("Ammunition or deployable"), L("Ammunition and deployables"), "Boxes", [](const pugi::xml_node& w) {
        return has_tag(w, {"missile", "countermeasure", "satellite", "lasertower", "mine", "navbeacon", "resourceprobe"});
    }));
    kinds.push_back(some_wares("drone", L("Drone"), L("Drones"), "Ship", [](const pugi::xml_node& w) { return has_tag(w, {"drone"}); }));

    kinds.push_back(some_wares("paintmod", L("Paint"), L("Paints"), "Edit", [](const pugi::xml_node& w) { return has_tag(w, {"paintmod"}); }));
    kinds.push_back(some_wares("clothing", L("Clothing"), L("Clothing"), "People", [](const pugi::xml_node& w) { return has_tag(w, {"clothingmod"}); }));
    static constexpr std::string_view kModified[] = {"ship", "engine", "shield", "weapon"};
    auto mod = [&](const char* id, const char* label, const char* plural, const std::string& of) {
        auto k = some_wares(id, label, plural, "Options", [of](const pugi::xml_node& w) { return std::string_view(w.attribute("id").value()).starts_with("mod_" + of + "_"); });
        // a mod's name says nothing of what it is for, equipmentmods.xml does; one that is not there (yet) is offered for everything
        k.named = {{"libraries/equipmentmods.xml", "/equipmentmods/" + of + "/*/@ware", "/equipmentmods/*/*/@ware"}};
        k.of_mod = [](const pugi::xml_node& w) {
            const std::string_view id = w.attribute("id").value();
            return has_tag(w, {"equipmentmod"}) && std::none_of(std::begin(kModified), std::end(kModified), [&](auto s) { return id.starts_with("mod_" + std::string(s) + "_"); });
        };
        kinds.push_back(std::move(k));
    };
    mod("shipmod", L("Hull modification"), L("Hull modifications"), "ship");
    mod("enginemod", L("Engine modification"), L("Engine modifications"), "engine");
    mod("shieldmod", L("Shield modification"), L("Shield modifications"), "shield");
    mod("weaponmod", L("Weapon modification"), L("Weapon modifications"), "weapon");

    // stations a ship can be docked at when the game begins: those of god.xml that are there in every new game
    EntityKind dock;
    dock.id = "dockstation";
    dock.label = L("Station");
    dock.plural = L("Stations");
    dock.glyph = "Factory";
    dock.lookup = true;
    dock.file = "libraries/god.xml";
    dock.rows = "/god/stations/station";
    dock.name = "";
    dock.group = "location/@macro";
    dock.accept = [](const pugi::xml_node& s) {
        const std::string_view owner = s.attribute("owner").value(), active = s.attribute("startactive").value();
        if (owner == "xenon" || owner == "khaak" || active == "false" || active == "0" || !*s.child("location").attribute("macro").value()) return false;
        for (auto q : s.child("quotas").children("quota"))
            if (q.attribute("gamestart")) return false;
        return true;
    };
    dock.sections = {{"general", L("General"), "", {
        {.key = "location_macro", .label = L("Sector"), .type = FieldType::Ref, .path = "location/@macro", .ref = "sector", .readonly = true},
        {.key = "owner", .label = L("Owner"), .type = FieldType::Ref, .path = "@owner", .ref = "faction", .readonly = true},
    }}};
    kinds.push_back(dock);

    EntityKind plan;
    plan.id = "stationplan";
    plan.label = L("Station plan");
    plan.plural = L("Station plans");
    plan.area = "stations";
    plan.glyph = "Factory";
    plan.file = "libraries/constructionplans.xml";
    plan.rows = "/plans/plan";
    plan.description = "@description";
    plan.blank = "arg_tradestation";
    plan.blank_without = {"@description", "entry"};
    plan.order = {{"entry", {"predecessor", "offset", "upgrades", "ammunition"}}, {"offset", {"position", "rotation", "quaternion"}}, {"groups", {"shields", "turrets"}}};
    auto place = [](const char* key, const char* label, const char* path, const char* unit) {
        return Field{.key = key, .label = label, .type = FieldType::Number, .path = path, .unit = unit};
    };
    auto equipped = [](const char* key, const char* label, const char* path, const char* kind) {
        return Field{.key = key, .label = label, .type = FieldType::Rows, .path = path,
                     .columns = {{.key = "group", .label = L("Group"), .type = FieldType::Text, .path = "@group"}, macro_ref("macro", label, kind),
                                 {.key = "exact", .label = L("Amount"), .type = FieldType::Integer, .path = "@exact", .min = 0}}};
    };
    plan.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description", .optional = true},
        }},
        {"modules", L("Modules"), "station", {
            {.key = "modules", .label = L("Modules"), .type = FieldType::Rows, .path = "entry", .settle = settle_plan,
             .columns = {
                 {.key = "index", .label = L("Number"), .type = FieldType::Integer, .path = "@index"},
                 {.key = "macro", .label = L("Module"), .type = FieldType::Ref, .path = "@macro", .ref = "module", .ref_by = "component/@ref"},
                 {.key = "connection", .label = L("Docks with"), .type = FieldType::Text, .path = "@connection"},
                 {.key = "to", .label = L("Docks at module"), .type = FieldType::Integer, .path = "predecessor/@index"},
                 {.key = "to_connection", .label = L("At its point"), .type = FieldType::Text, .path = "predecessor/@connection"},
                 place("x", L("To the right"), "offset/position/@x", L("m")),
                 place("y", L("Height"), "offset/position/@y", L("m")),
                 place("z", L("To the front"), "offset/position/@z", L("m")),
                 place("yaw", L("Turn (left/right)"), "offset/rotation/@yaw", L("°")),
                 place("pitch", L("Tilt (up/down)"), "offset/rotation/@pitch", L("°")),
                 place("roll", L("Roll (own axis)"), "offset/rotation/@roll", L("°")),
                 {.key = "turned", .label = L("Turned by"), .type = FieldType::Text, .path = "offset/angles()"},
                 equipped("turrets", L("Turrets"), "upgrades/groups/turrets", "weapon"),
                 equipped("shields", L("Shields"), "upgrades/groups/shields", "shield"),
             }},
        }},
    };
    kinds.push_back(plan);

    EntityKind character;
    character.id = "playercharacter";
    character.label = L("Player character");
    character.plural = L("Player characters");
    character.glyph = "People";
    character.lookup = true;
    character.file = "libraries/character_macros.xml";
    character.rows = "/macros/macro";
    character.id_attribute = "name";
    character.name = "properties/identification/@name";
    character.icon = "properties/identification/@image";
    character.group = "properties/identification/@race";
    character.accept = [](const pugi::xml_node& m) { return std::string_view(m.attribute("class").value()) == "player"; };
    character.sections = {{"general", L("General"), "", {
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "properties/identification/@name", .readonly = true},
        {.key = "race", .label = L("Race"), .type = FieldType::Ref, .path = "properties/identification/@race", .ref = "race", .readonly = true},
        {.key = "female", .label = L("Female"), .type = FieldType::Bool, .path = "properties/identification/@female", .readonly = true},
    }}};
    kinds.push_back(character);

    EntityKind group;
    group.id = "startgroup";
    group.label = L("Group in the menu");
    group.plural = L("Groups in the menu");
    group.glyph = "Group";
    group.lookup = true;
    group.file = "libraries/gamestarts.xml";
    group.rows = "/gamestarts/groups/group";
    group.id_attribute = "group";
    group.accept = [](const pugi::xml_node& g) { return *g.attribute("name").value() != 0; };
    kinds.push_back(group);

    EntityKind picture;
    picture.id = "startpicture";
    picture.label = L("Picture");
    picture.plural = L("Pictures");
    picture.glyph = "Image";
    picture.lookup = true;
    picture.file = "libraries/icons.xml";
    picture.rows = "/icons/icon";
    picture.id_attribute = "name";
    picture.icon = "@name";
    picture.accept = [](const pugi::xml_node& i) { return std::string_view(i.attribute("name").value()).starts_with("gamestart_"); };
    picture.named = {{"libraries/gamestarts.xml", "//gamestart/@image"}};
    kinds.push_back(picture);
}

}  // namespace

void add_gamestart_kinds(std::vector<EntityKind>& kinds) {
    EntityKind start;
    start.id = "gamestart";
    start.label = L("Game start");
    start.plural = L("Game starts");
    start.area = "gamestarts";
    start.glyph = "Play";
    start.file = "libraries/gamestarts.xml";
    start.rows = "/gamestarts/gamestart";
    start.lower_macros = true;
    start.icon = "@image";
    // (the stations the game builds for one start only: the trader's factory, the scientist's headquarters)
    start.companions = {{"libraries/god.xml", "//quota", "gamestart"}};
    // The template of the game's own editor for starts: a ship with its equipment, a pilot, money, a sector, the common knowledge, and no script
    // that names it. Without what makes it the editor's, it is an ordinary start of the group it shares the menu with
    start.blank = "custom_creative";
    start.blank_without = {"@tags", "@description", "budget", "custom", "player/knownspace"};
    start.join_scripts = join_start_scripts;
    start.leave_scripts = leave_start_scripts;
    start.group = "@group";
    // (a start without a player only advertises an extension that is missing)
    start.accept = [](const pugi::xml_node& s) { return static_cast<bool>(s.child("player")); };
    start.order = {
        {"gamestart", {"extension", "info", "unlock", "cutscene", "intro", "type", "loadingscreen", "location", "player", "universe",
                       "options", "budget", "custom", "scenario"}},
        {"location", {"position", "rotation", "player", "interior"}},
        {"loadingscreen", {"text", "info"}},
        {"player", {"ship", "inventory", "blueprints", "build", "research", "encyclopedia", "timeline", "knownfactions", "knownspace",
                    "knownobjects", "featureunlocks", "property", "theme", "modification"}},
        {"ship", {"location", "loadout", "modification", "cargo", "pilot", "people"}},
        {"station", {"location", "construction", "cargo", "manager"}},
        {"property", {"station", "object", "ship"}},
        {"modification", {"equipment"}},
        {"equipment", {"weapon", "shield", "engine", "ship", "mods"}},
        {"pilot", {"page", "skills", "modification"}},
        {"loadout", kLoadoutOrder},
        {"universe", {"highways", "regions", "hiddenobjects", "jobs", "god", "masstraffic", "factions", "accesslicences", "stories"}},
    };
    std::vector<Field> station = {  // which station, by every means the file has
        {.key = "at_station", .label = L("Kind of station"), .path = "location/@station", .goes_with = "aboard"},
        {.key = "at_stationgodentry", .label = L("Station"), .type = FieldType::Ref, .path = "location/@stationgodentry", .ref = "dockstation", .goes_with = "aboard", .optional = true},
        {.key = "at_room", .label = L("Room"), .path = "location/@room", .goes_with = "aboard"},
        {.key = "at_faction", .label = L("Station of"), .type = FieldType::Ref, .path = "location/@faction", .ref = "faction", .goes_with = "aboard", .optional = true},
        station_is("at_docked", L("Docked"), "location/@docked"),
        station_is("at_wharf", L("Wharf"), "location/@wharf"),
        station_is("at_shipyard", L("Shipyard"), "location/@shipyard"),
        station_is("at_equipmentdock", L("Equipment dock"), "location/@equipmentdock"),
        station_is("at_tradestation", L("Trading station"), "location/@tradestation"),
        station_is("at_defencestation", L("Defence station"), "location/@defencestation"),
    };
    Section ship{"ship", L("Ship"), "startship", {
        macro_ref("ship", L("Ship"), "ship", "player/ship/@macro"),
        {.key = "ship_name", .label = L("Name of the ship"), .type = FieldType::Name, .path = "player/ship/@name", .optional = true, .spoken = true},
        {.key = "loadout", .label = L("Loadout"), .type = FieldType::Ref, .path = "player/ship/loadout/@ref", .ref = "loadout", .goes_with = "ship"},
    }};
    for (auto& f : loadout_fields("player/ship/loadout/")) ship.fields.push_back(std::move(f));
    ship.fields.push_back({.key = "people", .label = L("Crew template"), .type = FieldType::Ref, .path = "player/ship/people/@people", .ref = "people",
                           .help = L("Who the crew is made of: their people, trade and experience. With it, the numbers of the crew above do not count."), .optional = true});
    ship.fields.push_back(crew_fill("player/ship/people/@fillpercent"));
    ship.fields.push_back(cargo("player/ship/cargo/ware"));
    Field ships{.key = "property_ships", .label = L("Further ships"), .type = FieldType::Rows, .path = "player/property/ship",
                .help = L("Ships the player owns from the start."),
                .columns = {{.key = "id", .label = L("Id"), .path = "@id"}, macro_ref("ship", L("Ship"), "ship"),
                            {.key = "ship_name", .label = L("Name of the ship"), .type = FieldType::Name, .path = "@name", .spoken = true},
                            {.key = "count", .label = L("Number"), .type = FieldType::Integer, .path = "@count", .fallback = "1", .min = 0}}};
    for (auto& f : property_place()) ships.columns.push_back(std::move(f));
    ships.columns.push_back({.key = "commander", .label = L("Follows"), .path = "@commander",
                             .help = L("The ship it is a subordinate of from the start. Empty: it is on its own.")});
    ships.columns.push_back({.key = "docked_at", .label = L("Docked at"), .path = "location/@dockedat",
                             .help = L("Which of the player's stations or ships it begins docked at. Empty: it is in space.")});
    ships.columns.push_back({.key = "loadout", .label = L("Loadout"), .type = FieldType::Ref, .path = "loadout/@ref", .ref = "loadout"});
    for (auto& f : loadout_fields("loadout/")) ships.columns.push_back(std::move(f));
    ships.columns.push_back({.key = "people", .label = L("Crew template"), .type = FieldType::Ref, .path = "people/@people", .ref = "people", .optional = true});
    ships.columns.push_back(crew_fill("people/@fillpercent"));
    for (auto& f : pilot_fields("pilot/")) ships.columns.push_back(std::move(f));
    ships.columns.push_back(cargo("cargo/ware"));
    Field stations{.key = "property_stations", .label = L("Own stations"), .type = FieldType::Rows, .path = "player/property/station",
                   .help = L("Stations the player owns from the start, built by one of the game's plans."),
                   .columns = {{.key = "id", .label = L("Id"), .path = "@id"},
                               {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name", .spoken = true},
                               {.key = "macro", .label = L("Kind of station"), .path = "@macro"},
                               {.key = "plan", .label = L("Station plan"), .type = FieldType::Ref, .path = "construction/@ref", .ref = "stationplan"}}};
    for (auto& f : property_place()) stations.columns.push_back(std::move(f));
    for (auto& f : pilot_fields("manager/", true)) stations.columns.push_back(std::move(f));
    stations.columns.push_back(cargo("cargo/ware"));
    start.sections = {
        {"general", L("In the New Game menu"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
            ware_ref("group", L("Group"), "startgroup", "@group"),
            ware_ref("image", L("Picture"), "startpicture", "@image"),
            {.key = "type_name", .label = L("Kind of start"), .type = FieldType::Name, .path = "type/@name"},
            {.key = "type_description", .label = L("Kind of start, explained"), .type = FieldType::Name, .path = "type/@description"},
            {.key = "recommendation", .label = L("Recommendation"), .type = FieldType::Integer, .path = "type/@recommendation",
             .help = L("The two starts with the highest number are marked as recommended for new players. 0 or less: never."), .fallback = "0"},
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags",
             .help = L("What sort of start it is. nosave: the player cannot save. Others the game knows: tutorial, customeditor, budget, stationdesigner, mapeditor, timelineshub, usetimelinesplayercharacter."),
             .choices = {{"nosave", "nosave"}, {"tutorial", "tutorial"}, {"customeditor", "customeditor"}, {"budget", "budget"}, {"stationdesigner", "stationdesigner"}, {"mapeditor", "mapeditor"}, {"timelineshub", "timelineshub"}, {"usetimelinesplayercharacter", "usetimelinesplayercharacter"}}},
            {.key = "debug", .label = L("Only for testing"), .type = FieldType::Bool, .path = "@debug",
             .help = L("A test start for developers."), .fallback = "false"},
        }},
        {"story", L("Date and film"), "", {
            {.key = "startyear", .label = L("Year"), .type = FieldType::Integer, .path = "info/@startyear", .help = L("When the start takes place, in our calendar. The game's menus show it minus 2170."), .ungrouped = true},
            {.key = "startmonth", .label = L("Month"), .type = FieldType::Integer, .path = "info/@startmonth", .min = 1, .max = 12},
            {.key = "startday", .label = L("Day"), .type = FieldType::Integer, .path = "info/@startday", .min = 1, .max = 31},
            {.key = "cutscene", .label = L("Film in the menu"), .type = FieldType::Ref, .path = "cutscene/@ref", .ref = "film", .optional = true},
            {.key = "cutscene_voice", .label = L("Voice in the menu"), .type = FieldType::Ref, .path = "cutscene/@voice", .ref = "voicesequence", .optional = true},
            {.key = "intro", .label = L("Camera flight at the beginning"), .type = FieldType::Choice, .path = "intro/@ref",
             .help = L("Not a video: the camera flies through the menu's scene before the game begins. Only when it is started from the main menu."),
             .choices = {{"", L("none")}, {"gamestart1", L("Camera flight 1")}, {"gamestart3", L("Camera flight 3")}, {"gamestart4", L("Camera flight 4")}, {"gamestart5", L("Camera flight 5")}}},
            {.key = "intro_voice", .label = L("Voice at the beginning"), .type = FieldType::Ref, .path = "intro/@voice", .ref = "voicesequence", .optional = true},
            {.key = "intro_length", .label = L("Length of the camera flight"), .type = FieldType::Number, .path = "intro/@length", .unit = L("s"),
             .help = L("How long the camera flies before the game begins. Empty: 30 seconds."), .fallback = "30", .min = 0},
            {.key = "intro_fadeout", .label = L("Fade after the camera flight"), .type = FieldType::Number, .path = "intro/@fadeout", .unit = L("s"),
             .help = L("How long the picture takes to go dark after the camera flight. Empty: 2 seconds."), .fallback = "2", .min = 0},
        }},
        {"loading", L("Loading screen"), "lines", {
            {.key = "loading_texts", .label = L("Titles"), .type = FieldType::Rows, .path = "loadingscreen/text", .help = L("Shown while this start loads. The game's own name the place and who one is."),
             .columns = {{.key = "text", .label = L("Text"), .type = FieldType::Name, .path = "@text"}}},
            {.key = "loading_info", .label = L("Small lines"), .type = FieldType::Rows, .path = "loadingscreen/info", .help = L("Shown while this start loads. The game's own are technical messages of a ship's computer."),
             .columns = {{.key = "text", .label = L("Text"), .type = FieldType::Name, .path = "@text"}}},
        }},
        {"player", L("Player"), "startplayer", {
            ware_ref("character", L("Character"), "playercharacter", "player/@macro"),
            {.key = "player_name", .label = L("Name of the player"), .type = FieldType::Name, .path = "player/@name", .optional = true},
            {.key = "female", .label = L("Female"), .type = FieldType::Bool, .path = "player/@female",
             .help = L("Has to match the character; it is set along with it."), .fallback = "false"},
            {.key = "money", .label = L("Money"), .type = FieldType::Integer, .path = "player/@money", .unit = L("Cr"), .min = 0},
            modification("clothing", L("Clothing of the player"), "player/modification/@clothing", "clothing"),
            {.key = "paint_theme", .label = L("Paint theme"), .type = FieldType::Ref, .path = "player/theme/@paint", .ref = "painttheme", .help = L("The paint of everything the player owns."), .optional = true},
        }},
        {"facts", L("Facts in the menu"), "startfacts", {
            {.key = "facts", .label = L("Facts in the menu"), .type = FieldType::Rows, .path = "info/item",
             .help = L("Only text for the player: it does not follow the ship, money or place chosen below."),
             .columns = {{.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                         {.key = "value", .label = L("Text"), .type = FieldType::Name, .path = "@value"}}},
        }},
        {"location", L("Where it begins"), "startplace", {
            // (a zone wins over the sector in the file; as a sector it reads as the one it lies in)
            {.key = "sector", .label = L("Sector"), .type = FieldType::Ref, .path = "location/@sector", .ref = "sector"},
            {.key = "zone", .label = L("Zone"), .type = FieldType::Ref, .path = "location/@zone", .ref = "sector", .goes_with = "sector"},
            coordinate("x", L("East"), "location/position/@x"),
            coordinate("y", L("Height"), "location/position/@y"),
            coordinate("z", L("North"), "location/position/@z"),
            angle("yaw", L("Heading"), "location/rotation/@yaw"),
            angle("pitch", L("Pitch"), "location/rotation/@pitch"),
            angle("roll", L("Roll"), "location/rotation/@roll"),
            {.key = "galaxy", .label = L("Galaxy"), .path = "location/@galaxy", .readonly = true},
            // a start that has its player away from the ship, aboard a station: only to be ended as a whole
            {.key = "aboard", .label = L("Begins aboard a station"), .type = FieldType::Rows, .path = "location/player",
             .columns = {{.key = "disembarked", .label = L("Left the ship"), .type = FieldType::Bool, .path = "@disembarked"}}},
            {.key = "interior", .label = L("Added room"), .type = FieldType::Rows, .path = "location/interior", .goes_with = "aboard",
             .columns = {{.key = "room", .label = L("Room"), .path = "@room"}}},
        }},
        ship,
        {"modifications", L("Modifications"), "startmods", {
            modification("paint", L("Paint of the ship"), "player/ship/modification/@paint", "paintmod"),
            modification("mod_ship", L("Hull modification"), "player/ship/modification/equipment/ship/@ware", "shipmod"),
            modification("mod_engine", L("Engine modification"), "player/ship/modification/equipment/engine/@ware", "enginemod"),
            modification("mod_shield", L("Shield modification"), "player/ship/modification/equipment/shield/@ware", "shieldmod"),
            modification("mod_weapon", L("Weapon modification"), "player/ship/modification/equipment/weapon/@ware", "weaponmod"),
        }},
        {"pilot", L("Pilot of the ship"), "startmods", pilot_fields("player/ship/pilot/")},
        {"property_ships", L("Further ships"), "startships", {ships}},
        {"property_stations", L("Own stations"), "startstations", {stations}},
        {"inventory", L("Inventory"), "warechips", {
            {.key = "inventory", .label = L("Inventory"), .type = FieldType::Rows, .path = "player/inventory/ware",
             .columns = {ware_ref("ware", L("Ware"), "item"), {.key = "amount", .label = L("Amount"), .type = FieldType::Integer, .path = "@amount", .fallback = "1", .min = 0}}},
        }},
        ware_list("blueprints", L("Blueprints"), "player/blueprints/ware", "blueprint", L("What the player can build from the start.")),
        ware_list("research", L("Finished research"), "player/research/ware", "research", ""),
        {"knownspace", L("Known sectors"), "warechips", {
            {.key = "knownspace", .label = L("Known sectors"), .type = FieldType::Rows, .path = "player/knownspace/space",
             .help = L("Sectors the player's map shows from the start, besides what the game's scripts uncover."),
             .columns = {ware_ref("sector", L("Sector"), "sector", "@sector")}},
        }},
        {"knownfactions", L("Known factions"), "warechips", {
            {.key = "knownfactions", .label = L("Known factions"), .type = FieldType::Rows, .path = "player/knownfactions/faction",
             .help = L("Factions the player knows from the start."),
             .columns = {ware_ref("faction", L("Faction"), "faction", "@faction")}},
        }},
        {"timeline", L("Known history"), "warechips", {
            {.key = "timeline", .label = L("Known history"), .type = FieldType::Rows, .path = "player/timeline/entry",
             .help = L("Events the encyclopedia's timeline shows from the start."), .columns = {ware_ref("event", L("Event"), "history", "@ref")}},
        }},
        {"encyclopedia", L("Known wares"), "warechips", {
            {.key = "encyclopedia", .label = L("Known wares"), .type = FieldType::Rows, .path = "player/encyclopedia/entry[@type='warebasket']",
             .help = L("Lists of wares the encyclopedia knows from the start."), .columns = {ware_ref("basket", L("Wares"), "basket", "@ref")}},
        }},
        {"relations", L("Relations"), "startrelations", {
            {.key = "relations", .label = L("Relations"), .type = FieldType::Rows, .path = "universe/factions/relations/relation",
             .help = L("Only what differs from the factions' own relations."),
             .columns = {ware_ref("faction", L("Faction"), "faction", "@faction"), ware_ref("otherfaction", L("Other faction"), "faction", "@otherfaction"),
                         {.key = "relation", .label = L("Relation"), .type = FieldType::Number, .path = "@relation", .min = -1, .max = 1, .standing = true}}},
        }},
        {"universe", L("Universe"), "", {
            {.key = "seed", .label = L("Fixed seed"), .path = "universe/@seed", .help = L("A number or any word: the same seed gives the same universe each time. Empty: a new one for every game.")},
            world_switch("jobs", L("NPC ships"), "universe/jobs/@enabled", L("Off: the game creates no ships of its own.")),
            world_switch("god", L("NPC stations"), "universe/god/@enabled", L("Off: the game places no stations of its own.")),
            world_switch("masstraffic", L("Mass traffic"), "universe/masstraffic/@enabled", L("The small civilian ships around stations.")),
            world_switch("highways_ring", L("Ring highways"), "universe/highways/@ring", L("The highways that lead round through several sectors. Off: they are not there in this start.")),
            world_switch("highways_linear", L("Other highways"), "universe/highways/@linear", L("All highways that are not part of a ring. Off: they are not there in this start.")),
            world_switch("ventures", L("Ventures"), "universe/@ventures"),
            world_switch("visitors", L("Visitors of other players"), "universe/@visitors"),
            world_switch("onlineinventory", L("Online inventory"), "universe/@onlineinventory"),
        }},
        {"unlock", L("Locked until"), "startunlock", {
            {.key = "unlock", .label = L("Locked until"), .type = FieldType::Rows, .path = "unlock/userdata",
             .help = L("What the player must have reached before the start can be chosen. Without entries it is open to all."),
             .columns = {{.key = "ref", .label = L("Achievement"), .path = "@ref"},
                         {.key = "comparison", .label = L("Comparison"), .type = FieldType::Choice, .path = "@comparison",
                          .help = L("How the noted number must stand to the value. Exactly: once the player goes past it, the start is locked again."), .fallback = "0",
                          .choices = {{"1", L("At least")}, {"0", L("Exactly")}, {"-1", L("At most")}}},
                         {.key = "value", .label = L("Value"), .type = FieldType::Integer, .path = "@value", .fallback = "1"},
                         {.key = "text", .label = L("Text"), .type = FieldType::Name, .path = "@text", .help = L("What the menu says is missing while the start is locked.")}}},
        }},
        {"quota_jobs", L("Number of NPC ships"), "startquotas", {quota("quota_jobs", L("Number of NPC ships"), "universe/jobs/quotas/quota",
            L("Changes how many ships of its own the game keeps for a faction in this start. Without entries: as always."))}},
        {"quota_god", L("Number of NPC stations"), "startquotas", {quota("quota_god", L("Number of NPC stations"), "universe/god/quotas/quota",
            L("Changes how many stations the game places for a faction in this start. Without entries: as always."))}},
    };
    start.sections.push_back(budget("budget_money", L("Budget: money"), "budget/money/states/state", true));
    start.sections.push_back(budget("budget_known", L("Budget: knowledge"), "budget/known/states/state"));
    start.sections.push_back(budget("budget_people", L("Budget: people"), "budget/people/states/state"));
    start.sections.push_back(budget("budget_relations", L("Budget: relations"), "budget/relations/states/state"));
    start.sections.push_back({"custom", L("What the player may set"), "startbudget", {
        {.key = "custom", .label = L("What the player may set"), .type = FieldType::Rows, .path = "custom/item",
         .help = L("What the game's editor for own starts lets the player change."),
         .columns = {{.key = "value", .label = L("Setting"), .type = FieldType::Choice, .path = "@value",
                      .choices = {{"seed", L("Seed of the universe")},
                                  {"sector", L("Sector")},
                                  {"offset", L("Position in the sector")},
                                  {"player", L("Character")},
                                  {"playername", L("Name of the player")},
                                  {"playerfemale", L("Gender")},
                                  {"playermoney", L("Money")},
                                  {"playerresearch", L("Research")},
                                  {"playerknownfactions", L("Known factions")},
                                  {"playerknownspace", L("Known sectors")},
                                  {"playerknownobjects", L("Known objects")},
                                  {"playerinventory", L("Inventory")},
                                  {"playerblueprints", L("Blueprints")},
                                  {"playerbuildmethod", L("Building method")},
                                  {"playerpainttheme", L("Paint theme")},
                                  {"playerclothingtheme", L("Clothing theme")},
                                  {"playerproperty", L("Property")},
                                  {"ship", L("Ship")},
                                  {"shipname", L("Name of the ship")},
                                  {"shiploadout", L("Equipment")},
                                  {"shippeople", L("Crew")},
                                  {"shippeoplefillpercent", L("Size of the crew")},
                                  {"universefactionrelations", L("Relations")},
                                  {"universestorystates", L("Story progress")},
                                  {"universeringhighways", L("Ring highways")},
                                  {"universelinearhighways", L("Other highways")}}},
                     {.key = "state", .label = L("Allowed"), .type = FieldType::Choice, .path = "@state",
                      .choices = {{"standard", L("Freely")}, {"budgeted", L("Within the budget")}, {"modified", L("Freely, as a modified game")}}}}},
    }});
    for (auto& s : start.sections)
        if (s.id == "location") s.fields.insert(s.fields.end(), station.begin(), station.end());
    start.compare = {"group", "character", "money"};
    kinds.push_back(start);

    EntityKind loadout;
    loadout.id = "loadout";
    loadout.label = L("Loadout");
    loadout.plural = L("Loadouts");
    loadout.area = "ships";
    loadout.glyph = "Options";
    loadout.file = "libraries/loadouts.xml";
    loadout.rows = "/loadouts/loadout";
    loadout.name = "";  // (seven have a @name nobody sees)
    loadout.group = "@macro";
    loadout.order = {{"loadout", kLoadoutOrder}};
    Section equipment{"ship", L("Ship"), "startship", {macro_ref("ship", L("Ship"), "ship", "@macro")}};
    for (auto& f : loadout_fields("")) equipment.fields.push_back(std::move(f));
    loadout.sections = {equipment};
    kinds.push_back(loadout);

    add_references(kinds);
}

}  // namespace x4
