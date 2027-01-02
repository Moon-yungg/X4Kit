// What the player does with whole worlds and powers, and the numbers the game goes by everywhere: terraforming, diplomacy, the
// picked values of libraries/parameters.xml. docs/ENTITIES.md, "Terraforming, diplomacy, rules of the game"
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

#include "entities.h"
#include "x4/diplomacy_event.h"

namespace x4 {

namespace {

EntityKind list(const char* id, const char* label, const char* plural, const char* area, const char* glyph, const char* file, const char* rows) {
    EntityKind k;
    k.id = id, k.label = label, k.plural = plural, k.area = area, k.glyph = glyph, k.file = file, k.rows = rows;
    return k;
}

Field number(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .unit = unit, .help = help, .min = 0};
}

Field whole(const char* key, const char* label, const char* path, const char* unit = "", const char* help = "") {
    auto f = number(key, label, path, unit, help);
    f.type = FieldType::Integer;
    return f;
}

// a share, 1 in the file is all of it; `most` above 1: a factor
Field share(const char* key, const char* label, const char* path, const char* help = "", double most = 1) {
    auto f = number(key, label, path, "", help);
    f.percent = true, f.max = most, f.bar = most == 1;
    return f;
}

Field factor(const char* key, const char* label, const char* path, const char* help = "") {
    return share(key, label, path, help, std::numeric_limits<double>::infinity());
}

Field chance(const char* key, const char* label, const char* path, const char* help = "") {
    auto f = whole(key, label, path, "%", help);
    f.max = 100, f.bar = true;
    return f;
}

Field name(const char* key, const char* label, const char* path, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Name, .path = path, .help = help};
}

// libraries/diplomacy.xml, ship/bonuses/curves: points of a curve, its input and the bonus there
Field ship_curve(const char* key, const char* label, const char* points, const char* input, const char* help) {
    return {.key = key, .label = label, .type = FieldType::Rows, .path = std::string("ship/bonuses/curves/") + points, .help = help,
            .columns = {number("position", input, "@position"), share("value", L("Bonus"), "@value")}};
}

// The limit of warming stands twice in a world's step: for the projects handed out at once, and in a table for gases that come later
void warm_later(pugi::xml_node world, const std::string& value) {
    auto setup = world.child("actions").child("do_if");
    for (auto n : setup.children("set_value"))
        if (std::string_view(n.attribute("name").value()).starts_with("$GlobalWarmingLimitTable")) {
            auto exact = n.attribute("exact") ? n.attribute("exact") : n.append_attribute("exact");
            if (value.empty() && std::string_view(n.attribute("comment").value()) == "X4Kit") setup.remove_child(n);
            else exact = value.empty() ? "null" : value.c_str();
            return;
        }
    const auto begin = setup.child("initialise_terraforming");
    if (value.empty() || !begin) return;
    auto n = setup.insert_child_after("set_value", begin);
    n.append_attribute("name") = ("$GlobalWarmingLimitTable.{" + std::string(begin.attribute("cluster").value()) + "}").c_str();
    n.append_attribute("exact") = value.c_str();
    n.append_attribute("comment") = "X4Kit";
}

Field yes(const char* key, const char* label, const char* path, const char* fallback, const char* help = "") {
    return {.key = key, .label = label, .type = FieldType::Bool, .path = path, .help = help, .fallback = fallback};
}

Field or_else(Field f, const char* fallback) {
    f.fallback = fallback;
    return f;
}

Field any(Field f) {  // below 0, too
    f.min = -std::numeric_limits<double>::infinity();
    return f;
}

Field stat_ref(const char* key, const char* label) {
    return {.key = key, .label = label, .type = FieldType::Ref, .path = "@stat", .ref = "terraformingstat"};
}

Field cost_wares(const char* path) {
    return {.key = "wares", .label = L("Wares"), .type = FieldType::Rows, .path = path,
            .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "item"},
                        or_else(whole("amount", L("Amount"), "@amount"), "1")}};
}

const std::vector<FieldChoice>& risks() {
    static const std::vector<FieldChoice> all = {{"none", L("None")}, {"low", L("Low")}, {"medium", L("Medium")}, {"high", L("High")}, {"veryhigh", L("Very high")}};
    return all;
}

// --- a copied project is on offer wherever the original is: the scripts give each world its list ----------------------------

const char* offer_attribute(const pugi::xml_node& n) {
    const std::string_view tag = n.name();
    return tag == "add_terraforming_project" || tag == "add_terraforming_event" ? "id" : tag == "append_to_list" ? "exact" : nullptr;
}

void offers_of(const pugi::xml_node& in, std::string_view id, std::vector<pugi::xml_node>& out) {
    const std::string text = "'" + std::string(id) + "'";
    for (auto n : in.children()) {
        if (auto a = offer_attribute(n); a && text == n.attribute(a).value()) out.push_back(n);
        offers_of(n, id, out);
    }
}

