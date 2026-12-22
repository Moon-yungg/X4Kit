// Ships and their equipment: a ware (price, recipe, who sells it) plus its macro file (what it can do)
#include <string_view>

#include "entities.h"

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
        if (size == "xl") return L("Very large (XL)");
        return nullptr;
    };
    if (words.size() > 3)
        if (auto s = label(words[2])) return s;
    if (words.size() > 2)
        if (auto s = label(words[1])) return s;
    return L("Other");
}

bool id_starts(const pugi::xml_node& w, const char* prefix) {
    return std::string_view(w.attribute("id").value()).starts_with(prefix);
}

}  // namespace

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
        }),
        {"stats", L("Hull and crew"), "stats", {
            stat("hull", L("Hull"), "hull/@max", L("MJ"), L("Damage the ship takes before it is destroyed.")),
            stat("people", L("Crew capacity"), "people/@capacity"),
            stat("missiles", L("Missile storage"), "storage/@missile"),
            stat("units", L("Drone storage"), "storage/@unit"),
            stat("secrecy", L("Secrecy level"), "secrecy/@level"),
        }},
        {"flight", L("Flight"), "stats", {
            stat("mass", L("Mass"), "physics/@mass", L("t"), L("Heavier ships accelerate and turn more slowly.")),
            stat("drag_forward", L("Forward drag"), "physics/drag/@forward", "", L("Lower drag gives a higher top speed with the same engine.")),
            stat("drag_reverse", L("Reverse drag"), "physics/drag/@reverse"),
            stat("drag_horizontal", L("Sideways drag"), "physics/drag/@horizontal"),
            stat("drag_vertical", L("Vertical drag"), "physics/drag/@vertical"),
            stat("drag_pitch", L("Pitch drag"), "physics/drag/@pitch", "", L("Lower turn drag makes the ship more agile.")),
            stat("drag_yaw", L("Yaw drag"), "physics/drag/@yaw"),
            stat("drag_roll", L("Roll drag"), "physics/drag/@roll"),
        }},
        ware_price_section(),
        ware_recipes_section(),
        ware_owners_section(),
    };
    ship.compare = {"maker", "purpose", "hull", "mass", "people", "price_average"};
    kinds.push_back(ship);

    auto weapon = ware_with_macro("weapon", L("Weapon"), L("Weapons and turrets"), "Target");
    weapon.accept = [](const pugi::xml_node& w) { return id_starts(w, "weapon_") || id_starts(w, "turret_"); };
    weapon.sections = {
        general(),
        {"stats", L("Weapon"), "stats", {
            stat("rotation", L("Turn rate"), "rotationspeed/@max", L("°/s")),
            stat("hull", L("Hull"), "hull/@max", L("MJ")),
            stat("overheat", L("Overheats at"), "heat/@overheat", "", L("The heat at which the weapon has to cool down.")),
            stat("coolrate", L("Cooling rate"), "heat/@coolrate"),
            stat("cooldelay", L("Cooling delay"), "heat/@cooldelay", L("s")),
            stat("reenable", L("Ready again at"), "heat/@reenable"),
            {.key = "bullet", .label = L("Projectile"), .path = "properties/bullet/@class", .part = 1, .readonly = true},
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    weapon.compare = {"rotation", "hull", "overheat", "coolrate", "price_average"};
    kinds.push_back(weapon);

    auto shield = ware_with_macro("shield", L("Shield generator"), L("Shield generators"), "Shield");
    shield.accept = [](const pugi::xml_node& w) { return id_starts(w, "shield_"); };
    shield.sections = {
        general(),
        {"stats", L("Shield"), "stats", {
            stat("capacity", L("Capacity"), "recharge/@max", L("MJ")),
            stat("rate", L("Recharge rate"), "recharge/@rate", L("MW")),
            stat("delay", L("Recharge delay"), "recharge/@delay", L("s"), L("The time without damage before the shield recharges.")),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    shield.compare = {"capacity", "rate", "delay", "price_average"};
    kinds.push_back(shield);

    auto engine = ware_with_macro("engine", L("Engine"), L("Engines and thrusters"), "Engine");
    engine.accept = [](const pugi::xml_node& w) { return id_starts(w, "engine_") || id_starts(w, "thruster_"); };
    engine.sections = {
        general(),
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
            stat("travel_charge", L("Travel drive charge time"), "travel/@charge", L("s")),
            stat("travel_thrust", L("Travel thrust factor"), "travel/@thrust"),
        }},
        ware_price_section(), ware_recipes_section(), ware_owners_section(),
    };
    engine.compare = {"thrust_forward", "thrust_strafe", "boost_thrust", "travel_thrust", "price_average"};
    kinds.push_back(engine);
}

}  // namespace x4
