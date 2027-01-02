// What stands behind the game's people, places and menus: how pilots fly and learn, what lies in space, what a scan shows, what is
// counted, told and worn. docs/ENTITIES.md, "Behaviour, finds, statistics"; the meanings are read in the program (scripts/re/exe/README.md)
#include <string>
#include <string_view>
#include <vector>

#include "shapes.h"

namespace x4 {

namespace {

using namespace shapes;

// (the program's own list without those of docking, drones, missiles, boarding pods and capital ships)
Field manoeuvres(const char* key, const char* label, const char* path, const char* help) {
    return rows(key, label, path, help, {
        {.key = "name", .label = L("Manoeuvre"), .type = FieldType::Choice, .path = "@name", .help = L("What the pilot flies then."),
         .choices = words({"attackrun", "chase", "closetoobject", "crazyivan", "dogfight1", "dogfight2", "evasive_loop", "evasive_random", "evasive_roll", "evasive_simple", "evasive_spiral", "gaindistance",
                           "halfloop", "hardbrake", "khaak", "observe", "parallelpath", "roll_ccw", "roll_cw", "runaway", "spiral", "steerclear"})},
        [] {
            auto f = whole("chance", L("Weight"), "@chance", L("How often it is chosen, measured against the others."));
            f.share = true;
            return f;
        }(),
        whole("minskill", L("From skill"), "@minskill", L("Pilots with less skill never fly it: 20 % is one star. Empty: everyone does."), "%", 100),
    });
}

void add_people(std::vector<EntityKind>& kinds) {
    auto set = plain("behaviourset", L("Flight behaviour"), L("Flight behaviours"), "factions", "Routes", "libraries/behaviours.xml", "/behaviours/set");
    set.sections = {
        {"attack", L("In a fight"), "", {manoeuvres("normal", L("Manoeuvres of attack"), "normal/behaviour", L("What pilots fly while they attack. One is drawn each time."))}},
        {"evade", L("Under fire"), "", {manoeuvres("evade", L("Evasive manoeuvres"), "evade/behaviour", L("What pilots fly to get out of the line of fire. One is drawn each time."))}},
    };
    kinds.push_back(set);

    auto learnt = plain("experience", L("Crew experience"), L("Crew experience"), "characters", "Star", "libraries/experiences.xml", "/experiences/experience", "id");
    const auto gain = [](const char* key, const char* label, const std::string& at, const char* help) {
        std::vector<Field> f;
        auto base = any(key, label, (at + "/@base").c_str(), help);
        base.percent = true, base.min = -1, base.max = 1;
        f.push_back(base);
        auto falloff = share((std::string(key) + "_falloff").c_str(), L("Per point"), (at + "/@falloff").c_str(), L("The chance is multiplied by this for every point the person already has. A full star is three points."));
        f.push_back(falloff);
        f.push_back(whole((std::string(key) + "_limit").c_str(), L("Up to"), (at + "/@limit").c_str(), L("With that many points nothing more is learnt from it. 15 points are five stars."), "", 15));
        return f;
    };
    std::vector<Field> columns{{.key = "skill", .label = L("Skill"), .type = FieldType::Choice, .path = "@ref", .help = L("What the person gets better at."),
                                .choices = {{"piloting", L("Piloting")}, {"engineering", L("Engineering")}, {"morale", L("Morale")}, {"management", L("Management")}, {"boarding", L("Boarding")}}}};
    for (auto& f : gain("one", L("Chance alone"), "individual", L("The chance that the one who did it gains a point. Below 0: loses one."))) columns.push_back(f);
    for (auto& f : gain("crew", L("Chance of the crew"), "group", L("The chance for each of those who were aboard. Below 0: to lose a point."))) columns.push_back(f);
    learnt.sections = {{"skills", L("What is learnt"), "", {rows("skills", L("Skills"), "skill", L("Which skills it can raise, and how likely. Without a value nobody learns from it that way."), columns)}}};
    kinds.push_back(learnt);

    auto type = list("entitytype", L("Duty"), L("Duties"), "characters", "People", "libraries/entitytypes.xml", "/entitytypes/entitytype");
    type.no_copy = true;  // (the program knows them by their ids)
    type.sections = {{"general", L("General"), "", {
        name("name", L("Name"), "@name", L("What players read as its name.")),
        name("femalename", L("Name for women"), "@femalename", L("What players read as its name.")),
        name("description", L("Description"), "@description", L("What players read about it.")),
        used("icon", L("Symbol"), "@icon", "libraries/entitytypes.xml|//@icon", L("What is shown.")),
    }}};
    kinds.push_back(type);
}

void add_finds(std::vector<EntityKind>& kinds) {
    auto rules = page("findrules", L("Finds in space"), "universe", "Boxes", "libraries/objectspawnrules.xml");
    const Field lot = [] {
        auto f = ref("drop", L("Contents"), "@drop", "droplist", L("What is in it. Empty: what the object itself says."), true);
        return f;
    }();
    const std::vector<Field> picked{
        text("macro", L("Object"), "@macro", L("What lies there.")),
        [] {
            auto f = whole("weight", L("Weight"), "@weight", L("How often it is chosen, measured against the others."));
            f.share = true;
            return f;
        }(),
        whole("cooldown", L("Pause"), "@cooldown", L("So long nothing valuable comes again at this place."), L("min")),
        lot,
    };
    const Field owner{.key = "owner", .label = L("Faction"), .type = FieldType::Ref, .path = "@owner", .ref = "faction", .help = L("Only in its space. Empty: everywhere."), .optional = true};
    const auto hazard = yes("hazard", L("Dangerous region"), "@hazardousregion", L("Whether it has to lie in a region that harms ships. Not set: it does not matter."));
    const auto kNoKey = [](Field f) { f.repeats = true; return f; };
    rules.sections = {
        {"stations", L("Lockboxes at stations"), "", {kNoKey(rows("stations", L("Rules"), "stations/rule", L("The first row that fits counts."), {
            {.key = "type", .label = L("Station"), .type = FieldType::Tags, .path = "@stationtype", .help = L("At which stations. Empty: at all."), .choices = words({"equipmentdock", "factory", "piratebase", "shipyard", "tradingstation", "wharf"})},
            owner, hazard,
            percent("chance", L("Chance"), "@chance", L("How likely one is there.")), lot}))}},
        {"regions", L("Asteroids and wrecks"), "", {kNoKey(rows("regions", L("Rules"), "regions/rule", L("The first row that fits counts."), {
            {.key = "field", .label = L("At"), .type = FieldType::Tags, .path = "@fieldtype", .help = L("asteroid: at asteroids. debris: at wrecks."), .choices = words({"asteroid", "debris"})},
            owner, hazard,
            number("minsize", L("Size, at least"), "@minsize", L("Only at larger ones. Empty: at all."), "m"), number("maxsize", L("Size, at most"), "@maxsize", L("Only at smaller ones. Empty: at all."), "m"),
            percent("chance", L("Chance"), "@chance", L("How likely one is there.")), lot,
            rows("select", L("One of these"), "select", L("One of them is drawn. None: a lockbox."), picked, true)}))}},
    };
    kinds.push_back(rules);

    auto spot = plain("findplace", L("Place of finds"), L("Places of finds"), "", "Location", "libraries/objectspawnpoints.xml", "/objectspawnpoints/space", "macro");  // (edited on the page of its module)
    spot.shows_macro = "@macro";
    spot.blank = "storage_tel_s_solid_01_macro", spot.blank_without = {"spawnpoint"};
    spot.blank_with = [](pugi::xml_node space) {  // (the schema wants one at least)
        auto at = space.append_child("spawnpoint");
        at.append_attribute("id") = 1, at.append_attribute("macro") = "sm_gen_lockbox_common_01_macro";
        auto where = at.append_child("position");
        for (const char* axis : {"x", "y", "z"}) where.append_attribute(axis) = 0;
    };
    std::vector<Field> at{whole("id", L("Number"), "@id", L("Tells the places apart. A new one needs a number no other has here.")),
                          used("macro", L("Object"), "@macro", "libraries/objectspawnpoints.xml|//spawnpoint/@macro", L("What lies there."),
                               {{"sm_gen_lockbox_common_01_macro", L("Common lockbox")}, {"sm_gen_lockbox_unusual_01_macro", L("Unusual lockbox")}, {"sm_gen_lockbox_rare_01_macro", L("Rare lockbox")}})};
    place(at, "position", L("Where it lies, seen from the middle."));
    at.push_back(any("yaw", L("Turn"), "rotation/@yaw", L("Which way it faces."), L("°")));
    at.push_back(ref("drop", L("Contents"), "@drop", "droplist", L("What is in it. Empty: what the object itself says."), true));
    spot.sections = {{"places", L("Places"), "", {rows("places", L("Places"), "spawnpoint", L("Every place at this module or in this sector where something can lie."), at)}}};
    kinds.push_back(spot);

    auto scan = page("scaninfo", L("What a scan shows"), "gamestarts", "Search", "libraries/infounlocklist.xml");
    scan.sections = {
        {"infos", L("Known from"), "", {fixed(rows("infos", L("Known from"), "infos/info", L("How much of a station or ship has to be scanned until this is known."), {
            {.key = "type", .label = L("What"), .type = FieldType::Choice, .path = "@type", .help = L("What becomes known."),
             .choices = {{"name", L("Name")}, {"owner", L("Owner")}, {"production_products", L("Products")}, {"production_resources", L("Resources")}, {"production_rate", L("Output")},
                         {"production_time", L("Production time")}, {"consumption_rate", L("Consumption")}, {"operator_name", L("Name of the manager or pilot")}, {"operator_details", L("Skills of the manager or pilot")},
                         {"operator_commands", L("Orders")}, {"defence_level", L("Armament")}, {"defence_status", L("State of the armament")}, {"efficiency_type", L("Efficiency: from what")},
                         {"efficiency_amount", L("Efficiency: how much")}, {"equipment_mods", L("Modifications")}, {"storage_capacity", L("Size of the storage")}, {"storage_amounts", L("Amounts in storage")},
                         {"storage_warelist", L("Wares in storage")}, {"managed_ships", L("Subordinate ships")}, {"docked_ships", L("Docked ships")}, {"units_amount", L("Number of drones")},
                         {"units_capacity", L("Space for drones")}, {"units_details", L("Kinds of drones")}}},
            percent("percent", L("Scanned"), "@percent", L("How much of it has to be scanned."))}))}},
        {"levels", L("What a scanner can see"), "", {fixed(rows("levels", L("What a scanner can see"), "unlocks/secrecy", L("The secrecy level of a station, and how far a weaker scanner gets there."), {
            whole("level", L("Secrecy level"), "@level", L("The higher, the better the scanner has to be.")),
            rows("scans", L("With a weaker scanner"), "scan", L("Each scanner level sees at most so much."), {whole("scanner", L("Scanner level"), "@level", L("The level of the scanner software.")), percent("most", L("At most"), "@percent", L("So much of it can be scanned with it."))})}))}},
    };
    // (the last five name things the game does not have: infounlocklist.xml itself says they do nothing)
    scan.sections[0].fields[0].fixed_rows = [](const pugi::xml_node& n) { return !std::string_view(n.attribute("type").value()).starts_with("dummy_"); };
    kinds.push_back(scan);
}

void add_places(std::vector<EntityKind>& kinds) {
    auto sign = plain("adsign", L("Advertising signs"), L("Advertising signs"), "stations", "Image", "libraries/adsigns.xml", "/adsigns/type", "ref");
    sign.no_copy = true;
    sign.name_text = [](const pugi::xml_node& n, const auto&) { return std::string(std::string_view(n.attribute("ref").value()) == "highway" ? L("Signs at highways") : std::string_view(n.attribute("ref").value()) == "station" ? L("Signs at stations") : n.attribute("ref").value()); };
    const Field shown{.key = "macro", .label = L("Sign"), .type = FieldType::Choice, .path = "@macro", .help = L("The sign that is put up."), .found_in = "libraries/adsigns.xml|//adsign/@macro"};
    const auto ware = ref("ware", L("Ware"), "@ware", "ware", L("The ware it advertises.")), sort = ref("group", L("Ware group"), "@waregroup", "waregroup", L("The kind of goods it advertises."));
    sign.sections = {{"signs", L("Signs"), "", {rows("signs", L("Signs"), "adsign[@ware]", L("Which sign stands for which ware."), {ware, shown}),
                                                rows("groups", L("Ware groups"), "adsign[@waregroup]", L("Which sign stands for which kind of goods."), {sort, shown})}},
                     {"factions", L("Factions with signs of their own"), "", {rows("factions", L("Factions"), "faction", L("They put up other signs than the rest, or none."), {
                         ref("faction", L("Faction"), "@ref", "faction", L("Whose stations it is about.")), yes("any", L("Puts up signs"), "@adsigns", L("Off: none stand at its stations."), "true")})}}};
    kinds.push_back(sign);

    // each of them alone, below its place: what it looks like
    auto one = plain("sign", L("Sign"), L("Signs"), "stations", "Image", "libraries/adsigns.xml", "/adsigns/type/*");  // (below each place; the schema has nothing else there)
    one.id_of = [](const pugi::xml_node& n) {
        const std::string ware = n.attribute("ware").value();
        return std::string(n.parent().attribute("ref").value()) + "_" + (ware.empty() ? "group_" + std::string(n.attribute("waregroup").value()) : ware);
    };
    one.no_copy = true;  // (a ware has one; another one is added on the page of the place)
    one.group = "../@ref", one.under = "adsign", one.shows_macro = "@macro";
    one.name_text = [](const pugi::xml_node& n, const auto& named) { return n.attribute("ware") ? named("ware", n.attribute("ware").value()) : named("waregroup", n.attribute("waregroup").value()); };
    auto of_ware = ware, of_sort = sort;
    for (auto* f : {&of_ware, &of_sort}) f->readonly = f->if_there = true;
    one.sections = {{"general", L("General"), "", {of_ware, of_sort, shown}}};
    one.compare = {"macro"};
    kinds.push_back(one);

    auto prop = plain("prop", L("Furnishing"), L("Furnishings"), "stations", "Boxes", "libraries/props.xml", "/props/prop", "id");
    prop.sections = {
        {"general", L("General"), "", {
            ref("group", L("Drawn from"), "@group", "propgroup", L("The selection its things are drawn from.")),
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "category/@tags", .help = L("The kind of place it is put at: corner, vending machine, coffee machine and the like."),
             .choices = words({"corner", "interiorprops", "prop_coffeemachine", "prop_locker", "prop_vendingmachine"}), .bracketed = true},
            {.key = "macro", .label = L("Rooms"), .type = FieldType::Tags, .path = "category/@macro", .help = L("The rooms and docks it is meant for."), .bracketed = true},
            {.key = "flags", .label = L("Only where"), .type = FieldType::Tags, .path = "category/@flags", .help = L("What the station has to have for it, such as a shipyard or a faction representative."),
             .choices = words({"canbuildships", "canequipships", "cannotbuildships", "cannotequipships", "equipmentdock", "factionrepresentative"})}}},
        {"limits", L("Limits"), "", {rows("limits", L("Limits"), "limits/limit", L("Some things stand only so often in one place."), {
            text("macro", L("Object"), "@macro", L("The thing it is about.")), whole("most", L("At most"), "@object", L("How many of it one station or ship gets. 0: none."))})}},
    };
    prop.compare = {"group"};
    prop.group = "@group";  // (shown below the selection it is drawn from)
    prop.under = "propgroup";
    kinds.push_back(prop);

