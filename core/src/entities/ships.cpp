// Ships and their equipment: a ware (price, recipe, who sells it) plus its macro file (what it can do)
#include <sstream>
#include <string_view>

#include "../shell.h"
#include "entities.h"
#include "x4/entity.h"
#include "x4/error.h"

namespace x4 {

namespace {

const char* size_group(const pugi::xml_node& w);

EntityKind ware_with_macro(const char* id, const char* label, const char* plural, const char* glyph) {
    EntityKind k;
    k.id = id;
    k.label = label;
    k.plural = plural;
    k.area = "ships";
    k.glyph = glyph;
    k.file = "libraries/wares.xml";
    k.rows = "/wares/ware";
    k.description = "@description";
    k.icon = "properties/identification/@icon";
    k.icon_part = 1;
    k.macro_ref = "component/@ref";
    k.group_of = size_group;
    return k;
}

Section general(std::vector<Field> more = {}) {
    Section s{"general", L("General"), "", {
        {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
        {.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "@description"},
    }};
    for (auto& f : more) s.fields.push_back(std::move(f));
    return s;
}

// a number of the macro
Field stat(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Number, .path = std::string("properties/") + path, .part = 1,
            .unit = unit, .help = help, .min = 0};
}

// `usual`: what the game takes when the value is not there. From the readers in X4.exe 9.00 (`5268f0` hull, `54ffd0` engine, `5112c0` ship,
// `790ce0` shield, `81e3f0` weapon, `d4a470` projectile, scripts/re/exe/README.md) and libraries/defaults.xml, which goes before them
Field or_else(Field f, const char* usual) {
    f.fallback = usual;
    return f;
}

// what the macro multiplies something by, around 1
Field factor(const char* key, const char* label, const char* path, const char* help = "") {
    auto f = or_else(stat(key, label, path, "", help), "1");
    f.percent = true;
    return f;
}

// a part of a whole, 0 to 1
Field part_of(const char* key, const char* label, const char* path, const char* help = "") {
    auto f = stat(key, label, path, "", help);
    f.max = 1;
    f.percent = f.bar = true;
    return f;
}

// "ship_arg_s_fighter_01_a", "weapon_gen_m_laser_01_mk1": the size is the third word of the id; mods also write it
// second ("shield_s_gnkastro", "shield_l_station_gen" in the Star Wars mod). Else the store asks the macro.
const char* size_group(const pugi::xml_node& w) {
    std::vector<std::string_view> words;
    std::string_view id = w.attribute("id").value();
    for (std::size_t at; (at = id.find('_')) != std::string_view::npos; id.remove_prefix(at + 1)) words.push_back(id.substr(0, at));
    words.push_back(id);
    auto label = [](std::string_view size) -> const char* {
        if (size == "xs") return L("Very small (XS)");
        if (size == "s") return L("Small (S)");
        if (size == "m") return L("Medium (M)");
        if (size == "l") return L("Large (L)");
        if (size == "xl" || size == "xxl") return L("Very large (XL)");
        return nullptr;
    };
    if (words.size() > 3)
        if (auto s = label(words[2])) return s;
    if (words.size() > 2)
        if (auto s = label(words[1])) return s;
    return L("Other");
}

// a number of the projectile a gun fires: a file of its own, which several guns may share
Field shot(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    auto f = stat(key, label, path, unit, help);
    f.part = 3;
    return f;
}

Field whole(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    auto f = stat(key, label, path, unit, help);
    f.type = FieldType::Integer;
    return f;
}

// (the game reads these as whole numbers: "1.5" would count as not there)
Field whole_shot(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    auto f = whole(key, label, path, unit, help);
    f.part = 3;
    return f;
}

Field shot_yes(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Bool, .path = std::string("properties/") + path, .part = 3, .help = help, .fallback = "false"};
}

Field shot_look(const char* key, const char* label, const char* path) {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = path, .part = 3, .ref = "shoteffect", .help = L("Only how it looks; the damage stays the same."), .optional = true};
}

// how far a gun goes to each side of straight ahead, and up and down: in the component, so for every weapon with that model
Field limit(const char* key, const char* label, const char* type, const char* end) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = std::string("//restriction[@type='") + type + "']/limits/" + end + "/@value", .part = 2,
            .unit = L("°"), .min = -180, .max = 180};
}

// whether it has a part that turns that way at all
Field turning(const char* key, const char* label, const char* type) {
    return {.key = key, .label = label, .path = std::string("//restriction[@type='") + type + "']/@type", .part = 2, .readonly = true};
}

// the places of a ship where equipment hangs
bool is_mount(const pugi::xml_node& c) {
    std::istringstream list(c.attribute("tags").value());
    bool found = false;
    for (std::string w; list >> w;) {
        if (w == "part") return false;  // geometry. ("component" marks an equipment's own side; the Star Wars mod writes it on its ships' places too)
        found |= w == "turret" || w == "weapon" || w == "engine" || w == "shield";
    }
    return found;
}

Field mount_place(const char* axis, const char* label) {
    return {.key = axis, .label = label, .type = FieldType::Number, .path = std::string("offset/position/@") + axis, .unit = L("m")};
}

Field spoken(Field f) {
    f.spoken = true;
    return f;
}

Field macro_name(const char* key, const char* label, const char* attribute, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Name, .path = std::string("properties/identification/@") + attribute, .part = 1, .help = help};
}

