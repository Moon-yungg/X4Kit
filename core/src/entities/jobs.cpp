// Jobs: the ships the game keeps flying for each faction (libraries/jobs.xml)
#include "entities.h"
#include <map>
#include <cctype>
#include <algorithm>

namespace x4 {

namespace {

const std::vector<FieldChoice> kSizes = {{"ship_s", L("Small (S)")}, {"ship_m", L("Medium (M)")}, {"ship_l", L("Large (L)")},
                                         {"ship_xl", L("Very large (XL)")}};

Field tag_list(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Tags, .path = path, .help = help, .bracketed = true};
}

Field faction_ref(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = path, .ref = "faction", .help = help};
}

Field count(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Integer, .path = path, .help = help, .min = 0};
}

Field on_off(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Bool, .path = path, .help = help};
}

}  // namespace

void add_job_kinds(std::vector<EntityKind>& kinds) {
    EntityKind job;
    job.id = "job";
    job.label = L("Job");
    job.plural = L("Jobs");
    job.area = "jobs";
    job.glyph = "Timer";
    job.file = "libraries/jobs.xml";
    job.rows = "/jobs/job";
    job.group = "category/@faction";
    // civilian mass traffic and the dummy job have no ship to describe
    job.accept = [](const pugi::xml_node& j) { return static_cast<bool>(j.child("ship")); };
    job.sections = {
        {"general", L("General"), "", {
            {.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
            {.key = "faction", .label = L("Faction"), .type = FieldType::Ref, .path = "category/@faction", .ref = "faction",
             .twins = {"ship_faction", "ship_owner", "location_faction"}, .help = L("The faction that gives the job.")},
            {.key = "order", .label = L("Task"), .type = FieldType::Choice, .path = "orders/order/@order",
             .choices = {{"TradeRoutine", L("Trade")}, {"Middleman", L("Trade between stations")}, {"MiningRoutine", L("Mine resources")},
                         {"Patrol", L("Patrol")}, {"Escort", L("Escort")}, {"Police", L("Police patrol")}, {"Recon", L("Scout")},
                         {"Plunder", L("Plunder")}, {"FindBuildTasks", L("Build stations")}, {"SupplyFleet", L("Supply a fleet")},
                         {"DeployStaticDefenseStrategy", L("Place defences")}, {"SalvageRoutine", L("Collect scrap")},
                         {"MoveWait", L("Fly there and wait")}}},
            {.key = "basket", .label = L("Wares"), .type = FieldType::Ref, .path = "basket/@basket", .ref = "basket",
             .help = L("What the ships trade, mine or carry.")},
            on_off("disabled", L("Switched off"), "@disabled", L("The game creates no ships for this job.")),
            {.key = "startactive", .label = L("Active from the start"), .type = FieldType::Bool, .path = "@startactive", .fallback = "true"},
        }},
        {"quota", L("Number of ships"), "", {
            count("quota_galaxy", L("In the whole galaxy"), "quota/@galaxy"),
            count("quota_maxgalaxy", L("At most in the galaxy"), "quota/@maxgalaxy"),
            count("quota_cluster", L("Per cluster"), "quota/@cluster"),
            count("quota_sector", L("Per sector"), "quota/@sector"),
            count("quota_zone", L("Per zone"), "quota/@zone"),
            {.key = "quota_station", .label = L("Per station"), .type = FieldType::Integer, .path = "quota/@station", .min = 0, .if_there = true},
            count("quota_wing", L("Ships per wing"), "quota/@wing"),
            count("quota_variation", L("Random variation"), "quota/@variation"),
            {.key = "friendgroup", .label = L("Counted together with"), .path = "@friendgroup",
             .help = L("Jobs with the same word here share their limits: the ships of one count for the others, too."), .since = 900},
        }},
        {"ship", L("Which ship"), "", {
            faction_ref("ship_faction", L("Ship design of"), "ship/select/@faction", L("Whose ships are used. Usually the same faction as above.")),
            faction_ref("ship_owner", L("Owner"), "ship/owner/@exact", L("Whom the ships belong to. Usually the same faction as above.")),
            {.key = "ship_size", .label = L("Size"), .type = FieldType::Choice, .path = "ship/select/@size", .choices = kSizes},
            tag_list("ship_tags", L("Kind of ship"), "ship/select/@tags", L("The ship must have all of these tags, e.g. military, fighter.")),
            {.key = "loadout_min", .label = L("Equipment, at least"), .type = FieldType::Number, .path = "ship/loadout/level/@min",
             .help = L("0 is the weakest equipment, 1 the best."), .min = 0, .max = 1, .until = 899},
            {.key = "loadout_max", .label = L("Equipment, at most"), .type = FieldType::Number, .path = "ship/loadout/level/@max",
             .help = L("0 is the weakest equipment, 1 the best."), .min = 0, .max = 1, .until = 899},
            {.key = "loadout_exact", .label = L("Equipment, exactly"), .type = FieldType::Number, .path = "ship/loadout/level/@exact",
             .help = L("0 is the weakest equipment, 1 the best."), .min = 0, .max = 1, .until = 899},
            {.key = "loadout_variation", .label = L("Equipment variation"), .type = FieldType::Number, .path = "ship/loadout/variation/@exact",
             .help = L("How much the equipment may stray from that level, 0 to 1."), .min = 0, .max = 1, .until = 899},
            {.key = "quantity", .label = L("Amount of equipment"), .type = FieldType::Number, .path = "ship/loadout/quantity/@exact",
             .help = L("0 leaves the slots empty, 1 fills them all."), .min = 0, .max = 1, .since = 900},
            {.key = "quantity_variation", .label = L("Variation of the amount"), .type = FieldType::Number, .path = "ship/loadout/quantity/variation/@exact",
             .help = L("How much the amount may stray from the value above, 0 to 1."), .min = 0, .max = 1, .since = 900},
            {.key = "quality", .label = L("Quality of the equipment"), .type = FieldType::Number, .path = "ship/loadout/quality/@exact",
             .help = L("0 is the weakest equipment, 1 the best."), .min = 0, .max = 1, .since = 900},
            {.key = "quality_variation", .label = L("Variation of the quality"), .type = FieldType::Number, .path = "ship/loadout/quality/variation/@exact",
             .help = L("How much the quality may stray from the value above, 0 to 1."), .min = 0, .max = 1, .since = 900},
        }},
        // (only where the job has some: which wares they are stands beside it)
        {"cargo", L("Cargo at the start"), "stats", {
            {.key = "cargo_min", .label = L("Filled at least"), .type = FieldType::Integer, .path = "ship/cargo/wares/fillpercent/@min", .unit = L("%"), .min = 0, .max = 100},
            {.key = "cargo_max", .label = L("Filled at most"), .type = FieldType::Integer, .path = "ship/cargo/wares/fillpercent/@max", .unit = L("%"), .min = 0, .max = 100},
            on_off("cargo_multiple", L("All wares of the list"), "ship/cargo/wares/@multiple", L("Off: one of them at random.")),
        }},
        {"location", L("Where"), "place", {
            {.key = "location_class", .label = L("Area"), .type = FieldType::Choice, .path = "location/@class",
             .choices = {{"galaxy", L("Galaxy")}, {"cluster", L("Cluster")}, {"sector", L("Sector")}, {"zone", L("Zone")},
                         {"station", L("Station")}, {"habitation", L("Habitat")}, {"dockarea", L("Dock")}, {"pier", L("Pier")},
                         {"storage", L("Storage")}}},
            {.key = "location_macro", .label = L("Place"), .type = FieldType::Ref, .path = "location/@macro", .ref = "sector"},
            faction_ref("location_faction", L("In space of"), "location/@faction"),
            {.key = "location_comparison", .label = L("Relation to it"), .type = FieldType::Choice, .path = "location/@comparison",
             .choices = {{"ge", L("At least")}, {"exact", L("Exactly")}, {"lt", L("Less than")}, {"le", L("At most")}, {"not", L("Not")}}},
            {.key = "location_relation", .label = L("Standing"), .type = FieldType::Choice, .path = "location/@relation",
             .choices = {{"self", L("Own space")}, {"ally", L("Allied")}, {"friend", L("Friendly")}, {"neutral", L("Neutral")}}},
            {.key = "match_extension", .label = L("Only where its own mod or DLC is"), .type = FieldType::Bool, .path = "location/@matchextension",
             .help = L("On, as always when nothing is set: only sectors from the same mod or DLC as this entry, or of the base game if it is from there. Off for a mod's ships in sectors of the game."), .fallback = "true"},
            {.key = "location_race", .label = L("Space of the people"), .type = FieldType::Ref, .path = "location/@factionrace", .ref = "race",
             .help = L("Only in sectors whose owner is of this race. Empty: of any."), .optional = true},
            {.key = "location_basket", .label = L("Resources there"), .type = FieldType::Ref, .path = "location/@regionbasket", .ref = "basket"},
            tag_list("location_tags", L("Only sectors tagged"), "location/@tags"),
            tag_list("location_excluded", L("Not in sectors tagged"), "location/@excludedtags"),
            {.key = "location_stationfaction", .label = L("Near stations of"), .type = FieldType::Tags, .path = "location/@stationfaction", .ref = "faction", .bracketed = true},
            tag_list("location_stationtype", L("Kind of those stations"), "location/@stationtype", L("E.g. wharf, shipyard or tradingstation.")),
            {.key = "location_police", .label = L("Where the police is"), .type = FieldType::Tags, .path = "location/@policefaction", .ref = "faction", .bracketed = true},
        }},
        {"behaviour", L("Behaviour"), "", {
            on_off("shipyard", L("Built at shipyards"), "environment/@buildatshipyard", L("Off: the ships appear without being built.")),
            on_off("preferbuilding", L("Built from the very start"), "environment/@preferbuilding", L("Off: the first ships of a new game appear in space.")),
            on_off("at_gate", L("Appear at a gate"), "environment/@gate", L("The ships come in through a gate instead of appearing anywhere in the sector.")),
            {.key = "encounters", .label = L("Encounters"), .type = FieldType::Text, .path = "encounters/@id",
             .help = L("The player encounters these ships take part in, e.g. lone_miner.")},
            {.key = "rebuild", .label = L("Replaced when lost"), .type = FieldType::Bool, .path = "modifiers/@rebuild", .fallback = "true"},
            on_off("commandeerable", L("The faction may reassign them"), "modifiers/@commandeerable"),
            on_off("subordinate", L("Only as escort of another job"), "modifiers/@subordinate"),
            {.key = "interval", .label = L("Time between new ships"), .type = FieldType::Number, .path = "time/@interval", .unit = L("s"), .min = 0},
            {.key = "start", .label = L("First ships after"), .type = FieldType::Number, .path = "time/@start", .unit = L("s"), .min = 0},
        }},
        {"params", L("Task settings"), "taskparams", {
            {.key = "params", .label = L("Task settings"), .type = FieldType::Rows, .path = "orders/order/param",
             .columns = {{.key = "name", .label = L("Setting"), .path = "@name"}, {.key = "value", .label = L("Value"), .path = "@value"}}},
        }},
        {"subordinates", L("Escorts"), "rows", {
            {.key = "subordinates", .label = L("Escorts"), .type = FieldType::Rows, .path = "subordinates/subordinate",
             .columns = {{.key = "job", .label = L("Job"), .type = FieldType::Ref, .path = "@job", .ref = "job"},
                         {.key = "assignment", .label = L("Assignment"), .type = FieldType::Choice, .path = "@assignment",
                          .choices = {{"", L("not set")}, {"attack", L("Attack")}, {"defence", L("Defence")}, {"supplyfleet", L("Supply a fleet")}}},
                         {.key = "group", .label = L("Fleet group"), .type = FieldType::Integer, .path = "@group", .min = 0}}},
        }},
        {"tags", L("Category"), "", {
            tag_list("tags", L("Tags"), "category/@tags", L("How the faction finds this job when it plans.")),
            {.key = "size", .label = L("Size"), .type = FieldType::Choice, .path = "category/@size", .choices = kSizes},
        }},
    };
    job.compare = {"faction", "ship_size", "quota_galaxy", "quota_maxgalaxy", "quota_cluster", "quota_sector", "quota_wing", "disabled"};
    kinds.push_back(job);

    EntityKind traffic;
    traffic.id = "traffic";
    traffic.label = L("Civilian traffic");
    traffic.plural = L("Civilian traffic");
    traffic.area = "jobs";
    traffic.glyph = "Ship";
    traffic.file = "libraries/jobs.xml";
    traffic.rows = "/jobs/job";
    traffic.group = "location/@factionrace";
    traffic.accept = [](const pugi::xml_node& j) { return static_cast<bool>(j.child("masstraffic")); };
    traffic.sections = {
        {"general", L("General"), "", {
            {.key = "ships", .label = L("Ships"), .type = FieldType::Ref, .path = "masstraffic/@ref", .ref = "trafficships",
             .help = L("The group of ships and pilots that fly here.")},
            {.key = "task", .label = L("Task"), .type = FieldType::Choice, .path = "task/@task",
             .choices = {{"masstraffic.generic", L("Fly about")}, {"masstraffic.police", L("Police patrol")}}},
            {.key = "owner", .label = L("Owner"), .type = FieldType::Choice, .path = "masstraffic/owner/@exact",
             .choices = {{"", L("As the ships say")}, {"faction.criminal", L("Criminals")}, {"faction.civilian", L("Civilians")}}},
            on_off("disabled", L("Switched off"), "@disabled", L("The game creates no ships for this job.")),
        }},
        {"quota", L("Number of ships"), "", {
            count("quota_sector", L("Per sector"), "quota/@sector"),
            count("quota_zone", L("Per zone"), "quota/@zone"),
            count("quota_station", L("Per place"), "quota/@station", L("Per station, or per habitat, dock or whatever the place below is.")),
            {.key = "respawndelay", .label = L("Replaced after"), .type = FieldType::Number, .path = "masstraffic/@respawndelay", .unit = L("s"), .min = 0},
            {.key = "relaunchdelay", .label = L("Takes off again after"), .type = FieldType::Number, .path = "masstraffic/@relaunchdelay", .unit = L("s"), .min = 0},
        }},
        {"location", L("Where"), "", {
            {.key = "location_class", .label = L("Around"), .type = FieldType::Choice, .path = "location/@class",
             .choices = {{"sector", L("Sector")}, {"zone", L("Zone")}, {"station", L("Station")}, {"habitation", L("Habitat")}, {"dockarea", L("Dock")},
                         {"pier", L("Pier")}, {"storage", L("Storage")}, {"production", L("Production")}, {"buildmodule", L("Construction bay")},
                         {"defencemodule", L("Defence module")}}},
            {.key = "location_race", .label = L("Space of the people"), .type = FieldType::Ref, .path = "location/@factionrace", .ref = "race"},
            {.key = "location_factions", .label = L("In space of"), .type = FieldType::Tags, .path = "location/@faction", .ref = "faction", .bracketed = true},
            faction_ref("location_police", L("Policed by"), "location/@policefaction"),
            {.key = "location_macro", .label = L("Only at the module"), .type = FieldType::Ref, .path = "location/@macro", .ref = "module", .ref_by = "component/@ref", .optional = true},
        }},
    };
    traffic.compare = {"ships", "task", "quota_sector", "quota_zone", "respawndelay"};
    kinds.push_back(traffic);

    EntityKind ships;
    ships.id = "trafficships";
    ships.label = L("Ship group");
    ships.plural = L("Ship groups");
    ships.glyph = "Ship";
    ships.lookup = true;
    ships.file = "libraries/ships.xml";
    ships.rows = "/ships/ship";
    ships.name = "";
    ships.accept = [](const pugi::xml_node& s) { return std::string_view(s.attribute("id").value()).starts_with("masstraffic_"); };
    kinds.push_back(ships);
}

namespace {

// "[trader, container]", "trader" -> lower-case words
std::vector<std::string> words_of(std::string_view list) {
    std::vector<std::string> out;
    std::string word;
    for (char c : list) {
        if (c == '[' || c == ']' || c == ',' || c == ' ' || c == '\t') {
            if (!word.empty()) out.push_back(std::move(word)), word.clear();
        } else {
            word += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    if (!word.empty()) out.push_back(std::move(word));
    return out;
}

}  // namespace

std::vector<JobShip> job_ships(const pugi::xml_document& ships, const pugi::xml_document& groups, std::string_view faction,
                               std::string_view tags, std::string_view size) {
    const auto wanted = words_of(tags);
    const auto who = words_of(faction);
    std::string want_size;
    for (char c : size) want_size += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    std::map<std::string, std::vector<std::pair<std::string, int>>> members;  // group -> macros
    for (auto g : groups.document_element().children("group"))
        for (auto s : g.children("select"))
            members[g.attribute("name").value()].emplace_back(s.attribute("macro").value(), std::max(1, s.attribute("weight").as_int(1)));
    std::vector<JobShip> out;
    for (auto ship : ships.document_element().children("ship")) {
        auto cat = ship.child("category");
        const auto have = words_of(cat.attribute("tags").value());
        if (!std::all_of(wanted.begin(), wanted.end(), [&](auto& w) { return std::find(have.begin(), have.end(), w) != have.end(); })) continue;
        const auto factions = words_of(cat.attribute("faction").value());
        if (!who.empty() && !factions.empty() &&
            !std::any_of(who.begin(), who.end(), [&](auto& f) { return std::find(factions.begin(), factions.end(), f) != factions.end(); }))
            continue;
        std::string sz;
        for (char c : std::string_view(cat.attribute("size").value())) sz += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!want_size.empty() && !sz.empty() && sz != want_size) continue;
        const std::string group = ship.attribute("group").value();
        if (auto it = members.find(group); it != members.end())
            for (auto& [macro, weight] : it->second) out.push_back({macro, group, ship.attribute("id").value(), weight});
    }
    return out;
}

}  // namespace x4