bool join_offers(pugi::xml_document& script, std::string_view from, std::string_view to) {
    std::vector<pugi::xml_node> found;
    offers_of(script, from, found);
    const std::string text = "'" + std::string(to) + "'";
    for (auto n : found) n.parent().insert_copy_after(n, n).attribute(offer_attribute(n)).set_value(text.c_str());
    return !found.empty();
}

bool leave_offers(pugi::xml_document& script, const pugi::xml_document&, std::string_view id) {
    std::vector<pugi::xml_node> found;
    offers_of(script, id, found);
    for (auto n : found) n.parent().remove_child(n);
    return !found.empty();
}

void add_terraforming(std::vector<EntityKind>& kinds) {
    constexpr const char* kFile = "libraries/terraforming.xml";
    auto group = list("terraforminggroup", L("Project group"), L("Project groups"), "", "Planet", kFile, "/terraforming/projectgroups/projectgroup");
    group.lookup = true;
    kinds.push_back(group);

    auto project = list("terraforming", L("Terraforming project"), L("Terraforming projects"), "universe", "Planet", kFile, "/terraforming/projects/project");
    project.description = "@description";
    project.group = "@group";
    project.join_scripts = join_offers;
    project.leave_scripts = leave_offers;
    project.order["project"] = {"conditions", "effects", "sideeffects", "rebates", "resources", "deliveries", "removedprojects", "blockedprojects", "blockedgroups"};
    project.sections = {
        {"general", L("General"), "", {
            name("name", L("Name"), "@name"), name("description", L("Description"), "@description"),
            {.key = "group", .label = L("Group"), .type = FieldType::Ref, .path = "@group", .ref = "terraforminggroup", .help = L("The heading it stands under in the terraforming menu.")},
            or_else(number("duration", L("Duration"), "@duration", L("s"), L("From the last delivery until it takes effect.")), "0"),
            {.key = "cooldown", .label = L("Possible again after"), .type = FieldType::Number, .path = "@repeatcooldown", .unit = L("s"),
             .help = L("0: again at once. -1 or empty: only once."), .fallback = "-1", .min = -1},
            or_else(chance("chance", L("Chance of success"), "@chance", L("Empty: it always succeeds.")), "100"),
            {.key = "research", .label = L("Needs research"), .type = FieldType::Ref, .path = "@research", .ref = "research", .help = L("What must be researched before it can be started."), .optional = true},
            yes("resilient", L("Safe from setbacks"), "@resilient", "false", L("Side effects of other projects do not throw it back.")),
            yes("showalways", L("Always shown"), "@showalways", "false", L("Only for events: they stand in the menu even when their conditions are not met.")),
            whole("version", L("Version"), "@version", "", L("Raise it by one when you change the project: a savegame that already knows it takes the change only then.")),
        }},
        {"cost", L("Costs"), "", {
            number("price", L("Price"), "resources/@price", L("Cr"), L("With a scale below, the price is this number times what the scale names.")),
            {.key = "pricescale", .label = L("Price grows with"), .type = FieldType::Choice, .path = "resources/@pricescale",
             .choices = {{"", L("Nothing")}, {"absolute", L("Nothing")}, {"population", L("The world's population")}, {"playeraccount", L("The player's money")}}},
            whole("maxprice", L("Highest price"), "resources/@maxprice", L("Cr"), L("Only counts when the price grows with something.")),
            whole("payout", L("Pays back"), "resources/@payout", "%", L("What the player gets when it succeeds, as a part of the price. 150: half as much again. Empty: nothing.")),
            whole("minwares", L("Kinds of wares drawn, at least"), "resources/@minwares", "", L("The project then asks for only some of the wares below. Empty: for all of them.")),
            whole("maxwares", L("Kinds of wares drawn, at most"), "resources/@maxwares", "", L("The project then asks for only some of the wares below. Empty: for all of them.")),
        }},
        {"wares", L("Wares to deliver"), "rows", {
            {.key = "wares", .label = L("Wares to deliver"), .type = FieldType::Rows, .path = "resources/ware",
             .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"},
                         or_else(whole("amount", L("Amount"), "@amount"), "1")}},
        }},
        {"ships", L("Drones that bring it down"), "rows", {
            {.key = "ships", .label = L("Drones that bring it down"), .type = FieldType::Rows, .path = "deliveries/ship",
             .help = L("They are built for the project at the player's headquarters and carry the wares to the planet."), .repeats = true,
             .columns = {{.key = "macro", .label = L("Ship"), .type = FieldType::Ref, .path = "@macro", .ref = "ship", .ref_by = "component/@ref"},
                         or_else(whole("amount", L("Amount"), "@amount"), "1"),
                         number("time", L("Construction time each"), "@buildduration", L("s"))}},
        }},
        {"conditions", L("Only possible when"), "rows", {
            {.key = "conditions", .label = L("Only possible when"), .type = FieldType::Rows, .path = "conditions/condition",
             .help = L("Levels are the coloured steps of a value in the menu, counted from 0. Amounts are for values without steps, such as the population."), .repeats = true,
             .columns = {stat_ref("stat", L("Value")), any(whole("min", L("Level, at least"), "@min")), any(whole("max", L("Level, at most"), "@max")),
                         {.key = "minvalue", .label = L("Amount, at least"), .path = "@minvalue"}, {.key = "maxvalue", .label = L("Amount, at most"), .path = "@maxvalue"}}},
        }},
        {"effects", L("Changes the world"), "rows", {
            {.key = "effects", .label = L("Changes the world"), .type = FieldType::Rows, .path = "effects/effect", .repeats = true,
             .columns = {stat_ref("stat", L("Value")), any(whole("change", L("Change"), "@change")),
                         any(whole("min", L("Not below"), "@min")), any(whole("max", L("Not above"), "@max")),
                         any(whole("value", L("Set to"), "@value", "", L("Only counts without a change.")))}},
        }},
        {"sideeffects", L("Side effects"), "rows", {
            {.key = "sideeffects", .label = L("Side effects"), .type = FieldType::Rows, .path = "sideeffects/sideeffect", .help = L("What may happen while it runs."), .repeats = true,
             .columns = {{.key = "project", .label = L("Then needs project"), .type = FieldType::Ref, .path = "@project", .ref = "terraforming"},
                         chance("chance", L("Chance"), "@chance"), whole("setback", L("Progress lost"), "@setback", "%")}},
        }},
        {"rebates", L("Makes wares cheaper"), "rows", {
            {.key = "rebates", .label = L("Makes wares cheaper"), .type = FieldType::Rows, .path = "rebates/rebate",
             .help = L("Later projects on this world need less of these goods."), .repeats = true,
             .columns = {{.key = "group", .label = L("Ware group"), .type = FieldType::Ref, .path = "@waregroup", .ref = "waregroup"},
                         {.key = "ware", .label = L("Or one ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware", .optional = true},
                         whole("value", L("Rebate"), "@value", "%")}},
        }},
        {"others", L("Other projects"), "rows", {
            {.key = "removes", .label = L("Takes away"), .type = FieldType::Rows, .path = "removedprojects/project", .help = L("These projects are gone once it succeeds."),
             .columns = {{.key = "project", .label = L("Takes away"), .type = FieldType::Ref, .path = "@id", .ref = "terraforming"}}},
            {.key = "blocks", .label = L("Blocks"), .type = FieldType::Rows, .path = "blockedprojects/project", .help = L("These projects have to wait until it is done."),
             .columns = {{.key = "project", .label = L("Blocks"), .type = FieldType::Ref, .path = "@id", .ref = "terraforming"}}},
        }},
    };
    project.compare = {"group", "price", "duration", "cooldown", "chance"};
    kinds.push_back(project);

    // The worlds themselves stand in the game's script: per world one step sets its values and hands out its projects
    auto world = list("terraformingworld", L("World to terraform"), L("Worlds to terraform"), "universe", "Planet", "md/terraforming.xml", "//cues[cue/actions/do_if/initialise_terraforming]/cue");
    world.id_attribute = "name";
    world.name = "";
    world.no_copy = true;
    world.accept = [](const pugi::xml_node& c) { return static_cast<bool>(c.child("actions").child("do_if").child("initialise_terraforming")); };
    world.name_text = [](const pugi::xml_node& c, const std::function<std::string(const char*, std::string_view)>& name) {
        const std::string_view macro = c.child("actions").child("do_if").child("find_cluster").attribute("macro").value();
        if (!macro.starts_with("macro.")) return std::string();
        const std::string_view written = c.child("actions").child("do_if").child("find_cluster").attribute("comment").value();
        std::string id(macro.substr(6));
        // (X4Kit's own worlds say beside it how the map writes the macro: terraform_world.cpp)
        if (written.size() == id.size() && std::ranges::equal(written, id, [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); })) id = written;
        const auto as_written = name("cluster", id);
        return as_written != id ? as_written : name("cluster", "C" + id.substr(1));  // (scripts write names small, the map does not)
    };
    const auto packet = [](const char* key, const char* label, const char* param) {
        return Field{.key = key, .label = label, .path = std::string("actions/do_if/run_actions[@ref='SetupGeneralProjects']/param[@name='") + param + "']/@value",
                     .within = "actions/do_if/run_actions[@ref='SetupGeneralProjects']"};
    };
    auto energy = packet("energy", L("Power plant"), "EnergyProject");
    energy.type = FieldType::Ref, energy.ref = "terraforming", energy.quoted = true;
    auto warming = packet("warming", L("Greenhouse gas warms up to"), "GlobalWarmingLimit");
    warming.type = FieldType::Integer, warming.min = 0, warming.max = 10;
    warming.with_value = [](pugi::xml_node c, const std::string& value, const GameFs&, const AssetIndex&) { warm_later(c, value); };
    auto nature = packet("biosphere", L("With plants and animals"), "Biosphere");
    nature.type = FieldType::Bool, nature.fallback = "true";
    const auto offer = [](const char* key, const char* label, const char* attribute) {
        return Field{.key = key, .label = label, .type = FieldType::Name, .path = std::string("cues/cue/actions/create_offer/") + attribute, .within = "cues/cue/actions/create_offer"};
    };
    // these stand only in the worlds X4Kit made; the game's missions ask for several things, each in its own steps
    const auto own = [](Field f, const char* ending) {
        const std::string at = std::string("actions/do_if/set_value[@name$='") + ending + "']";
        f.path = at + "/@exact", f.within = at;
        // (a set_value without a value counts as 1)
        f.with_value = [](pugi::xml_node, const std::string& value, const GameFs&, const AssetIndex&) {
            if (value.empty()) throw MessageError({L("This needs a value: the mission reads it."), {}});
        };
        return f;
    };
    world.sections = {
        {"mission", L("Mission"), "", {
            offer("mission", L("Name of the mission"), "@name"), offer("mission_text", L("Description"), "@description"),
            own({.key = "goal", .label = L("Complete with project"), .type = FieldType::Ref, .ref = "terraforming", .quoted = true}, "_Goal"),
            own(whole("people", L("Complete with people"), ""), "_HousingTargetAmount"),
            own(whole("reward", L("Reward"), "", L("Cr")), "_Reward"),
        }},
        {"stats", L("The world at the beginning"), "rows", {
            {.key = "stats", .label = L("The world at the beginning"), .type = FieldType::Rows, .path = "actions/do_if/set_terraforming_stat", .along = "cluster",
             .columns = {{.key = "stat", .label = L("Value"), .type = FieldType::Ref, .path = "@id", .ref = "terraformingstat", .quoted = true},
                         {.key = "value", .label = L("At the beginning"), .path = "@value"}}},
        }},
        {"projects", L("Projects of its own"), "rows", {
            {.key = "projects", .label = L("Projects of its own"), .type = FieldType::Rows, .path = "actions/do_if/add_terraforming_project", .along = "cluster",
             .columns = {{.key = "project", .label = L("Project"), .type = FieldType::Ref, .path = "@id", .ref = "terraforming", .quoted = true}}},
        }},
        {"packet", L("Projects most worlds have"), "", {energy, warming, nature}},
    };
    kinds.push_back(world);

    auto stat = list("terraformingstat", L("Value of a world"), L("Values of worlds"), "universe", "Planet", kFile, "/terraforming/stats/stat");
    stat.icon = "@icon";
    stat.no_copy = true;
    stat.sections = {
        {"general", L("General"), "", {
            name("name", L("Name"), "@name"),
            whole("default", L("Usual value"), "@default", "", L("What the game assumes for a world that does not say.")),
        }},
        {"ranges", L("Steps"), "rows", {
            {.key = "ranges", .label = L("Steps"), .type = FieldType::Rows, .path = "range",
             .help = L("Each step reaches from the one before to its last value and has a colour in the menu."),
             .fixed_rows = [](const pugi::xml_node&) { return true; },
             .columns = {{.key = "end", .label = L("Up to"), .path = "@end", .readonly = true},
                         name("description", L("Description"), "@description"),
                         yes("habitable", L("Habitable"), "@habitable", "true"),
                         {.key = "r", .label = L("Red"), .type = FieldType::Integer, .path = "@r", .min = 0, .max = 255},
                         {.key = "g", .label = L("Green"), .type = FieldType::Integer, .path = "@g", .min = 0, .max = 255},
                         {.key = "b", .label = L("Blue"), .type = FieldType::Integer, .path = "@b", .min = 0, .max = 255}}},
        }},
    };
    kinds.push_back(stat);
}