Field tags() {
    return {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags",
            .help = L("What it counts as and who may have it, e.g. noplayerblueprint: the player gets no blueprint.")};
}

Field licence(std::initializer_list<const char*> first) {
    return {.key = "licence", .label = L("Licence"), .type = FieldType::Choice, .path = "restriction/@licence",
            .help = L("The licence the player needs to buy it."), .choices = licences(first), .found_in = kLicencesIn};
}

// (transport and volume stay out: every ship and every piece of equipment has the same, and `transport` is what makes a
// ware a ship)
std::vector<Field> equipment_fields() {
    return {
        macro_name("shortname", L("Short name"), "shortname", L("Shown where there is little room.")),
        {.key = "maker", .label = L("Built by"), .type = FieldType::Ref, .path = "properties/identification/@makerrace", .part = 1, .ref = "race", .optional = true},
        whole("mk", L("Mark (Mk)"), "identification/@mk"),
        licence({"generaluseequipment", "militaryequipment", "capitalequipment"}),
        tags(),
        {.key = "threshold", .label = L("Use threshold"), .type = FieldType::Number, .path = "use/@threshold",
         .help = L("Ships and stations the game equips itself get it only from this quality of equipment on. 0 %: always possible."),
         .min = 0, .max = 1, .percent = true, .bar = true},
        {.key = "use_factions", .label = L("Only used by"), .type = FieldType::Tags, .path = "use/@factions", .ref = "faction"},
        {.key = "use_purposes", .label = L("Only for ships with the main task"), .type = FieldType::Tags, .path = "use/@purposes",
         .help = L("When the game equips a ship itself: only one with this main task gets it, and before other equipment, e.g. mine or salvage. Empty: any.")},
    };
}

// the hull of equipment that can be shot off
void add_hull(Section& s) {
    s.fields.push_back(or_else(stat("hull", L("Hull"), "hull/@max", L("MJ")), "1000"));
    s.fields.push_back(or_else(part_of("hull_threshold", L("Fails below hull"), "hull/@threshold", L("The share of its hull below which it stops working until it is repaired. Empty: 25 %.")), "0.25"));
    s.fields.push_back({.key = "hull_integrated", .label = L("Part of the ship's hull"), .type = FieldType::Bool, .path = "properties/hull/@integrated", .part = 1,
                        .help = L("It cannot be destroyed on its own.")});
    s.fields.push_back({.key = "hull_hittable", .label = L("Can be hit"), .type = FieldType::Bool, .path = "properties/hull/@hittable", .part = 1,
                        .help = L("Off: hits on it count for the ship or station it sits on, so its own hull hardly matters."), .fallback = "true"});
}

}  // namespace

bool is_equipment(const pugi::xml_node& ware, std::string_view sort) {
    const std::string tags = " " + std::string(ware.attribute("tags").value()) + " ", one(sort);
    const auto begins = [&](std::string_view name) { return name.starts_with(one + "_"); };
    return begins(ware.attribute("id").value()) ||
           (ware.child("component") && (tags.find(" " + one + " ") != tags.npos || ware.attribute("group").value() == one + "s" || begins(ware.child("component").attribute("ref").value())));
}

bool holds_bridge(const pugi::xml_node& c) {
    const std::string_view macro = c.child("macro").attribute("ref").value(), at = c.attribute("ref").value(), cls = c.parent().parent().attribute("class").value();
    if (macro.starts_with("bridge_")) return true;
    return (cls == "ship_m" || cls == "ship_l" || cls == "ship_xl") && !macro.empty() && !macro.starts_with("cockpit_") && (at.find("cockpit") != at.npos || at.find("bridge") != at.npos);
}

// another bridge on the same place of the ship: its macro names the bridge's own connection beside it, which is
// "con_cockpit" for some and "con_cockpit_01" for others (docs/MODELS.md, "Bridges")
static void hang_bridge(pugi::xml_node ship, const std::string& bridge, const GameFs& game, const AssetIndex& index) {
    const std::string by = bridge_connection(game, index, bridge);
    if (by.empty()) throw Error("no bridge: " + bridge);
    set_path(ship, "connections/connection[macro='bridge_']/macro/@connection", by);
}

// Read in X4.exe 9.00 (docs/formats/docking.md): ships land on a pad of their size first and are moved on from there. At a
// capacity of 0 the game does not count at all: no limit
static Field hangar(const char* key, const char* label, const char* size) {
    return {.key = key, .label = label, .type = FieldType::Integer, .path = "properties/dock/@capacity", .part = 5, .hangar = size,
            .min = 0, .zero_no_limit = true, .if_there = true};
}

// The hold is a macro of its own that variants may share, so it goes the way of the hangars: docs/ENTITIES.md, "Hangars"
static Field hold(Field f) {
    f.part = 5, f.hangar = "cargo_hold", f.if_there = true;
    return f;
}

