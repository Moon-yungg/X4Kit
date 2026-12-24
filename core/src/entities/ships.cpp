// Ships and their equipment: a ware (price, recipe, who sells it) plus its macro file (what it can do)
#include <sstream>
#include <string_view>

#include "../shell.h"
#include "entities.h"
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

Field macro_name(const char* key, const char* label, const char* attribute, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Name, .path = std::string("properties/identification/@") + attribute, .part = 1, .help = help};
}

Field whole(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    auto f = stat(key, label, path, unit, help);
    f.type = FieldType::Integer;
    return f;
}

Field tags() {
    return {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "@tags",
            .help = L("What it counts as and who may have it, e.g. noplayerblueprint: the player gets no blueprint.")};
}

Field licence(std::vector<FieldChoice> known) {
    known.insert(known.begin(), {"", L("not set")});
    return {.key = "licence", .label = L("Licence"), .type = FieldType::Choice, .path = "restriction/@licence",
            .help = L("The licence the player needs to buy it."), .choices = std::move(known)};
}

// (transport and volume stay out: every ship and every piece of equipment has the same, and `transport` is what makes a
// ware a ship)
std::vector<Field> equipment_fields() {
    return {
        macro_name("shortname", L("Short name"), "shortname", L("Shown where there is little room.")),
        {.key = "maker", .label = L("Built by"), .type = FieldType::Ref, .path = "properties/identification/@makerrace", .part = 1, .ref = "race", .optional = true},
        whole("mk", L("Mark (Mk)"), "identification/@mk"),
        licence({{"generaluseequipment", L("General use equipment")}, {"militaryequipment", L("Military equipment")},
                 {"capitalequipment", L("Capital ship equipment")}}),
        tags(),
        {.key = "threshold", .label = L("Use threshold"), .type = FieldType::Number, .path = "use/@threshold",
         .help = L("0 to 1: ships and stations the game equips itself get it only from this quality of equipment on. 0: always possible."), .min = 0, .max = 1},
        {.key = "use_factions", .label = L("Only used by"), .type = FieldType::Tags, .path = "use/@factions", .ref = "faction"},
        {.key = "use_purposes", .label = L("Only for ships that"), .type = FieldType::Tags, .path = "use/@purposes",
         .help = L("When the game equips a ship itself: only one with this main task gets it, and before other equipment, e.g. mine or salvage. Empty: any.")},
    };
}

// the hull of equipment that can be shot off
void add_hull(Section& s, bool with_max) {
    if (with_max) s.fields.push_back(stat("hull", L("Hull"), "hull/@max", L("MJ")));
    s.fields.push_back(stat("hull_threshold", L("Fails below hull"), "hull/@threshold", "", L("The share of its hull, 0 to 1, below which it stops working until it is repaired. Empty: 0.25.")));
    s.fields.push_back({.key = "hull_integrated", .label = L("Part of the ship's hull"), .type = FieldType::Bool, .path = "properties/hull/@integrated", .part = 1,
                        .help = L("It cannot be destroyed on its own.")});
    s.fields.push_back({.key = "hull_hittable", .label = L("Can be hit"), .type = FieldType::Bool, .path = "properties/hull/@hittable", .part = 1,
                        .help = L("Off: hits on it count for the ship or station it sits on, so its own hull hardly matters."), .fallback = "true"});
}

bool id_starts(const pugi::xml_node& w, const char* prefix) {
    return std::string_view(w.attribute("id").value()).starts_with(prefix);
}

}  // namespace

// another bridge on the same place of the ship: its macro names the bridge's own connection beside it, which is
// "con_cockpit" for some and "con_cockpit_01" for others (docs/MODELS.md, "Bridges")
static void hang_bridge(pugi::xml_node ship, const std::string& bridge, const GameFs& game, const AssetIndex& index) {
    const std::string by = bridge_connection(game, index, bridge);
    if (by.empty()) throw Error("no bridge: " + bridge);
    set_path(ship, "connections/connection[macro='bridge_']/macro/@connection", by);
}