    auto props = plain("propgroup", L("Selection of furnishings"), L("Selections of furnishings"), "stations", "Boxes", "libraries/propgroups.xml", "/groups/group");
    props.sections = {{"things", L("Objects"), "", {rows("things", L("Objects"), "select", L("Each row is one place's draw."), {
        {.key = "macro", .label = L("One of these"), .type = FieldType::Tags, .path = "@macro", .help = L("One that stands there twice is drawn twice as often."), .bracketed = true}})}}};
    kinds.push_back(props);

    auto point = plain("targetpoint", L("Points on a model"), L("Points on models"), "stations", "Target", "libraries/targetpoints.xml", "/targetpoints/pointlist", "macro");
    point.id_of = [](const pugi::xml_node& n) {  // (a module has several lists, by what they are for)
        std::string id = n.attribute("macro").value();
        for (char c : std::string_view(n.attribute("tags").value())) id += c == ' ' ? '_' : c;
        return id;
    };
    point.no_copy = true;
    point.shows_macro = "@macro";
    point.name_text = [](const pugi::xml_node& n, const auto&) { return std::string(n.attribute("macro").value()); };
    std::vector<Field> spots{};
    place(spots, ".", L("Where it is, seen from the middle of the model."));
    for (auto& f : spots) f.path = f.path.substr(2);
    spots.push_back(number("r", L("Radius"), "@r", L("How large the point is."), "m"));
    point.sections = {{"general", L("General"), "", {{.key = "tags", .label = L("Used for"), .type = FieldType::Tags, .path = "@tags", .help = L("What the game uses the points for, and for ships of which size."),
                                                      .readonly = true}}},
                      {"points", L("Points"), "", {fixed(rows("points", L("Points"), "point", L("The points themselves."), spots))}}};
    point.sections[1].fields[0].columns[0].readonly = false;
    kinds.push_back(point);