// A curve over the speed: 0 to 1 is the usual top speed, 1 to 2 boost, 2 to 3 travel (docs/formats/flight.md)
static Section curve(const char* key, const char* label, const char* path, const char* value, const char* help) {
    return {key, label, "rows", {
        {.key = key, .label = label, .type = FieldType::Rows, .path = path, .part = 1, .help = help,
         .settle = [](pugi::xml_node owner) {  // (a new point belongs between its neighbours)
             for (auto name : {"steeringcurve", "decelerationcurve", "strafecurve"}) {
                 auto c = owner.child("properties").child(name);
                 std::vector<pugi::xml_node> points;
                 for (auto p : c.children("point")) points.push_back(p);
                 const auto before = [](auto& a, auto& b) { return a.attribute("position").as_double() < b.attribute("position").as_double(); };
                 if (std::is_sorted(points.begin(), points.end(), before)) continue;
                 std::stable_sort(points.begin(), points.end(), before);
                 for (auto p : points) c.append_move(p);
             }
         },
         .columns = {{.key = "position", .label = L("Speed"), .type = FieldType::Number, .path = "@position", .min = 0, .max = 3},
                     {.key = "value", .label = value, .type = FieldType::Number, .path = "@value", .min = 0}}}}};
}

void add_ship_kinds(std::vector<EntityKind>& kinds) {
    auto ship = ware_with_macro("ship", L("Ship"), L("Ships"), "Ship");
    ship.accept = [](const pugi::xml_node& w) { return ware_is(w, {"ship"}); };
    ship.sections = {
        general({
            {.key = "maker", .label = L("Built by"), .type = FieldType::Ref, .path = "properties/identification/@makerrace", .part = 1, .ref = "race", .optional = true},
            {.key = "purpose", .label = L("Main task"), .type = FieldType::Choice, .path = "properties/purpose/@primary", .part = 1,
             .choices = {{"fight", L("Combat")}, {"trade", L("Trade")}, {"mine", L("Mining")}, {"build", L("Construction")},
                         {"auxiliary", L("Support")}, {"salvage", L("Salvage")}, {"dismantling", L("Dismantling")}, {"racing", L("Racing")}}},
            // (shiptypelookup of common.xsd without drones and other things that are no ware "ship"; the game calls both miners the same)
            {.key = "type", .label = L("Type"), .type = FieldType::Choice, .path = "properties/ship/@type", .part = 1,
             .choices = {{"scout", L("Scout ship")}, {"fighter", L("Fighter")}, {"heavyfighter", L("Heavy fighter")}, {"interceptor", L("Interceptor")},
                         {"courier", L("Courier")}, {"bomber", L("Bomber")}, {"frigate", L("Frigate")}, {"corvette", L("Corvette")}, {"gunboat", L("Gunboat")},
                         {"transporter", L("Transporter")}, {"miner", L("Miner")}, {"personnelcarrier", L("Personnel carrier")}, {"scavenger", L("Scavenger")},
                         {"tug", L("Tug")}, {"destroyer", L("Destroyer")}, {"freighter", L("Freighter")}, {"largeminer", L("Miner (L)")},
                         {"compactor", L("Compactor")}, {"miningrig", L("Mining rig")}, {"expeditionary", L("Expeditionary ship")}, {"explorer", L("Explorer")},
                         {"envoy", L("Envoy")}, {"carrier", L("Carrier")}, {"battleship", L("Battleship")}, {"resupplier", L("Auxiliary")}, {"builder", L("Builder")}}},
            {.key = "bridge", .label = L("Bridge"), .type = FieldType::Ref, .path = "connections/connection[macro='bridge_']/macro/@ref", .part = 1, .ref = "bridge",
             .help = L("The room the crew steers from. All bridges fit all large ships; one made for another hull may stand out of it or look into it."),
             .if_there = true, .with_value = hang_bridge},
            spoken(macro_name("basename", L("Model name"), "basename", L("The name without the variant. The ship's computer says it when such a ship is chosen."))),
            macro_name("variation", L("Variant"), "variation"),
            macro_name("shortvariation", L("Variant, short"), "shortvariation"),
            licence({"generaluseship", "militaryship", "capitalship"}),
            tags(),
        }),
        {"stats", L("Hull and crew"), "stats", {
            stat("hull", L("Hull"), "hull/@max", L("MJ"), L("Damage the ship takes before it is destroyed.")),
            whole("people", L("Crew capacity"), "people/@capacity"),
            {.key = "capture", .label = L("Can be boarded"), .type = FieldType::Bool, .path = "properties/capture/@allow", .part = 1, .fallback = "true"},
            // (whole numbers: the game takes 10 in place of "7000.5", docs/ENTITIES.md)
            hold({.key = "cargo", .label = L("Cargo capacity"), .type = FieldType::Integer, .path = "properties/cargo/@max", .unit = L("m³"), .min = 0, .max = 2147483647}),
            hold({.key = "cargo_tags", .label = L("Stores"), .type = FieldType::Tags, .path = "properties/cargo/@tags",
                  .choices = {{"container", L("Container")}, {"liquid", L("Liquid")}, {"solid", L("Solid")}, {"condensate", L("Condensate")}}}),
            whole("missiles", L("Missile storage"), "storage/@missile"),
            whole("units", L("Drone storage"), "storage/@unit"),
            hangar("hangar_s", L("Hangar: S ships"), "dock_s"),
            hangar("hangar_m", L("Hangar: M ships"), "dock_m"),
            whole("countermeasures", L("Countermeasure storage"), "storage/@countermeasure"),
            whole("deployables", L("Deployable storage"), "storage/@deployable"),
            stat("gas", L("Gas gathering rate"), "gatherrate/@gas"),
            whole("secrecy", L("Secrecy level"), "secrecy/@level"),
            or_else(whole("prestige", L("Prestige"), "ship/@prestige", "", L("Counts when the ship helps an agent with a diplomatic action.")), "0"),
            stat("explosion", L("Explosion damage"), "explosiondamage/@value", L("MJ"), L("Damage to its surroundings when it is destroyed.")),
            stat("explosion_shield", L("Explosion damage to shields"), "explosiondamage/@shield", L("MJ")),
            or_else(whole("explosion_disruption", L("Explosion: shield disruption"), "explosiondamage/@shielddisruption"), "0"),
            {.key = "travel_stability", .label = L("Travel drive stability"), .type = FieldType::Number, .path = "properties/traveldrivestability/@maxvalue", .part = 1,
             .help = L("How much damage the ship takes before its travel drive fails. 0: any hit stops it, -1: nothing does. Empty: as usual for ships of this size."), .min = -1},
            whole("boarding", L("Resistance to boarding"), "boarding/@resistance", "", L("The higher, the harder marines find it to take the ship.")),
            or_else(stat("radar", L("Radar range"), "radar/@range", L("m"), L("Empty: as usual for ships of this size.")), "40000"),
            factor("weapon_heat", L("Factor: heat of its weapons"), "modifiers/weapon/@heat", L("Below 100 % its weapons can fire longer before they overheat. Empty: 100 %.")),
            factor("shield_capacity", L("Factor: shield capacity"), "modifiers/shield/@capacity", L("Multiplies what its shield generators hold. Empty: 100 %.")),
            factor("shield_rate", L("Factor: shield recharge rate"), "modifiers/shield/@rechargerate", L("Multiplies how fast its shields recharge. Empty: 100 %.")),
            factor("shield_delay", L("Factor: shield recharge delay"), "modifiers/shield/@rechargedelay", L("Multiplies how long its shields wait after a hit before they recharge. Empty: 100 %.")),
            {.key = "region_immune", .label = L("Safe in hazardous regions"), .type = FieldType::Bool, .path = "properties/regiondamage/@immune", .part = 1,
             .help = L("Fields that harm other ships do it no damage."), .fallback = "false"},
            {.key = "thruster_size", .label = L("Thruster size"), .type = FieldType::Choice, .path = "properties/thruster/@tags", .part = 1,
             .help = L("Which thrusters fit."),
             .choices = {{"extrasmall", L("Very small (XS)")}, {"small", L("Small (S)")}, {"medium", L("Medium (M)")}, {"large", L("Large (L)")},
                         {"extralarge", L("Very large (XL)")}}},
        }},
        // (what it costs, who sells it and how it is made before how it flies)
        ware_price_section(),
        ware_owners_section(),
        ware_recipes_section(),
        {"flight", L("Flight"), "stats", {
            stat("mass", L("Mass"), "physics/@mass", L("t"), L("Heavier ships accelerate and turn more slowly.")),
            stat("drag_forward", L("Forward drag"), "physics/drag/@forward", "", L("Lower drag gives a higher top speed with the same engine.")),
            stat("drag_reverse", L("Reverse drag"), "physics/drag/@reverse"),
            stat("drag_horizontal", L("Sideways drag"), "physics/drag/@horizontal"),
            stat("drag_vertical", L("Vertical drag"), "physics/drag/@vertical"),
            stat("drag_pitch", L("Pitch drag"), "physics/drag/@pitch", "", L("Lower turn drag makes the ship more agile.")),
            stat("drag_yaw", L("Yaw drag"), "physics/drag/@yaw"),
            stat("drag_roll", L("Roll drag"), "physics/drag/@roll"),
            stat("inertia_pitch", L("Pitch inertia"), "physics/inertia/@pitch", "", L("Higher inertia makes the ship slower to start and stop turning.")),
            stat("inertia_yaw", L("Yaw inertia"), "physics/inertia/@yaw"),
            stat("inertia_roll", L("Roll inertia"), "physics/inertia/@roll"),
        }},
        // (jerk: 0 is the slowest a push can set in, 1 within 0.1 s, and more would be there before it began: docs/formats/flight.md)
        {"handling", L("Handling"), "stats", {
            factor("acc_forward", L("Forward acceleration factor"), "physics/accfactors/@forward"),
            factor("acc_reverse", L("Reverse acceleration factor"), "physics/accfactors/@reverse"),
            factor("acc_horizontal", L("Sideways acceleration factor"), "physics/accfactors/@horizontal"),
            factor("acc_vertical", L("Vertical acceleration factor"), "physics/accfactors/@vertical"),
            part_of("jerk_forward_accel", L("Jerk: speeding up"), "jerk/forward/@accel", L("How suddenly acceleration sets in; lower feels heavier.")),
            part_of("jerk_forward_decel", L("Jerk: slowing down"), "jerk/forward/@decel"),
            stat("jerk_forward_ratio", L("Jerk: forward ratio"), "jerk/forward/@ratio"),
            part_of("jerk_boost_accel", L("Jerk: boost"), "jerk/forward_boost/@accel"),
            stat("jerk_boost_ratio", L("Jerk: boost ratio"), "jerk/forward_boost/@ratio"),
            part_of("jerk_travel_accel", L("Jerk: travel drive, speeding up"), "jerk/forward_travel/@accel"),
            part_of("jerk_travel_decel", L("Jerk: travel drive, slowing down"), "jerk/forward_travel/@decel"),
            stat("jerk_travel_ratio", L("Jerk: travel drive ratio"), "jerk/forward_travel/@ratio"),
            part_of("jerk_strafe", L("Jerk: strafing"), "jerk/strafe/@value"),
            part_of("jerk_angular", L("Jerk: turning"), "jerk/angular/@value"),
        }},
        curve("steering", L("Turning at speed"), "properties/steeringcurve/point", L("Turn rate"),
              L("Speed 0 to 1 is up to the usual top speed, 1 to 2 with boost, 2 to 3 with the travel drive. Turn rate 1 is the full one, 0.2 a fifth; between two points it changes evenly.")),
        {"software", L("Software"), "rows", {
            {.key = "software", .label = L("Software"), .type = FieldType::Rows, .path = "properties/software/software", .part = 1,
             .help = L("What the ship can use at all, and what it always comes with."),
             .columns = {{.key = "ware", .label = L("Software"), .type = FieldType::Ref, .path = "@ware", .ref = "software"},
                         {.key = "compatible", .label = L("Fits"), .type = FieldType::Bool, .path = "@compatible"},
                         {.key = "default", .label = L("Always there"), .type = FieldType::Bool, .path = "@default"}}},
        }},
        {"mounts", L("Places for equipment"), "mounts", {
            {.key = "mounts", .label = L("Places for equipment"), .type = FieldType::Rows, .path = "connections/connection", .part = 2,
             .help = L("Each place's turn, pitch and roll in degrees, and new places. All variants of the ship with the same hull share them."),
             .fixed_rows = is_mount, .own_rows = "con_x4kit_", .can_go = true,
             .columns = {{.key = "name", .label = L("Place"), .path = "@name", .readonly = true},
                         {.key = "tags", .label = L("Tags"), .path = "@tags", .readonly = true},
                         {.key = "group", .label = L("Group"), .path = "@group", .readonly = true},
                         mount_place("x", L("To the right")), mount_place("y", L("Height")), mount_place("z", L("To the front")),
                         {.key = "turn", .label = L("Turn, pitch, roll"), .path = "offset/angles()", .unit = L("°"),
                          .help = L("Three numbers in degrees: sideways, up, about its own axis.")}}},
        }},
        {"pads", L("Landing pads"), "mounts", {
            {.key = "pads", .label = L("Landing pads"), .type = FieldType::Rows, .path = "pad", .part = 6,
             .help = L("Where ships land on this one: what lies there, its place, and turn, pitch and roll in degrees."),
             .fixed_rows = [](const pugi::xml_node& p) { return static_cast<bool>(p.attribute("name")); }, .own_rows = "con_x4kitpad_", .can_go = true,
             .columns = {{.key = "name", .label = L("Place"), .path = "@name", .readonly = true},
                         {.key = "macro", .label = L("Landing pad"), .path = "@macro", .readonly = true},
                         mount_place("x", L("To the right")), mount_place("y", L("Height")), mount_place("z", L("To the front")),
                         {.key = "turn", .label = L("Turn, pitch, roll"), .path = "offset/angles()", .unit = L("°"),
                          .help = L("Three numbers in degrees: sideways, up, about its own axis.")},
                         {.key = "line", .label = L("Approach point"), .path = "@line", .unit = L("m"),
                          .help = L("Three numbers, seen from the pad: to the right, up, to the front. Ships line up here and then fly straight to the pad. Empty: as the pad has it.")},
                         {.key = "leave", .label = L("Departure point"), .path = "@leave", .unit = L("m"),
                          .help = L("Three numbers, seen from the pad: to the right, up, to the front. Ships that leave fly here first. Empty: as the pad has it.")},
                         {.key = "path", .label = L("Flight path"), .path = "@path", .unit = L("m"),
                          .help = L("Points ships fly along in this order when they land and leave, seen from the pad. Each has three numbers, with a comma between two points. At least two.")},
                         {.key = "whole", .label = L("For all ships with this pad"), .type = FieldType::Bool, .path = "@whole",
                          .help = L("On: every ship with this pad gets these points. Off: only this ship.")}}},
        }},
        {"motions", L("Movements"), "motions", {
            {.key = "motions", .label = L("Movements"), .type = FieldType::Rows, .path = "motion", .part = 4,
             .fixed_rows = [](const pugi::xml_node& m) { return static_cast<bool>(m.attribute("name")); },
             .columns = {{.key = "name", .label = L("Part"), .path = "@name", .readonly = true},
                         {.key = "loop", .label = L("Always moving"), .type = FieldType::Bool, .path = "@loop", .readonly = true},
                         {.key = "there", .label = L("Seconds there"), .type = FieldType::Number, .path = "@there", .unit = L("s"), .min = 0.1, .max = 3600},
                         {.key = "back", .label = L("Seconds back"), .type = FieldType::Number, .path = "@back", .unit = L("s"), .min = 0.1, .max = 3600},
                         {.key = "x", .label = L("To the right"), .type = FieldType::Number, .path = "@x", .unit = L("m"), .min = -10000, .max = 10000},
                         {.key = "y", .label = L("Height"), .type = FieldType::Number, .path = "@y", .unit = L("m"), .min = -10000, .max = 10000},
                         {.key = "z", .label = L("To the front"), .type = FieldType::Number, .path = "@z", .unit = L("m"), .min = -10000, .max = 10000},
                         {.key = "turn", .label = L("Turned by"), .path = "@turn", .unit = L("°")}}},
        }},
    };
    ship.compare = {"maker", "purpose", "hull", "mass", "people", "cargo", "price_average"};
    kinds.push_back(ship);

    auto weapon = ware_with_macro("weapon", L("Weapon"), L("Weapons and turrets"), "Target");
    weapon.accept = [](const pugi::xml_node& w) { return is_equipment(w, "weapon") || is_equipment(w, "turret"); };
    weapon.icon_prefix = "upgrade_";  // (their macros name no icon; the menus go by the macro's name)
    const auto mine = [](Field f) {  // only the macros of mines have these
        f.part = 1, f.if_there = true;
        if (f.type == FieldType::Number) f.min = 0;
        return f;
    };
    weapon.sections = {
        general(equipment_fields()),
        {"stats", L("Weapon"), "stats", {
            stat("rotation", L("Turn rate"), "rotationspeed/@max", L("°/s")),
            stat("rotation_acc", L("Turn acceleration"), "rotationacceleration/@max", L("°/s²")),
            // (no fallback: libraries/defaults.xml has another for turrets)
            {.key = "aim_angle", .label = L("Aim off the barrel"), .type = FieldType::Number, .path = "properties/weapon/@angle", .part = 1, .unit = L("°"),
             .help = L("How far a shot may leave the direction the barrel points in to reach the target. Empty: 5, for turrets 3."), .min = 0, .max = 180},
            or_else(whole("overheat", L("Overheats at"), "heat/@overheat", "", L("The heat at which the weapon has to cool down.")), "10000"),
            or_else(stat("coolrate", L("Cooling rate"), "heat/@coolrate"), "200"),
            stat("cooldelay", L("Cooling delay"), "heat/@cooldelay", L("s")),
            stat("overheat_cooldelay", L("Cooling delay when overheated"), "heat/@overheatcooldelay", L("s")),
            or_else(whole("reenable", L("Ready again at"), "heat/@reenable"), "7500"),
            whole("ammo", L("Ammunition storage"), "storage/@capacity"),
            {.key = "ammo_tags", .label = L("Takes ammunition"), .type = FieldType::Tags, .path = "properties/ammunition/@tags", .part = 1},
            or_else(stat("zoom_factor", L("Zoom"), "zoom/@factor"), "1"),
            {.key = "bullet", .label = L("Projectile"), .path = "properties/bullet/@class", .part = 1, .readonly = true},
        }},
        // a bullet's or beam's values and a missile's in one form: the page shows those that are there. "-1" is the game's
        // "without end"
        {"shot", L("Projectile"), "shot", {
            shot("shot_damage", L("Damage"), "damage/@value", L("MJ"), L("Of one shot, to shields and hull alike. With several projectiles per shot: of each.")),
            shot("shot_shield", L("More damage to shields"), "damage/@shield", L("MJ"), L("On top of the damage, only while there is a shield.")),
            shot("shot_hull", L("More damage to the hull"), "damage/@hull", L("MJ"), L("On top of the damage, only to the hull.")),
            shot("shot_noshield", L("More damage without a shield"), "damage/@noshield", L("MJ")),
            shot("area_damage", L("Area damage"), "areadamage/@value", L("MJ"), L("To everything near the burst.")),
            shot("area_shield", L("Area damage to shields"), "areadamage/@shield", L("MJ")),
            shot("area_hull", L("Area damage to the hull"), "areadamage/@hull", L("MJ")),
            shot("missile_damage", L("Missile damage"), "explosiondamage/@value", L("MJ"), L("Of the explosion.")),
            shot("missile_shield", L("Missile: more damage to shields"), "explosiondamage/@shield", L("MJ")),
            shot("missile_hull", L("Missile: more damage to the hull"), "explosiondamage/@hull", L("MJ")),
            or_else(whole_shot("shot_disruption", L("Shield disruption"), "damage/@shielddisruption", "", L("A hit interrupts the recharge of every shield whose stability against disruption is not higher than this. L and XL shields have 10.")), "0"),
            or_else(whole_shot("missile_disruption", L("Missile: shield disruption"), "explosiondamage/@shielddisruption", "", L("A hit interrupts the recharge of every shield whose stability against disruption is not higher than this. L and XL shields have 10.")), "0"),
            or_else(shot("shot_surface", L("Factor against equipment"), "damage/multiplier/@surfaceelement", "", L("Multiplies the damage to turrets, engines and shield generators. Empty: 1.")), "1"),
            or_else(shot("shot_mining", L("Factor for mining"), "damage/multiplier/@mining", "", L("Multiplies the damage to asteroids. Empty: 1.")), "1"),
            or_else(shot("shot_travel", L("Factor against the travel drive"), "damage/multiplier/@traveldrive", "", L("Multiplies the effect on a target that flies with its travel drive. Empty: 1.")), "1"),
            or_else(shot("shot_rate", L("Rate of fire"), "reload/@rate", L("/s")), "1"),
            shot("shot_time", L("Time between shots"), "reload/@time", L("s")),
            whole_shot("shot_clip", L("Shots until it reloads"), "ammunition/@value"),
            shot("shot_clip_reload", L("Reloads for"), "ammunition/@reload", L("s")),
            shot("shot_range", L("Range"), "bullet/@range", L("m")),
            shot("shot_speed", L("Speed"), "bullet/@speed", L("m/s"), L("Speed times lifetime is the range, unless a range is given.")),
            or_else(shot("shot_lifetime", L("Lifetime"), "bullet/@lifetime", L("s"), L("Speed times lifetime is the range, unless a range is given.")), "1"),
            shot("missile_range", L("Missile range"), "missile/@range", L("m")),
            or_else(shot("missile_lifetime", L("Missile lifetime"), "missile/@lifetime", L("s")), "1"),
            or_else(whole_shot("shot_amount", L("Projectiles per shot"), "bullet/@amount"), "1"),
            or_else(whole_shot("shot_barrels", L("Barrels that fire at once"), "bullet/@barrelamount"), "1"),
            or_else(whole_shot("missile_amount", L("Missiles per shot"), "missile/@amount"), "1"),
            or_else(whole_shot("missile_barrels", L("Missile: barrels that fire at once"), "missile/@barrelamount"), "1"),
            shot("shot_angle", L("Spread"), "bullet/@angle", L("°")),
            [] {
                auto f = shot_yes("shot_beam", L("Beam"), "bullet/@attach", L("It stays on the barrel and burns for its lifetime; its damage and heat count for each second. The projectile decides this."));
                f.readonly = true;
                return f;
            }(),
            shot("shot_charge", L("Charging time"), "bullet/@chargetime", L("s")),
            shot("shot_heat", L("Heat per shot"), "heat/@value"),
            shot_yes("shot_repair", L("Repairs instead of harming"), "damage/@repair", L("The damage counts as repair of what it hits.")),
            or_else(whole_shot("shot_hits", L("Goes through"), "bullet/@maxhits", "", L("How many targets one shot can hit. Empty: 1.")), "1"),
            {.key = "shot_ricochet", .label = L("Bounces off"), .type = FieldType::Number, .path = "properties/bullet/@ricochet", .part = 3,
             .help = L("How likely a shot flies on from the hull it hits."), .fallback = "0", .min = 0, .max = 1, .percent = true, .bar = true},
            shot("shot_stick", L("Sticks to the target for"), "bullet/@sticktime", L("s")),
            or_else(shot("shot_recoil", L("Recoil"), "bullet/@recoil", "", L("Pushes the ship that fires backwards.")), "0"),
            shot("shot_heat_initial", L("Heat of the first shot"), "heat/@initial"),
            {.key = "shot_restitution", .label = L("Speed after bouncing off"), .type = FieldType::Number, .path = "properties/bullet/@restitution", .part = 3,
             .help = L("How much of its speed a shot keeps when it bounces off."), .min = 0, .max = 1, .percent = true, .bar = true},
            {.key = "shot_influence", .label = L("Disrupts the target"), .type = FieldType::Ref, .path = "properties/bullet/@influencelist", .part = 3, .ref = "influence",
             .help = L("What the hit ship cannot do for a while: boost, travel, shoot, steer."), .optional = true},
            shot_yes("shot_burst", L("Bursts by itself"), "bullet/@selfdestruct", L("The shot bursts in flight, with its area damage.")),
            shot_yes("shot_burst_planned", L("Bursts near its target"), "bullet/@plannedselfdestruct", L("The burst is timed for the distance of the target, as flak does.")),
            shot("shot_burst_min", L("Bursts no earlier than"), "bullet/@selfdestructmintime", L("s"), L("After the shot.")),
            shot("shot_burst_spread", L("Burst varies by"), "bullet/@selfdestructtimediff", L("s"), L("The time of the burst strays by up to this much.")),
            shot_look("shot_muzzle", L("Effect at the barrel"), "properties/effects/launch/@ref"),
            shot_look("shot_impact", L("Effect of a hit"), "properties/effects/impact/@ref"),
            shot_look("shot_impact_big", L("Effect of a hit on large ships"), "properties/effects/bigobjectimpact/@ref"),
            shot("missile_hp", L("Missile hull"), "hull/@max", L("MJ")),
            shot("lock_time", L("Locks on in"), "lock/@time", L("s")),
            or_else(shot("lock_range", L("Locks on up to"), "lock/@range", L("m")), "5000"),
            or_else(shot("lock_angle", L("Locks on within"), "lock/@angle", L("°"), L("How far off the nose the target may be while the missile locks on. Empty: 15.")), "15"),
            {.key = "missile_retarget", .label = L("Finds a new target"), .type = FieldType::Bool, .path = "properties/missile/@retarget", .part = 3,
             .help = L("Looks for another target when its own is gone."), .fallback = "false"},
            shot_yes("missile_guided", L("Follows its target"), "missile/@guided", L("Off: it flies straight on.")),
            shot_yes("missile_swarm", L("Flies as a swarm"), "missile/@swarm", L("For weapons that fire several at once.")),
            shot_yes("missile_distribute", L("Spreads over several targets"), "missile/@distribute", L("For weapons that fire several at once.")),
            shot_yes("missile_targetable", L("Can be targeted"), "missile/@targetable"),
            {.key = "missile_resilience", .label = L("Resists countermeasures"), .type = FieldType::Number, .path = "properties/countermeasure/@resilience", .part = 3,
             .help = L("The chance that a flare does not lead it astray."), .fallback = "0.9", .min = 0, .max = 1, .percent = true},
        }},
        {"mine", L("Mine"), "stats", {
            mine({.key = "mine_damage", .label = L("Explosion damage"), .type = FieldType::Number, .path = "properties/explosiondamage/@value", .unit = L("MJ")}),
            mine({.key = "mine_trigger", .label = L("Goes off within"), .type = FieldType::Number, .path = "properties/range/@trigger", .unit = L("m")}),
            mine({.key = "mine_follow", .label = L("Follows within"), .type = FieldType::Number, .path = "properties/range/@follow", .unit = L("m")}),
            mine({.key = "mine_abort", .label = L("Gives up beyond"), .type = FieldType::Number, .path = "properties/range/@abort", .unit = L("m")}),
            mine({.key = "mine_friendfoe", .label = L("Spares friends"), .type = FieldType::Bool, .path = "properties/trigger/@friendfoe"}),
        }},
        {"range", L("Firing angle"), "range", {
            turning("turns", L("Turns sideways"), "rotation_y"), turning("tilts", L("Tilts up and down"), "rotation_x"),
            limit("yaw_min", L("Sideways, from"), "rotation_y", "min"), limit("yaw_max", L("Sideways, to"), "rotation_y", "max"),
            limit("tilt_min", L("Up and down, from"), "rotation_x", "min"), limit("tilt_max", L("Up and down, to"), "rotation_x", "max"),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    weapon.order["limits"] = {"min", "max"};
    for (auto& f : weapon.sections[2].fields) {
        if (f.key == "shot_speed" || f.key == "shot_lifetime" || f.key == "missile_lifetime" || f.key == "missile_range") f.min = -1;
        if (f.key == "shot_angle" || f.key == "lock_angle") f.max = 180;
    }
    add_hull(weapon.sections[1]);
    weapon.compare = {"shot_damage", "missile_damage", "shot_speed", "rotation", "hull", "overheat", "coolrate", "price_average"};
    kinds.push_back(weapon);

    auto shield = ware_with_macro("shield", L("Shield generator"), L("Shield generators"), "Shield");
    shield.accept = [](const pugi::xml_node& w) { return is_equipment(w, "shield"); };
    shield.sections = {
        general(equipment_fields()),
        {"stats", L("Shield"), "stats", {
            stat("capacity", L("Capacity"), "recharge/@max", L("MJ")),
            or_else(stat("rate", L("Recharge rate"), "recharge/@rate", L("MW")), "20"),
            stat("delay", L("Recharge delay"), "recharge/@delay", L("s"), L("The time without damage before the shield recharges.")),
            or_else(whole("disruption_stability", L("Stability against disruption"), "recharge/@disruptionstability"), "0"),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    add_hull(shield.sections[1]);
    shield.compare = {"capacity", "rate", "delay", "price_average"};
    kinds.push_back(shield);

    auto engine = ware_with_macro("engine", L("Engine"), L("Engines and thrusters"), "Engine");
    engine.accept = [](const pugi::xml_node& w) { return is_equipment(w, "engine") || is_equipment(w, "thruster"); };
    engine.sections = {
        general(equipment_fields()),
        {"stats", L("Thrust"), "stats", {
            stat("thrust_forward", L("Forward thrust"), "thrust/@forward", L("kN")),
            stat("thrust_reverse", L("Reverse thrust"), "thrust/@reverse", L("kN")),
            stat("thrust_strafe", L("Strafe thrust"), "thrust/@strafe", L("kN")),
            stat("thrust_pitch", L("Pitch thrust"), "thrust/@pitch"),
            stat("thrust_yaw", L("Yaw thrust"), "thrust/@yaw"),
            stat("thrust_roll", L("Roll thrust"), "thrust/@roll"),
        }},
        {"boost", L("Boost and travel drive"), "stats", {
            stat("boost_duration", L("Boost duration"), "boost/@duration", L("s")),
            or_else(stat("boost_thrust", L("Boost thrust factor"), "boost/@thrust"), "1"),
            or_else(stat("boost_recharge", L("Boost recharge"), "boost/@recharge", L("s")), "30"),
            or_else(stat("boost_acceleration", L("Boost acceleration factor"), "boost/@acceleration"), "1"),
            or_else(stat("boost_attack", L("Boost: time to full thrust"), "boost/@attack", L("s")), "1"),
            or_else(stat("boost_release", L("Boost: time to fade"), "boost/@release", L("s")), "1"),
            factor("boost_coast", L("Boost: braking afterwards"), "boost/@coast"),
            or_else(stat("travel_charge", L("Travel drive charge time"), "travel/@charge", L("s")), "0"),
            or_else(stat("travel_thrust", L("Travel thrust factor"), "travel/@thrust"), "1"),
            or_else(stat("travel_attack", L("Travel drive: time to full thrust"), "travel/@attack", L("s")), "0"),
            or_else(stat("travel_release", L("Travel drive: time to fade"), "travel/@release", L("s")), "0"),
        }},
        curve("braking", L("Braking at speed"), "properties/decelerationcurve/point", L("Braking force"),
              L("Speed 0 to 1 is up to the usual top speed, 1 to 2 with boost, 2 to 3 with the travel drive. Below a point's speed its factor counts, up to the next one below.")),
        curve("strafing", L("Strafing at speed"), "properties/strafecurve/point", L("Sideways force"),
              L("Speed 0 to 1 is up to the usual top speed, 1 to 2 with boost, 2 to 3 with the travel drive. Below a point's speed its factor counts, up to the next one below.")),
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    add_hull(engine.sections[1]);
    engine.compare = {"thrust_forward", "thrust_strafe", "boost_thrust", "travel_thrust", "price_average"};
    kinds.push_back(engine);
}

}  // namespace x4