// an answer's part in how its event ends: on its own page and beside the event's other answers
Field answer_weight() {
    auto f = or_else(whole("weight", L("Weight"), "success/@weight", "", L("How likely this becomes the outcome by itself, compared to the event's other answers.")), "100");
    f.min = 0;  // (the game counts less as 0)
    return f;
}
Field answer_bonus() {
    return {.key = "bonus", .label = L("Extra weight when chosen"), .path = "success/@selectionweightbonus",
            .help = L("Added to the weight when the player supports this answer, more with a better agent. “guaranteed”: then it always happens."), .fallback = "20",
            .with_value = [](pugi::xml_node, const std::string& value, const GameFs&, const AssetIndex&) {
                if (value != "guaranteed" && value.find_first_not_of("0123456789") != std::string::npos)
                    throw MessageError({L("%1 is no weight: a whole number from 0, or “guaranteed”."), {value}});
            }};
}
Field answer_relation() {
    return {.key = "relation", .label = L("Relation of the two factions afterwards"), .type = FieldType::Number, .path = "relation/@value",
            .help = L("How the two factions of the event stand to each other when this is the outcome."), .min = -1, .max = 1, .standing = true};
}

void add_diplomacy(std::vector<EntityKind>& kinds) {
    constexpr const char* kFile = "libraries/diplomacy.xml";
    auto action = list("diplomacyaction", L("Diplomatic action"), L("Diplomatic actions"), "factions", "People", kFile, "/diplomacy/actions/action");
    action.description = "@description";
    // what one does stands in md/diplomacy.xml, by its id: a copy does the same, by the numbers of its own
    action.join_scripts = join_action_scripts, action.leave_scripts = leave_action_scripts;
    action.copied = [](pugi::xml_node a) {
        // (the last ones of the game are shown and hidden by its story, by name; the others once the embassy stands, from a list that runs only once)
        const std::string_view id = a.attribute("id").value();
        if (id.starts_with("enable_") || id.starts_with("disable_")) throw MessageError({L("This one belongs to the game's story, which shows and hides it: it cannot be copied."), {}});
        if (auto h = a.attribute("hidden")) h.set_value("false");
    };
    action.group_of = [](const pugi::xml_node& a) {
        const std::string_view c = a.attribute("category").value();
        return c == "negotiation" ? L("Negotiation") : c == "espionage" ? L("Espionage") : c == "interference" ? L("Interference") : L("Other");
    };
    action.sections = {
        {"general", L("General"), "", {
            name("name", L("Name"), "@name"), name("short", L("Short description"), "@shortdescription"), name("description", L("Description"), "@description"),
            yes("unique", L("Only one at a time"), "@unique", "false"),
        }},
        {"cost", L("Costs"), "", {
            whole("money", L("Money"), "cost/@money", L("Cr")), whole("influence", L("Influence"), "cost/@influence"),
            number("money_factor", L("Dearer with much influence"), "cost/@maxinfluencefactor", "", L("How many times the price it costs at most, for a player with the highest influence. Empty: always the same.")),
        }},
        {"wares", L("Wares it takes"), "rows", {cost_wares("cost/wares/ware")}},
        {"course", L("Course"), "", {
            number("duration", L("Duration"), "time/@duration", L("s")), number("cooldown", L("Possible again after"), "time/@cooldown", L("s")),
            number("time_factor", L("Longer with much influence"), "time/@maxinfluencefactor", "", L("How many times as long it takes at most, for a player with the highest influence. Empty: always the same.")),
            or_else(chance("chance", L("Chance of success"), "success/@chance"), "100"),
            {.key = "risk", .label = L("Risk for the agent"), .type = FieldType::Choice, .path = "agent/@risk", .choices = risks()},
            whole("experience", L("Recommended experience"), "agent/@experience", "", L("The experience an agent should have for it.")),
            {.key = "agent", .label = L("Kind of agent"), .type = FieldType::Choice, .path = "agent/@type", .choices = {{"negotiation", L("Negotiation")}, {"espionage", L("Espionage")}}},
        }},
        {"reward", L("Reward"), "", {
            whole("reward_influence", L("Influence gained"), "reward/@influence"), name("reward_text", L("Reward in the menu"), "reward/@text"),
            name("success_text", L("Text after a success"), "success/@text"), name("failure_text", L("Text after a failure"), "failure/@text"),
        }},
    };
    action.compare = {"money", "influence", "duration", "cooldown", "chance", "risk"};
    kinds.push_back(action);

    auto event = list("diplomacyevent", L("Diplomatic event"), L("Diplomatic events"), "factions", "People", kFile, "/diplomacy/events/event");
    event.description = "@description";
    event.no_copy = true;
    event.holds_others = true;
    event.leave_scripts = leave_event_draw;
    event.sections = {{"general", L("General"), "", {
        name("name", L("Name"), "@name"), name("short", L("Short description"), "@shortdescription"), name("description", L("Description"), "@description"),
        number("duration", L("Duration"), "@duration", L("s"), L("How long the player has to take part.")),
    }},
    // which answer comes out is drawn among all of them (docs/ENTITIES.md, "How a diplomatic event ends"): side by side here
    {"outcomes", L("How it ends"), "outcomes", {
        {.key = "answers", .label = L("How it ends"), .type = FieldType::Rows, .path = "options/option", .help = L("The game draws one answer: the higher its weight, the likelier. The weights do not have to add up to 100."),
         .fixed_rows = [](const pugi::xml_node&) { return true; },
         .columns = {{.key = "id", .label = L("Id"), .path = "@id", .readonly = true},
                     {.key = "name", .label = L("Answer"), .type = FieldType::Name, .path = "@name", .readonly = true},
                     answer_weight(), answer_bonus(), answer_relation(),
                     {.key = "money", .label = L("Money"), .type = FieldType::Integer, .path = "cost/@money", .unit = L("Cr"), .readonly = true},
                     {.key = "influence", .label = L("Influence"), .type = FieldType::Integer, .path = "cost/@influence", .readonly = true}}},
    }}};
    event.compare = {"duration"};
    kinds.push_back(event);

    // (deeper than one parent, hence the *)
    auto option = list("diplomacyoption", L("Answer to an event"), L("Answers to events"), "factions", "People", kFile, "/diplomacy/events/event/options/*");
    option.description = "@description";
    option.no_copy = true;
    option.group = "../../@id";
    option.under = "diplomacyevent";
    // Three events name their answers alike (neutral_trade_dispute_...): one that is not called after its event says whose it is
    option.id_of = [](const pugi::xml_node& row) {
        const std::string id = row.attribute("id").value(), of = row.parent().parent().attribute("id").value();
        return id.empty() || of.empty() || id.starts_with(of) ? id : of + "/" + id;
    };
    option.sections = {
        {"general", L("General"), "", {
            name("name", L("Name"), "@name"), name("description", L("Description"), "@description"),
            {.key = "event", .label = L("Event"), .type = FieldType::Ref, .path = "../../@id", .ref = "diplomacyevent", .readonly = true},
        }},
        {"cost", L("Costs"), "", {
            whole("money", L("Money"), "cost/@money", L("Cr")), whole("influence", L("Influence"), "cost/@influence"),
            {.key = "risk", .label = L("Risk for the agent"), .type = FieldType::Choice, .path = "agent/@risk", .choices = risks()},
        }},
        {"wares", L("Wares it takes"), "rows", {cost_wares("cost/wares/ware")}},
        {"outcome", L("Outcome"), "outcome", {
            answer_weight(), answer_bonus(), answer_relation(),
            name("conclusion", L("What happened"), "conclusion/@text"), name("result", L("Result in the menu"), "result/@text"),
        }},
    };
    option.compare = {"money", "influence", "risk", "weight", "relation"};
    kinds.push_back(option);

    auto gift = list("diplomacygift", L("Gift"), L("Gifts"), "factions", "People", kFile, "/diplomacy/gifts/gift");
    gift.id_attribute = "ware";
    gift.name = "";
    gift.name_text = [](const pugi::xml_node& g, const auto& name) { return name("item", g.attribute("ware").value()); };
    gift.no_copy = true;
    gift.sections = {
        {"general", L("General"), "", {
            {.key = "factions", .label = L("Welcome to"), .type = FieldType::Tags, .path = "@faction", .ref = "faction", .help = L("These factions like it, and the ones below. For all others it does harm."), .bracketed = true},
            any(whole("positive", L("Chance when welcome"), "@positive", "%", L("Added to an action's chance of success. Empty: the usual value from “Rules of diplomacy”."))),
            any(whole("negative", L("Chance when not welcome"), "@negative", "%", L("Added to an action's chance of success. Empty: the usual value from “Rules of diplomacy”."))),
        }},
        {"more", L("Also welcome to"), "rows", {
            {.key = "more", .label = L("Also welcome to"), .type = FieldType::Rows, .path = "faction",
             .columns = {{.key = "factions", .label = L("Factions"), .type = FieldType::Tags, .path = "@faction", .ref = "faction", .bracketed = true}}},
        }},
    };
    kinds.push_back(gift);

    auto rules = list("diplomacyrules", L("Rules of diplomacy"), L("Rules of diplomacy"), "factions", "Settings", kFile, "/*");
    rules.only = "diplomacy";
    rules.name = "";
    rules.name_text = [](const pugi::xml_node&, const auto&) { return std::string("{1001,11204}"); };  // "Diplomacy"
    rules.no_copy = true;
    rules.holds_others = true;
    rules.sections = {
        {"gifts", L("Gifts"), "", {
            any(whole("gift_positive", L("Chance when welcome"), "gifts/defaults/@positive", "%")), any(whole("gift_negative", L("Chance when not welcome"), "gifts/defaults/@negative", "%")),
        }},
        {"ships", L("Ships that help an agent"), "", {
            share("ship_faster", L("Shortens actions by, at most"), "ship/bonuses/actions/@maxdurationreduction"),
            factor("ship_longer", L("Lengthens useful actions to, at most"), "ship/bonuses/actions/@maxdurationbenefitincrease", L("For actions that are better the longer they last.")),
        }},
        {"ship_dps", L("Help by firepower"), "rows", {ship_curve("ship_dps", L("Help by firepower"), "dpscurve/dps", L("Damage per second"), L("How much a ship's firepower helps, from this value on."))}},
        {"ship_prestige", L("Help by prestige"), "rows", {ship_curve("ship_prestige", L("Help by prestige"), "prestigecurve/prestige", L("Prestige"), L("How much a ship's prestige helps, from this value on."))}},
        {"ship_speed", L("Help by speed"), "rows", {ship_curve("ship_speed", L("Help by speed"), "speedcurve/speed", L("Travel speed [m/s]"), L("How much a ship's highest speed with travel drive helps, from this value on."))}},
        {"curve", L("Dearer with more influence"), "rows", {
            {.key = "curve", .label = L("Dearer with more influence"), .type = FieldType::Rows, .path = "influencecostcurve/influence",
             .fixed_rows = [](const pugi::xml_node&) { return true; },
             .columns = {{.key = "position", .label = L("Influence"), .path = "@position", .readonly = true}, number("value", L("Factor"), "@value")}},
        }},
        {"levels", L("Experience of agents"), "rows", {
            {.key = "levels", .label = L("Experience of agents"), .type = FieldType::Rows, .path = "experience/level", .help = L("What the game calls an agent from this much experience on."),
             .fixed_rows = [](const pugi::xml_node&) { return true; },
             .columns = {whole("from", L("From experience"), "@value", "", L("The lowest level begins at 0.")), name("name", L("Name"), "@name")}},
        }},
        {"ranks", L("Ranks of agents"), "rows", {
            {.key = "ranks", .label = L("Ranks of agents"), .type = FieldType::Rows, .path = "rank/level",
             .fixed_rows = [](const pugi::xml_node&) { return true; },
             .columns = {{.key = "from", .label = L("From experience"), .path = "@value", .readonly = true}, name("name", L("Name"), "@name"),
                         factor("bonus", L("Weight of chosen answers"), "@eventbonus")}},
        }},
    };
    kinds.push_back(rules);
}