void add_ship_kinds(std::vector<EntityKind>& kinds) {
    auto ship = ware_with_macro("ship", L("Ship"), L("Ships"), "Ship");
    ship.accept = [](const pugi::xml_node& w) { return ware_is(w, {"ship"}); };
    ship.sections = {
        general({
            {.key = "maker", .label = L("Built by"), .type = FieldType::Ref, .path = "properties/identification/@makerrace", .part = 1, .ref = "race"},
            {.key = "purpose", .label = L("Role"), .type = FieldType::Choice, .path = "properties/purpose/@primary", .part = 1,
             .choices = {{"fight", L("Combat")}, {"trade", L("Trade")}, {"mine", L("Mining")}, {"build", L("Construction")},
                         {"auxiliary", L("Support")}, {"salvage", L("Salvage")}, {"dismantling", L("Dismantling")}}},
            {.key = "type", .label = L("Type"), .path = "properties/ship/@type", .part = 1, .readonly = true},
            {.key = "bridge", .label = L("Bridge"), .type = FieldType::Ref, .path = "connections/connection[macro='bridge_']/macro/@ref", .part = 1, .ref = "bridge",
             .help = L("The room the crew steers from. All bridges fit all large ships; one made for another hull may stand out of it or look into it."),
             .if_there = true, .with_value = hang_bridge},
            macro_name("basename", L("Model name"), "basename", L("The name without the variant.")),
            macro_name("variation", L("Variant"), "variation"),
            macro_name("shortvariation", L("Variant, short"), "shortvariation"),
            licence({{"generaluseship", L("General use ships")}, {"militaryship", L("Military ships")}, {"capitalship", L("Capital ships")}}),
            tags(),
        }),
        {"stats", L("Hull and crew"), "stats", {
            stat("hull", L("Hull"), "hull/@max", L("MJ"), L("Damage the ship takes before it is destroyed.")),
            stat("people", L("Crew capacity"), "people/@capacity"),
            stat("missiles", L("Missile storage"), "storage/@missile"),
            stat("units", L("Drone storage"), "storage/@unit"),
            stat("countermeasures", L("Countermeasure storage"), "storage/@countermeasure"),
            stat("deployables", L("Deployable storage"), "storage/@deployable"),
            stat("gas", L("Gas gathering rate"), "gatherrate/@gas"),
            stat("secrecy", L("Secrecy level"), "secrecy/@level"),
            stat("explosion", L("Explosion damage"), "explosiondamage/@value", L("MJ"), L("Damage to its surroundings when it is destroyed.")),
            stat("explosion_shield", L("Explosion damage to shields"), "explosiondamage/@shield", L("MJ")),
            stat("explosion_disruption", L("Explosion: shield disruption"), "explosiondamage/@shielddisruption"),
            {.key = "travel_stability", .label = L("Travel drive stability"), .type = FieldType::Number, .path = "properties/traveldrivestability/@maxvalue", .part = 1,
             .help = L("How much damage the ship takes before its travel drive fails. 0: any hit stops it, -1: nothing does."), .min = -1},
            stat("boarding", L("Resistance to boarding"), "boarding/@resistance", "", L("The higher, the harder marines find it to take the ship.")),
            stat("radar", L("Radar range"), "radar/@range", L("m"), L("Empty: as usual for ships of this size.")),
            stat("weapon_heat", L("Factor: heat of its weapons"), "modifiers/weapon/@heat", "", L("Below 1 its weapons can fire longer before they overheat. Empty: 1.")),
            stat("shield_capacity", L("Factor: shield capacity"), "modifiers/shield/@capacity", "", L("Multiplies what its shield generators hold. Empty: 1.")),
            stat("shield_rate", L("Factor: shield recharge rate"), "modifiers/shield/@rechargerate", "", L("Multiplies how fast its shields recharge. Empty: 1.")),
            stat("shield_delay", L("Factor: shield recharge delay"), "modifiers/shield/@rechargedelay", "", L("Multiplies how long its shields wait after a hit before they recharge. Empty: 1.")),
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
        {"handling", L("Handling"), "stats", {
            stat("acc_forward", L("Forward acceleration factor"), "physics/accfactors/@forward"),
            stat("acc_reverse", L("Reverse acceleration factor"), "physics/accfactors/@reverse"),
            stat("acc_horizontal", L("Sideways acceleration factor"), "physics/accfactors/@horizontal"),
            stat("acc_vertical", L("Vertical acceleration factor"), "physics/accfactors/@vertical"),
            stat("jerk_forward_accel", L("Jerk: speeding up"), "jerk/forward/@accel", "", L("How suddenly acceleration sets in; lower feels heavier.")),
            stat("jerk_forward_decel", L("Jerk: slowing down"), "jerk/forward/@decel"),
            stat("jerk_forward_ratio", L("Jerk: forward ratio"), "jerk/forward/@ratio"),
            stat("jerk_boost_accel", L("Jerk: boost"), "jerk/forward_boost/@accel"),
            stat("jerk_boost_ratio", L("Jerk: boost ratio"), "jerk/forward_boost/@ratio"),
            stat("jerk_travel_accel", L("Jerk: travel drive, speeding up"), "jerk/forward_travel/@accel"),
            stat("jerk_travel_decel", L("Jerk: travel drive, slowing down"), "jerk/forward_travel/@decel"),
            stat("jerk_travel_ratio", L("Jerk: travel drive ratio"), "jerk/forward_travel/@ratio"),
            stat("jerk_strafe", L("Jerk: strafing"), "jerk/strafe/@value"),
            stat("jerk_angular", L("Jerk: turning"), "jerk/angular/@value"),
        }},
        {"mounts", L("Places for equipment"), "mounts", {
            {.key = "mounts", .label = L("Places for equipment"), .type = FieldType::Rows, .path = "connections/connection", .part = 2,
             .help = L("Each place's turn, pitch and roll in degrees, and new places. All variants of the ship with the same hull share them."),
             .fixed_rows = is_mount, .own_rows = "con_x4kit_",
             .columns = {{.key = "name", .label = L("Place"), .path = "@name", .readonly = true},
                         {.key = "tags", .label = L("Tags"), .path = "@tags", .readonly = true},
                         {.key = "group", .label = L("Group"), .path = "@group", .readonly = true},
                         mount_place("x", L("To the right")), mount_place("y", L("Height")), mount_place("z", L("To the front")),
                         {.key = "turn", .label = L("Turn, pitch, roll"), .path = "offset/angles()", .unit = L("°"),
                          .help = L("Three numbers in degrees: sideways, up, about its own axis.")}}},
        }},
    };
    ship.compare = {"maker", "purpose", "hull", "mass", "people", "price_average"};
    kinds.push_back(ship);

    auto weapon = ware_with_macro("weapon", L("Weapon"), L("Weapons and turrets"), "Target");
    weapon.accept = [](const pugi::xml_node& w) { return id_starts(w, "weapon_") || id_starts(w, "turret_"); };
    weapon.icon_prefix = "upgrade_";  // (their macros name no icon; the menus go by the macro's name)
    weapon.sections = {
        general(equipment_fields()),
        {"stats", L("Weapon"), "stats", {
            stat("rotation", L("Turn rate"), "rotationspeed/@max", L("°/s")),
            stat("hull", L("Hull"), "hull/@max", L("MJ")),
            stat("overheat", L("Overheats at"), "heat/@overheat", "", L("The heat at which the weapon has to cool down.")),
            stat("coolrate", L("Cooling rate"), "heat/@coolrate"),
            stat("cooldelay", L("Cooling delay"), "heat/@cooldelay", L("s")),
            stat("overheat_cooldelay", L("Cooling delay when overheated"), "heat/@overheatcooldelay", L("s")),
            stat("reenable", L("Ready again at"), "heat/@reenable"),
            stat("rotation_acc", L("Turn acceleration"), "rotationacceleration/@max", L("°/s²")),
            {.key = "aim_angle", .label = L("Aim off the barrel"), .type = FieldType::Number, .path = "properties/weapon/@angle", .part = 1, .unit = L("°"),
             .help = L("How far a shot may leave the direction the barrel points in to reach the target. Empty: 5."), .fallback = "5", .min = 0, .max = 180},
            stat("ammo", L("Ammunition storage"), "storage/@capacity"),
            {.key = "ammo_tags", .label = L("Takes ammunition"), .type = FieldType::Tags, .path = "properties/ammunition/@tags", .part = 1},
            stat("zoom_factor", L("Zoom"), "zoom/@factor"),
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
            shot("missile_damage", L("Damage"), "explosiondamage/@value", L("MJ"), L("Of the explosion.")),
            shot("missile_shield", L("More damage to shields"), "explosiondamage/@shield", L("MJ")),
            shot("missile_hull", L("More damage to the hull"), "explosiondamage/@hull", L("MJ")),
            shot("shot_disruption", L("Shield disruption"), "damage/@shielddisruption", "", L("Keeps the target's shield from recharging; the more, the longer.")),
            shot("missile_disruption", L("Shield disruption"), "explosiondamage/@shielddisruption", "", L("Keeps the target's shield from recharging; the more, the longer.")),
            shot("shot_surface", L("Factor against equipment"), "damage/multiplier/@surfaceelement", "", L("Multiplies the damage to turrets, engines and shield generators. Empty: 1.")),
            shot("shot_mining", L("Factor for mining"), "damage/multiplier/@mining", "", L("Multiplies the damage to asteroids. Empty: 1.")),
            shot("shot_travel", L("Factor against the travel drive"), "damage/multiplier/@traveldrive", "", L("Multiplies the effect on a target that flies with its travel drive. Empty: 1.")),
            shot("shot_rate", L("Rate of fire"), "reload/@rate", L("per second")),
            shot("shot_time", L("Time between shots"), "reload/@time", L("s")),
            shot("shot_clip", L("Shots until it reloads"), "ammunition/@value"),
            shot("shot_clip_reload", L("Reloads for"), "ammunition/@reload", L("s")),
            shot("shot_range", L("Range"), "bullet/@range", L("m")),
            shot("shot_speed", L("Speed"), "bullet/@speed", L("m/s"), L("Speed times lifetime is the range, unless a range is given.")),
            shot("shot_lifetime", L("Lifetime"), "bullet/@lifetime", L("s"), L("Speed times lifetime is the range, unless a range is given.")),
            shot("missile_range", L("Range"), "missile/@range", L("m")),
            shot("missile_lifetime", L("Lifetime"), "missile/@lifetime", L("s")),
            shot("shot_amount", L("Projectiles per shot"), "bullet/@amount"),
            shot("shot_barrels", L("Barrels that fire at once"), "bullet/@barrelamount"),
            shot("missile_amount", L("Projectiles per shot"), "missile/@amount"),
            shot("missile_barrels", L("Barrels that fire at once"), "missile/@barrelamount"),
            shot("shot_angle", L("Spread"), "bullet/@angle", L("°")),
            shot("shot_charge", L("Charging time"), "bullet/@chargetime", L("s")),
            shot("shot_heat", L("Heat per shot"), "heat/@value"),
            shot("shot_heat_initial", L("Heat of the first shot"), "heat/@initial"),
            shot("missile_hp", L("Hull"), "hull/@max", L("MJ")),
            shot("lock_time", L("Locks on in"), "lock/@time", L("s")),
            shot("lock_range", L("Locks on up to"), "lock/@range", L("m")),
            shot("lock_angle", L("Locks on within"), "lock/@angle", L("°"), L("How far off the nose the target may be while the missile locks on. Empty: 15.")),
            {.key = "missile_retarget", .label = L("Finds a new target"), .type = FieldType::Bool, .path = "properties/missile/@retarget", .part = 3,
             .help = L("Looks for another target when its own is gone."), .fallback = "false"},
            shot("missile_resilience", L("Resists countermeasures"), "countermeasure/@resilience", "", L("Higher: flares lead it astray less often.")),
        }},
        {"range", L("Firing angle"), "range", {
            turning("turns", L("Turns sideways"), "rotation_y"), turning("tilts", L("Tilts up and down"), "rotation_x"),
            limit("yaw_min", L("Sideways, from"), "rotation_y", "min"), limit("yaw_max", L("Sideways, to"), "rotation_y", "max"),
            limit("tilt_min", L("Up and down, from"), "rotation_x", "min"), limit("tilt_max", L("Up and down, to"), "rotation_x", "max"),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    weapon.order["limits"] = {"min", "max"};
    for (auto& f : weapon.sections[2].fields)
        if (f.key == "shot_speed" || f.key == "shot_lifetime" || f.key == "missile_lifetime") f.min = -1;
    add_hull(weapon.sections[1], false);
    weapon.compare = {"shot_damage", "missile_damage", "shot_speed", "rotation", "hull", "overheat", "coolrate", "price_average"};
    kinds.push_back(weapon);

    auto shield = ware_with_macro("shield", L("Shield generator"), L("Shield generators"), "Shield");
    shield.accept = [](const pugi::xml_node& w) { return id_starts(w, "shield_"); };
    shield.sections = {
        general(equipment_fields()),
        {"stats", L("Shield"), "stats", {
            stat("capacity", L("Capacity"), "recharge/@max", L("MJ")),
            stat("rate", L("Recharge rate"), "recharge/@rate", L("MW")),
            stat("delay", L("Recharge delay"), "recharge/@delay", L("s"), L("The time without damage before the shield recharges.")),
            stat("disruption_stability", L("Stability against disruption"), "recharge/@disruptionstability"),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    add_hull(shield.sections[1], true);
    shield.compare = {"capacity", "rate", "delay", "price_average"};
    kinds.push_back(shield);

    auto engine = ware_with_macro("engine", L("Engine"), L("Engines and thrusters"), "Engine");
    engine.accept = [](const pugi::xml_node& w) { return id_starts(w, "engine_") || id_starts(w, "thruster_"); };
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
            stat("boost_thrust", L("Boost thrust factor"), "boost/@thrust"),
            stat("boost_recharge", L("Boost recharge"), "boost/@recharge", L("s")),
            stat("boost_acceleration", L("Boost acceleration factor"), "boost/@acceleration"),
            stat("boost_attack", L("Boost: time to full thrust"), "boost/@attack", L("s")),
            stat("boost_release", L("Boost: time to fade"), "boost/@release", L("s")),
            stat("boost_coast", L("Boost: coasting"), "boost/@coast"),
            stat("travel_charge", L("Travel drive charge time"), "travel/@charge", L("s")),
            stat("travel_thrust", L("Travel thrust factor"), "travel/@thrust"),
            stat("travel_attack", L("Travel drive: time to full thrust"), "travel/@attack", L("s")),
            stat("travel_release", L("Travel drive: time to fade"), "travel/@release", L("s")),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    add_hull(engine.sections[1], true);
    engine.compare = {"thrust_forward", "thrust_strafe", "boost_thrust", "travel_thrust", "price_average"};
    kinds.push_back(engine);
}

}  // namespace x4