    auto group = plain("stationgroup", L("Station selection"), L("Station selections"), "stations", "Boxes", "libraries/stationgroups.xml", "/groups/group");
    group.sections = {{"plans", L("Stations"), "", {rows("plans", L("Stations"), "select", L("One of these plans is built, by weight."), {
        ref("plan", L("Construction plan"), "@constructionplan", "stationplan", L("The plan the station is built by.")),
        [] {
            auto f = whole("weight", L("Weight"), "@weight", L("How often it is chosen, measured against the others."));
            f.share = true, f.fallback = "1";
            return f;
        }()})}}};
    kinds.push_back(group);
}

void add_ship_words(std::vector<EntityKind>& kinds) {
    auto fits = list("compatibility", L("Equipment family"), L("Equipment families"), "ships", "Plug", "libraries/equipmentcompatibilities.xml", "/compatibilitytypes/compatibilitytype");
    fits.sections = {{"general", L("General"), "", {name("name", L("Name"), "@name", L("What players read as its name."))}}};
    kinds.push_back(fits);

    auto purpose = list("purpose", L("Ship purpose"), L("Ship purposes"), "ships", "Flag", "libraries/purposes.xml", "/purposes/purpose");
    purpose.no_copy = true;  // (the program's own list)
    purpose.sections = {{"general", L("General"), "", {name("name", L("Name"), "@name", L("What players read as its name.")),
                         rows("icons", L("Symbols on the map"), "class", L("The sign on the map for ships of each size."), {
                             {.key = "size", .label = L("Size"), .type = FieldType::Choice, .path = "@ref", .help = L("Ships of this size."), .choices = {{"ship_xs", "XS"}, {"ship_s", "S"}, {"ship_m", "M"}, {"ship_l", "L"}, {"ship_xl", "XL"}}},
                             used("icon", L("Symbol"), "@icon", "libraries/purposes.xml|//class/@icon", L("What is shown."))})}}};
    kinds.push_back(purpose);

    auto job = list("assignment", L("Assignment"), L("Assignments"), "ships", "Tasks", "libraries/assignments.xml", "/assignments/assignment");
    job.no_copy = true;  // (what it makes ships do stands in the scripts, by its id)
    job.sections = {
        {"general", L("General"), "", {name("name", L("Name"), "@name", L("What players read as its name.")), name("description", L("Description"), "@description", L("What players read about it.")),
                                       {.key = "purposes", .label = L("Only ships for"), .type = FieldType::Tags, .path = "@purposes", .ref = "purpose", .help = L("The main tasks of the ships it is meant for. Empty: all.")}}},
        {"station", L("Under a station"), "", {{.key = "station_default", .label = L("Usual assignment"), .type = FieldType::Bool, .path = "station/@default", .help = L("Ships put under it get this one at first."), .within = "station"},
                                                 {.key = "masstraffic", .label = L("With small station traffic"), .type = FieldType::Bool, .path = "station/@masstraffic", .help = L("Whether the small craft around the station belong to it."), .within = "station"}}},
        {"ship", L("Under a ship"), "", {{.key = "ship_default", .label = L("Usual assignment"), .type = FieldType::Bool, .path = "ship/@default", .help = L("Ships put under it get this one at first."), .within = "ship"},
                                         {.key = "multiple", .label = L("Several groups"), .type = FieldType::Bool, .path = "ship/@multiple", .help = L("More than one group can have it."), .within = "ship"}}},
    };
    kinds.push_back(job);
}

void add_player(std::vector<EntityKind>& kinds) {
    auto stat = list("stat", L("Statistic"), L("Statistics"), "gamestarts", "Gauge", "libraries/stats.xml", "/stats/stat");
    const auto times = [] {
        return std::vector<Field>{ref("stat", L("Statistic"), "@stat", "stat", L("The one that gets the value.")), factor("multiplier", L("Factor"), "@multiplier", L("The value is multiplied by this first. Empty: as it is.")),
                                  number("divisor", L("Divided by"), "@divisor", L("The value is divided by this first. Empty: as it is."))};
    };
    stat.sections = {
        {"general", L("General"), "", {
            name("name", L("Name"), "@name", L("What players read in their statistics. Without a name it is not shown.")),
            text("comment", L("Comment"), "@comment", L("A note for modders. Players never see it.")),
            {.key = "units", .label = L("Unit"), .type = FieldType::Choice, .path = "@units", .help = L("How the number is shown."),
             .choices = {{"", L("Just the number")}, {"seconds", L("Time")}, {"credits", L("Credits")}, {"metres", L("Metres")}, {"kilometres", L("Kilometres")}, {"unixseconds", L("Date")}, {"named", L("Named values")}}},
            {.key = "datatype", .label = L("Kind of number"), .type = FieldType::Choice, .path = "@datatype", .help = L("Whole numbers, or numbers with decimals."),
             .choices = {{"", L("Usual")}, {"int", L("Whole")}, {"float", L("Decimal")}, {"double", L("Decimal, large")}}, .found_in = "libraries/stats.xml|/stats/stat/@datatype"},
            yes("secret", L("Hidden while empty"), "@secret", L("Players see it only once something was counted.")),
            yes("highest", L("Keeps the highest value"), "@highest", L("A lower value does not replace it.")),
            yes("account", L("Across all games"), "@account", L("Counted for the player, not for a single savegame.")),
        }},
        {"passes", L("Passed on"), "", {rows("addto", L("Added to"), "addto", L("What it grows by, others grow by as well."), times()), rows("copyto", L("Copied to"), "copyto", L("Its value is written into others as well."), times())}},
        {"ranks", L("Ranks"), "", {rows("mapto", L("Sets others"), "mapto", L("While it lies in a range, another statistic gets a fixed value: so points become a rank."), {
                                        ref("stat", L("Statistic"), "@stat", "stat", L("The one that gets the value.")), any("min", L("From"), "@min", L("From this value on.")), any("max", L("Below"), "@max", L("Up to, but not including this value.")),
                                        any("value", L("Gets the value"), "@value", L("What the other statistic is set to."))}, true),
                                   rows("names", L("Named values"), "namedvalue", L("Words shown instead of the number, such as the name of a rank."), {
                                        number("value", L("Value"), "@value", L("The number that gets the word.")), name("name", L("Name"), "@name", L("What players read instead of the number."))})}},
        {"achievement", L("Achievement"), "", {whole("unlock", L("Reached at"), "achievement/@unlock", L("The achievement of the same name is reached with this value.")),
                                               whole("progress", L("Progress shown every"), "achievement/@progressstep", L("Players are told how far they are each time so much more was counted. Empty: never."))}},
    };
    kinds.push_back(stat);

    auto quotas = page("missionquota", L("How many missions are offered"), "missions", "Quest", "libraries/quotas.xml");
    quotas.sections = {{"offers", L("Mission offers"), "", {
        whole("zonelimit", L("Per zone, at most"), "offers/@zonelimit", L("So many missions are on offer in one zone at most.")),
        rows("offers", L("Kinds of missions"), "offers/offer", L("The kinds of missions that are on offer, and how often."), {
            {.key = "type", .label = L("Kind"), .type = FieldType::Choice, .path = "@type", .help = L("The kind of mission."), .found_in = "libraries/quotas.xml|//offer/@type"},
            [] {
                auto f = whole("weight", L("Weight"), "@weight", L("How often it is chosen, measured against the others."));
                f.share = true;
                return f;
            }(),
            whole("zonelimit", L("Per zone, at most"), "@zonelimit", L("So many of this kind in one zone at most. Empty: no limit of its own."))})}}};
    kinds.push_back(quotas);

    auto clothes = plain("clothingmod", L("Clothing colour"), L("Clothing colours"), "characters", "Paint", "libraries/clothingmods.xml", "/clothingmods/clothing", "ware");
    clothes.name_text = [](const pugi::xml_node& m, const auto& named) { return named("item", m.attribute("ware").value()); };
    const auto change = [](const char* key, const char* label, const char* path, const char* help, double most = kAny) {
        auto f = any(key, label, path, help);
        f.percent = true, f.min = -1, f.max = most, f.fallback = "0";
        return f;
    };
    const auto colour = [](const char* key, const char* label, const char* path) {
        auto f = number(key, label, path, L("The colour of the pattern."));
        f.max = 255;
        return f;
    };
    clothes.sections = {
        {"general", L("Colour"), "", {
            {.key = "quality", .label = L("Quality"), .type = FieldType::Choice, .path = "@quality", .help = L("How rare it is told to be."), .choices = {{"1", L("Basic")}, {"2", L("Enhanced")}, {"3", L("Exceptional")}}},
            [] {
                auto f = number("hue", L("Hue"), "@hue", L("Turns the colours of the cloth around the colour wheel."), L("°"));
                f.max = 360, f.bar = true;
                return f;
            }(),
            change("saturation", L("Saturation"), "@saturation", L("Above 0 the colours get stronger, at -100 % grey.")),
            change("brightness", L("Brightness"), "@brightness", L("Above 0 lighter, below 0 darker.")),
            change("metal", L("Metallic"), "@metal", L("Above 0 it shines more like metal."), 1), change("smooth", L("Smoothness"), "@smooth", L("Above 0 it reflects more sharply."), 1)}},
        {"pattern", L("Pattern"), "", {
            text("pattern", L("Picture"), "@pattern", L("Laid over the cloth in the colour below.")), colour("red", L("Red"), "@red"), colour("green", L("Green"), "@green"), colour("blue", L("Blue"), "@blue"),
            number("scale", L("Scale"), "@scale", L("How large the pattern is.")), number("strength", L("Strength"), "@strength", L("How clearly the pattern is seen.")),
            number("sharpness", L("Sharpness"), "@sharpness", L("How sharp the edges of the pattern are.")), yes("invert", L("Inverted"), "@invert", L("The pattern colours what it left free, and the other way round."))}},
    };
    clothes.compare = {"quality", "hue"};
    kinds.push_back(clothes);
}

void add_menus(std::vector<EntityKind>& kinds) {
    auto start = page("startmenu", L("Start menu"), "gamestarts", "Home", "libraries/startmenu.xml");
    start.holds_others = true;
    start.sections = {{"general", L("General"), "", {used("default", L("Background"), "background/@default", "libraries/startmenu.xml|/startmenu/background/scene/@cutscene", L("What the start menu shows until the player picks another in the settings."))}}};
    kinds.push_back(start);

    auto scene = plain("startscene", L("Start menu background"), L("Start menu backgrounds"), "gamestarts", "Image", "libraries/startmenu.xml", "/startmenu/background/scene", "cutscene");
    scene.sections = {
        {"general", L("General"), "", {ref("music", L("Music"), "@music", "music", L("What plays in the start menu.")),
                                       used("sky", L("Sky"), "cluster/@background", "libraries/startmenu.xml|//cluster/@background", L("The sky behind the scene.")),
                                       ref("paint", L("Paint"), "paintmod/@default", "paint", L("How the ship in it is painted."), true)}},
        {"regions", L("Fog and dust"), "", {rows("regions", L("Regions"), "regions/region", L("Regions that lie around the scene."), [] {
            std::vector<Field> f{text("region", L("Region"), "@name", L("The region's name in the game's files."))};
            place(f, "position", L("Where it lies, seen from the middle."));
            return f;
        }())}},
        {"unlock", L("Only after"), "", {rows("unlock", L("Only after"), "unlock/userdata", L("Players can pick it once they have reached this. None: from the start."), {
            text("ref", L("What was reached"), "@ref", L("The note the game keeps for the player.")), text("value", L("Value"), "@value", L("What has to stand in the note."))})}},
    };
    scene.compare = {"music"};
    kinds.push_back(scene);

    auto news = plain("news", L("News"), L("News"), "interface", "Notes", "libraries/news.xml", "/news/item", "id");
    news.name = "@text";
    news.sections = {
        {"general", L("General"), "", {name("text", L("Text"), "@text", L("What the start menu announces.")), used("icon", L("Picture"), "@icon", "libraries/news.xml|/news/item/@icon", L("The picture beside it.")),
                                       share("chance", L("Chance"), "@chance", L("How likely it is shown.")), text("extension", L("About the extension"), "@extension", L("The folder of the extension it is about."))}},
        {"links", L("Where it leads"), "", {fixed(rows("links", L("Where it leads"), "source", L("What opens on a click, by the shop the game was bought at."), {
            {.key = "type", .label = L("Shop"), .type = FieldType::Choice, .path = "@type", .help = L("Where the game was bought."), .choices = {{"default", "Steam"}, {"gog", "GOG"}}}, text("value", L("Goes to"), "@value", L("The number of the page at Steam, or an address."))}))}},
    };
    kinds.push_back(news);

    auto note = list("notification", L("Notification"), L("Notifications"), "interface", "Chat", "libraries/notificationtypes.xml", "/notificationtypes/notification");
    note.no_copy = true;  // (scripts and the program show them by their ids)
    note.sections = {{"general", L("General"), "", {name("name", L("Name"), "@name", L("What players read in the settings for notifications.")), name("description", L("Description"), "@description", L("The tooltip in those settings.")),
                                                    {.key = "category", .label = L("Kind"), .type = FieldType::Choice, .path = "@category", .help = L("Whether someone calls, someone asks for orders, or a line is shown."),
                                                     .choices = {{"npc_info", L("Someone reports")}, {"npc_interactive", L("Someone asks what to do")}, {"ticker", L("Line of text")}}},
                                                    yes("default", L("On at first"), "@default", L("Players can still change it in the settings."), "true")}}};
    note.compare = {"category", "default"};
    kinds.push_back(note);

    auto chapter = list("chapter", L("Story chapter"), L("Story chapters"), "gamestarts", "Story", "libraries/chapters.xml", "/categories/category");
    chapter.sections = {{"general", L("General"), "", {name("name", L("Name"), "@name", L("The heading of the chapter.")), whole("group", L("Group"), "@group", L("Which chapters belong together.")),
                                                       text("teamware", L("Ware of the team"), "@teamware", L("The ware that belongs to the chapter.")), yes("highlight", L("Highlighted"), "@highlight", L("Stands out from the others.")),
                                                       {.key = "progressmode", .label = L("Progress"), .type = FieldType::Choice, .path = "@progressmode", .help = L("How the progress is told."), .choices = {{"", L("Usual")}, {"count", L("As a number")}}}}}};
    kinds.push_back(chapter);

    auto emote = plain("emote", L("Gesture"), L("Gestures"), "characters", "PersonWalking", "libraries/emotedb.xml", "/emotes/emote");
    emote.sections = {{"general", L("General"), "", {text("animation", L("Animation"), "animation/@ref", L("The movement that is played.")), yes("facial", L("Only the face"), "@facial", L("The body goes on with what it does."))}}};
    kinds.push_back(emote);
}

}  // namespace

void add_detail_kinds(std::vector<EntityKind>& kinds) {
    add_people(kinds);
    add_finds(kinds);
    add_places(kinds);
    add_ship_words(kinds);
    add_player(kinds);
    add_menus(kinds);
}

}  // namespace x4