// Picked of the 2600 values of libraries/parameters.xml: what players notice and modders ask for. The rest are looks, cameras,
// curves of the controls and docking distances
void add_game_rules(std::vector<EntityKind>& kinds) {
    auto rules = list("gamerules", L("Rules of the game"), L("Rules of the game"), "gamestarts", "Settings", "libraries/parameters.xml", "/*");
    rules.only = "parameters";
    rules.name = "";
    rules.name_text = [](const pugi::xml_node&, const auto&) { return std::string("{1001,2613}"); };  // "Game Settings"
    rules.no_copy = true;
    rules.holds_others = true;
    rules.sections = {
        {"economy", L("Economy"), "", {
            factor("production", L("Number of factories at the start"), "god/factor/@production", L("Multiplies how many factories a new game sets up.")),
            factor("ship_profit", L("Profit on ships sold"), "economy/prices/build/@shipsalefactor", L("What shipyards add to the price of the wares in a ship.")),
            whole("builder_fee", L("Fee of a construction vessel"), "economy/prices/builder/@fee", L("Cr")),
            factor("illegal_price", L("Price of illegal wares"), "economy/illegalwares/@pricemodifier"),
            number("reservation_player", L("Reservations of the player last"), "economy/reservation/@player", L("s")),
            number("reservation_trade", L("Reservations of others last"), "economy/reservation/@trade", L("s")),
            number("subscription", L("Trade offers stay known for"), "economy/subscriptiondurations/@base", L("s")),
        }},
        {"stations", L("Stations"), "", {
            number("margin", L("Space between stations"), "building/@margin", L("m"), L("How far the outer edges of two stations have to be apart.")),
            number("plot_price", L("Building plot, per km³"), "building/plot/@baseprice", L("Cr"), L("The base price; gates, highways, stations and population nearby raise it.")),
            share("station_scrap_min", L("Station recycled, at least"), "building/recycling/station/resources/@min", L("The part of its wares that comes back.")),
            share("station_scrap_max", L("Station recycled, at most"), "building/recycling/station/resources/@max", L("The part of its wares that comes back.")),
            share("ship_scrap_min", L("Ship recycled, at least"), "building/recycling/ship/resources/@min", L("The part of its wares that comes back.")),
            share("ship_scrap_max", L("Ship recycled, at most"), "building/recycling/ship/resources/@max", L("The part of its wares that comes back.")),
        }},
        {"workforce", L("Workforce"), "", {
            number("growth_interval", L("Grows every"), "workforce/growth/@interval", L("s")),
            number("growth_rate", L("Workers added each time"), "workforce/growth/@rate", "", L("More come with a large population and much living space.")),
            number("bonus_duration", L("Its bonus lasts"), "workforce/bonus/@duration", L("s")),
        }},
        {"mining", L("Mining"), "", {
            factor("mining_turret", L("Mining damage of turrets"), "mining/damagefactors/@turret"),
            factor("mining_weapon", L("Mining damage of fixed weapons"), "mining/damagefactors/@weapon"),
            factor("mining_ship", L("Speed of miners at work"), "mining/speedfactors/@ship"),
            factor("mining_unit", L("Speed of mining drones"), "mining/speedfactors/@unit"),
            number("rich_chance", L("Rich asteroids"), "drop/asteroid/yield/@richchance", "%"),
        }},
        {"loot", L("Loot of destroyed ships"), "", {
            share("loot_chance_min", L("Chance per ware, at least"), "drop/base/chance/@min"), share("loot_chance_max", L("Chance per ware, at most"), "drop/base/chance/@max"),
            share("loot_part_min", L("Part of the cargo, at least"), "drop/base/percentage/@min"), share("loot_part_max", L("Part of the cargo, at most"), "drop/base/percentage/@max"),
            number("loot_time_min", L("Stays, at least"), "drop/timeout/@min", L("s")), number("loot_time_max", L("Stays, at most"), "drop/timeout/@max", L("s")),
            number("magnet_range", L("Range of the loot magnet"), "lootmagnet/@range", L("m")), number("magnet_speed", L("Pull of the loot magnet, at most"), "lootmagnet/@maxspeed", L("m/s")),
        }},
        {"equip", L("Equipment of other ships"), "", {
            share("equip_level", L("Quality of the equipment"), "loadout/@level", L("For ships the game equips without being told how well.")),
            share("equip_variation", L("Spread of the quality"), "loadout/@variation"),
            share("mod_chance", L("Chance of a modification"), "equipmentmod/@chance"),
            share("mod_drop", L("Modification parts left behind"), "equipmentmod/@drop"),
            share("mod_recovery", L("Parts back when a modification is taken off"), "equipmentmod/@recovery"),
        }},
        {"flight", L("Flight"), "", {
            number("max_speed", L("Highest speed of all"), "spaceflight/@maxspeed", L("m/s")),
            number("highway_min", L("Highway, slowest"), "spaceflight/localhighway/@minspeed", L("m/s")), number("highway_max", L("Highway, fastest"), "spaceflight/localhighway/@maxspeed", L("m/s")),
            number("super_exit", L("Speed after a superhighway"), "spaceflight/superhighway/@exitspeed", L("m/s")),
            number("scan_range", L("Range of the long-range scan"), "longrangescan/scan/@range", L("m")), number("scan_speed", L("Speed of the long-range scan"), "longrangescan/scan/@speed", L("m/s")),
        }},
        {"combat", L("Combat"), "", {
            number("heat_penalty", L("Slower cooling with several weapons"), "combat/heat/@coolingpenalty", "", L("0: each weapon cools as fast as if it were alone.")),
            number("travel_recover", L("Travel drive back after"), "combat/traveldrivestability/@interrupttime", L("s"), L("After hits have stopped it.")),
            number("attack_distance", L("Fighters turn away at"), "aicombat/attackrun/@distance", L("m"), L("How far from a large ship an attack run may end at most.")),
            number("attack_speed", L("Fighters' speed in an attack run"), "aicombat/attackrun/@maxspeed", L("m/s"), L("Against large ships.")),
        }},
        {"unseen", L("Combat the player does not see"), "", {
            share("unseen_hit", L("Hit chance of everyone"), "lowattentioncombat/attack/@hitchance", L("Lower: these fights last longer.")),
            factor("unseen_turret", L("Damage of turrets"), "lowattentioncombat/attack/@turretfactor"),
            factor("unseen_laser", L("Damage of guns"), "lowattentioncombat/attack/@laserweaponfactor"), factor("unseen_missile", L("Missile damage"), "lowattentioncombat/attack/@missileweaponfactor"),
            share("unseen_turret_fires", L("Turrets that fire"), "lowattentioncombat/attack/@turretfirechance"),
            share("unseen_station_fires", L("Turrets of stations that fire"), "lowattentioncombat/attack/@moduleturretchance", L("The others count as out of sight behind the station.")),
            factor("unseen_bullet", L("Hits of guns"), "lowattentioncombat/attack/@bullethitfactor"), factor("unseen_beam", L("Hits of beams"), "lowattentioncombat/attack/@beamhitfactor"),
            factor("unseen_dumb", L("Hits of unguided missiles"), "lowattentioncombat/attack/@missilehitfactor"), factor("unseen_guided", L("Hits of guided missiles"), "lowattentioncombat/attack/@guidedmissilehitfactor"),
            // (the schema says "how much is negated"; the game multiplies with it for L and XL ships: 4f44f0)
            factor("unseen_capital", L("Turret damage to large ships"), "lowattentioncombat/defence/@capshipfactor", L("Lower: large ships last longer.")),
        }},
        {"missions", L("Missions"), "", {
            yes("mission_limit_on", L("Limit accepted missions"), "missions/@limitenabled", "false"),
            whole("mission_limit", L("Missions at the same time"), "missions/@limit"),
        }},
    };
    kinds.push_back(rules);
}

}  // namespace

void add_world_rule_kinds(std::vector<EntityKind>& kinds) {
    add_terraforming(kinds);
    add_diplomacy(kinds);
    add_game_rules(kinds);
}

}  // namespace x4
