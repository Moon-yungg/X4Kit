// The universe: clusters and sectors (libraries/mapdefaults.xml), what can be mined (region_definitions.xml), and where
// a cluster lies on the map (galaxy.xml)
#include <string>

#include "entities.h"

namespace x4 {

namespace {

std::string lower_name(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

// "Zone002_Cluster_37_Sector001_macro" stands for the sector it lies in; the libraries mix the case of these names. The X4 Sector Creator's:
// pre_zo_c001_s001_z001_macro in pre_se_c001_s001_macro
std::string sector_of(std::string_view macro) {
    auto s = lower_name(macro);
    if (auto zone = s.find("_zo_c"); zone != std::string::npos) {
        if (auto end = s.rfind("_z"); end > zone) s.replace(end, std::string::npos, "_macro");
        return s.replace(zone, 4, "_se_");
    }
    if (auto at = s.find("cluster_"); at != std::string::npos && s.find("_sector", at) != std::string::npos) s.erase(0, at);
    return s;
}


// the conditions of a place, with the limits of its schema (libraries.xsd): sunlight to 20 times the normal, the others a part of the whole
Field sunlight(const char* help) {
    return {.key = "sunlight", .label = L("Sunlight"), .type = FieldType::Number, .path = "properties/area/@sunlight", .help = help, .min = 0, .max = 20, .percent = true};
}
Field share(const char* key, const char* label, const char* path, const char* help) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .help = help, .min = 0, .max = 1, .percent = true, .bar = true};
}

EntityKind place(const char* id, const char* label, const char* plural, const char* glyph) {
    EntityKind k;
    k.id = id;
    k.label = label;
    k.plural = plural;
    k.area = "universe";
    k.no_copy = true;
    k.glyph = glyph;
    k.file = "libraries/mapdefaults.xml";
    k.rows = "/defaults/dataset";
    k.id_attribute = "macro";
    k.name = "properties/identification/@name";
    k.description = "properties/identification/@description";
    k.order = {{"properties", {"boundaries", "identification", "resources", "resourceareas", "resourcebounds", "sounds", "area", "backgroundcolor", "system", "worlds", "access", "map"}},
               {"resourcebounds", {"center", "max"}}};
    return k;
}

}  // namespace

MapPlace map_place_of(const pugi::xml_node& d) {
    const auto macro = lower_name(d.attribute("macro").value());
    if (macro.starts_with("demo_") || macro.starts_with("timelines_")) return MapPlace::None;
    if (macro.find("_sector") != std::string::npos || macro.find("_se_c") != std::string::npos) return MapPlace::Sector;
    if (macro.find("cluster") != std::string::npos || macro.find("_cl_c") != std::string::npos) return MapPlace::Cluster;
    // named in a way of its own: only sectors have light, only the two of them a picture in the encyclopedia
    const auto p = d.child("properties");
    if (p.child("area").attribute("sunlight")) return MapPlace::Sector;
    return p.child("identification").attribute("image") ? MapPlace::Cluster : MapPlace::None;
}

std::string cluster_of_sector(std::string_view macro) {
    const auto s = lower_name(macro);
    if (const auto at = s.find("_se_c"); at != std::string::npos) {  // (one in a cluster of the game: pre_se_cluster_01_s001_macro)
        const auto end = s.rfind("_s");
        if (end <= at + 4 || s.compare(at, 12, "_se_cluster_") == 0) return {};
        const std::string name(macro);
        return name.substr(0, at) + (name[at + 1] == 'S' ? "_CL_" : "_cl_") + name.substr(at + 4, end - at - 4) + "_macro";
    }
    const auto at = s.find("_sector");
    return at == std::string::npos ? std::string() : std::string(macro.substr(0, at)) + "_macro";
}

// what the game's own sectors are tagged; the schema names none
std::vector<FieldChoice> sector_tags() {
    return words({"allowrandomanomaly", "noaggressivespawn", "anarchy", "boronborder", "boroncore", "boronpirate"});
}

void add_universe_kinds(std::vector<EntityKind>& kinds) {
    const Field name{.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "properties/identification/@name"};
    const Field description{.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "properties/identification/@description"};

    auto sector = place("sector", L("Sector"), L("Sectors"), "Planet");
    sector.under = "cluster";
    sector.accept = [](const pugi::xml_node& d) { return map_place_of(d) == MapPlace::Sector; };
    // since 9.00 what can be mined belongs to the sector; the id names all four sides of an area (regionyields.xml)
    const std::vector<FieldChoice> steps = {{"verylow", L("Very low")}, {"low", L("Low")}, {"medium", L("Medium")}, {"high", L("High")}, {"veryhigh", L("Very high")}};
    sector.sections = {
        {"general", L("General"), "", {name, description,
            {.key = "music", .label = L("Music"), .type = FieldType::Ref, .path = "properties/sounds/music/@ref", .ref = "music",
             .help = L("Plays in this sector. Empty: the music of the cluster."), .optional = true},
        }},
        {"resources", L("Resources"), "rows", {
            {.key = "resourceareas", .label = L("Resources"), .type = FieldType::Rows, .path = "properties/resourceareas/resourcearea",
             .help = L("The game spreads these areas over the sector. One that is mined empty comes back at another place."), .repeats = true,
             .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ref#1", .ref = "ware"},
                         {.key = "amount", .label = L("How many areas"), .type = FieldType::Integer, .path = "@amount", .fallback = "1", .min = 1},
                         {.key = "yield", .label = L("Yield"), .type = FieldType::Choice, .path = "@ref#2", .fallback = "medium", .choices = steps,
                          .found_in = "libraries/regionyields.xml|/regionyields/yields/yield/@id"},
                         {.key = "size", .label = L("Size"), .type = FieldType::Choice, .path = "@ref#0", .fallback = "sphere_small",
                          .choices = {{"sphere_tiny", L("Tiny")}, {"sphere_small", L("Small")}, {"sphere_medium", L("Medium")}, {"sphere_large", L("Large")}, {"sphere_huge", L("Huge")}},
                          .found_in = "libraries/regionyields.xml|/regionyields/boundaries/boundary/@id"},
                         {.key = "speed", .label = L("Mining speed"), .type = FieldType::Choice, .path = "@ref#3", .fallback = "average",
                          .choices = {{"veryslow", L("Very slow")}, {"slow", L("Slow")}, {"average", L("Average")}, {"fast", L("Fast")}, {"veryfast", L("Very fast")}},
                          .found_in = "libraries/regionyields.xml|/regionyields/gatherspeeds/gatherspeed/@id"}}},
        }, 900},
        {"bounds", L("Where the resources lie"), "", {
            {.key = "bounds_x", .label = L("East and west, up to"), .type = FieldType::Number, .path = "properties/resourcebounds/max/@x", .unit = L("m"),
             .help = L("Half the length of the box the areas may lie in. Empty: the game decides."), .min = 0},
            {.key = "bounds_y", .label = L("Up and down, up to"), .type = FieldType::Number, .path = "properties/resourcebounds/max/@y", .unit = L("m"), .min = 0},
            {.key = "bounds_z", .label = L("North and south, up to"), .type = FieldType::Number, .path = "properties/resourcebounds/max/@z", .unit = L("m"), .min = 0},
            {.key = "centre_x", .label = L("Middle: east"), .type = FieldType::Number, .path = "properties/resourcebounds/center/@x", .unit = L("m")},
            {.key = "centre_y", .label = L("Middle: height"), .type = FieldType::Number, .path = "properties/resourcebounds/center/@y", .unit = L("m")},
            {.key = "centre_z", .label = L("Middle: north"), .type = FieldType::Number, .path = "properties/resourcebounds/center/@z", .unit = L("m")},
        }, 900},
        {"area", L("Conditions"), "", {
            sunlight(L("How much energy solar power plants make here; 100 % is normal. Empty: the value of the cluster.")),
            share("economy", L("Economy"), "properties/area/@economy", L("How busy the sector is, from 0 to 100 %. Empty: the value of the cluster.")),
            share("security", L("Security"), "properties/area/@security", L("How safe the sector is, from 0 to 100 %: the lower, the more often pirates turn up near the player. Empty: the value of the cluster.")),
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "properties/area/@tags", .choices = sector_tags()},
        }},
        {"rules", L("Rules"), "", {
            {.key = "jobs", .label = L("NPC ships appear here"), .type = FieldType::Bool, .path = "properties/area/@jobs", .fallback = "true"},
            {.key = "god", .label = L("The game places stations here"), .type = FieldType::Bool, .path = "properties/area/@god", .fallback = "true"},
            {.key = "factionlogic", .label = L("Factions fight over it"), .type = FieldType::Bool, .path = "properties/area/@factionlogic", .fallback = "true"},
            {.key = "own_jobs", .label = L("Only its own NPC ships"), .type = FieldType::Bool, .path = "properties/area/@extensionexclusivejobs",
             .help = L("Only jobs of the mod or DLC the sector comes from send ships here."), .fallback = "false"},
            {.key = "access", .label = L("Licence to enter"), .type = FieldType::Choice, .path = "properties/access/@licence", .choices = {{"", L("none")}}, .found_in = kLicencesIn},
        }},
        {"worlds", L("Workers from planets"), "rows", {
            {.key = "worlds", .label = L("Workers from planets"), .type = FieldType::Rows, .path = "properties/worlds/world",
             .help = L("Whose people come to work in the stations here: the more live there, the faster their workforce grows. The planets one sees belong to the sky of the cluster."),
             .columns = {{.key = "part", .label = L("Planet"), .path = "@part", .help = L("The planet's model in the cluster, by its internal name, e.g. planet001c.")},
                         {.key = "factor", .label = L("Share"), .type = FieldType::Number, .path = "@factor", .help = L("Which part of its people counts for this sector; more than 100 % is possible. Empty: all."), .fallback = "1", .min = 0, .percent = true}}},
        }},
    };
    sector.alias = sector_of;
    sector.compare = {"sunlight", "economy", "security"};
    kinds.push_back(sector);

    auto cluster = place("cluster", L("Cluster"), L("Clusters"), "Group");
    cluster.accept = [](const pugi::xml_node& d) { return map_place_of(d) == MapPlace::Cluster; };
    // the picture of the encyclopedia: what one sees there (some have none, "enc_TODO")
    cluster.icon_of = [](const pugi::xml_node& d) {
        const std::string image = d.child("properties").child("identification").attribute("image").value();
        return image == "enc_TODO" ? std::string() : image;
    };
    // what the encyclopedia says about a system: ready texts of the game, any other can be written there as well
    const auto word = [](const char* key, const char* label) {
        const std::string at = "@" + std::string(key);
        return Field{.key = key, .label = label, .type = FieldType::Choice, .path = at, .found_in = "libraries/mapdefaults.xml|/defaults/dataset/properties/system//planet/" + at};
    };
    const auto moon_word = [&](const char* key, const char* label) {  // (a moon may be called what a planet is, and the other way round)
        auto f = word(key, label);
        f.found_in += " | /defaults/dataset/properties/system//moon/@" + std::string(key);
        return f;
    };
    cluster.order["planet"] = {"moons", "shaderparams"};
    // The encyclopedia shows the text in @population, never the number itself: "$POPULATION$" ({1042,10021}) stands for it
    const auto told_population = [](pugi::xml_node dataset) {
        for (auto& found : dataset.select_nodes("properties/system/planets/planet | properties/system/planets/planet/moons/moon")) {
            auto world = found.node();
            const bool people = world.attribute("maxpopulation").as_llong() > 0;
            auto text = world.attribute("population");
            const std::string_view now = text.value();
            const bool number = now.starts_with("{1042,10021}"), nobody = now.starts_with("{1042,10011}") || now.starts_with("{1042,16011}");
            if (!now.empty() && (people ? !nobody : !number)) continue;  // (said already, or in words of a mod)
            (text ? text : world.append_attribute("population")).set_value(people ? "{1042,10021}" : "{1042,16011}(Uninhabited)");
        }
    };
    cluster.sections = {
        {"general", L("General"), "", {name, description,
            {.key = "music", .label = L("Music"), .type = FieldType::Ref, .path = "properties/sounds/music/@ref", .ref = "music", .optional = true},
            {.key = "sun", .label = L("Sun"), .type = FieldType::Choice, .path = "properties/system/suns/sun/@class", .found_in = "libraries/mapdefaults.xml|//suns/sun/@class"},
            {.key = "environment", .label = L("Surroundings"), .type = FieldType::Choice, .path = "properties/system/space/@environment", .found_in = "libraries/mapdefaults.xml|//system/space/@environment"},
        }},
        {"area", L("Conditions of all its sectors"), "", {
            sunlight(L("For each sector without a value of its own: how much energy solar power plants make; 100 % is normal.")),
            share("economy", L("Economy"), "properties/area/@economy", L("For each sector without a value of its own: how busy it is, from 0 to 100 %.")),
            share("security", L("Security"), "properties/area/@security", L("For each sector without a value of its own: how safe it is, from 0 to 100 %.")),
        }},
        {"planets", L("Planets and moons"), "planets", {
            {.key = "planets", .label = L("Planets"), .type = FieldType::Rows, .path = "properties/system/planets/planet", .settle = told_population,
             .columns = {{.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                         {.key = "part", .label = L("Internal name"), .path = "@part", .help = L("By this name a sector says that the planet is its own.")},
                         word("class", L("Kind")), word("geology", L("Surface")), word("atmosphere", L("Atmosphere")), word("settlements", L("Settlements")),
                         {.key = "maxpopulation", .label = L("Population"), .type = FieldType::Integer, .path = "@maxpopulation", .min = 0},
                         {.key = "moons", .label = L("Moons"), .type = FieldType::Rows, .path = "moons/moon",
                          .columns = {{.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                                      {.key = "part", .label = L("Internal name"), .path = "@part"},
                                      moon_word("geology", L("Surface")), moon_word("atmosphere", L("Atmosphere")), moon_word("settlements", L("Settlements")),
                                      {.key = "maxpopulation", .label = L("Population"), .type = FieldType::Integer, .path = "@maxpopulation", .min = 0}}}}},
        }},
    };
    cluster.compare = {"music", "sunlight", "economy", "security"};
    kinds.push_back(cluster);

    EntityKind music;
    music.id = "music";
    music.label = L("Music");
    music.plural = L("Music");
    music.glyph = "Music";
    music.lookup = true;
    music.file = "libraries/sound_library.xml";
    music.rows = "/soundlibrary/sound";
    music.name = "@description";  // "Music selection for Paranid core sectors": the library's own words, English only
    // (mods call theirs "sw_general_music"; the music of a bar or a market comes from a place in the room, `is3d`)
    music.accept = [](const pugi::xml_node& s) {
        const std::string_view id = s.attribute("id").value();
        return id.starts_with("music") || (id.find("music") != std::string_view::npos && std::string_view(s.attribute("is3d").value()) == "0");
    };
    // (what plays music: its name, its description or where its files are)
    music.of_mod = [](const pugi::xml_node& s) {
        auto says = [](const pugi::xml_attribute& a) {
            std::string v = a.value();
            for (auto& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return v.find("music") != v.npos;
        };
        return !s.attribute("is3d").as_bool() && (says(s.attribute("id")) || says(s.attribute("description")) || s.find_node([&](const pugi::xml_node& n) { return says(n.attribute("start")); }));
    };
    kinds.push_back(music);

    EntityKind region;
    region.id = "region";
    region.label = L("Resource region");
    region.plural = L("Resource regions");
    region.area = "universe";
    region.until = 899;  // (9.00 has none with resources any more)
    region.glyph = "Boxes";
    region.file = "libraries/region_definitions.xml";
    region.rows = "/regions/region";
    region.id_attribute = "name";
    region.name = "";
    region.name_text = [](const pugi::xml_node& r, const auto& name) {
        std::string out;
        for (auto n : r.child("resources").children("resource")) {
            auto ware = name("ware", n.attribute("ware").value());
            if (out.find(ware) == std::string::npos) out += (out.empty() ? "" : ", ") + ware;
        }
        return out;
    };
    region.accept = [](const pugi::xml_node& r) { return static_cast<bool>(r.child("resources")); };
    const std::vector<FieldChoice> yields = {
        {"lowest", L("Tiny")}, {"verylow", L("Very low")}, {"lowminus", L("Low -")}, {"low", L("Low")}, {"lowplus", L("Low +")},
        {"lowextra", L("Low ++")}, {"medlow", L("Medium -")}, {"medium", L("Medium")}, {"medplus", L("Medium +")},
        {"medhigh", L("Medium ++")}, {"highlow", L("High -")}, {"high", L("High")}, {"highplus", L("High +")},
        {"veryhigh", L("Very high")}, {"highest", L("Huge")}};
    region.sections = {
        {"resources", L("Resources"), "rows", {
            {.key = "resources", .label = L("Resources"), .type = FieldType::Rows, .path = "resources/resource",
             .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@ware", .ref = "ware"},
                         {.key = "yield", .label = L("Yield"), .type = FieldType::Choice, .path = "@yield", .choices = yields}}},
        }},
        {"shape", L("Extent"), "", {
            {.key = "density", .label = L("Density"), .type = FieldType::Number, .path = "@density", .fallback = "1", .min = 0},
            {.key = "radius", .label = L("Radius"), .type = FieldType::Number, .path = "boundary/size/@r", .unit = L("m"), .min = 0, .if_there = true},
            // (a cylinder has a height, a box three sides and no radius)
            {.key = "height", .label = L("Height"), .type = FieldType::Number, .path = "boundary/size/@linear", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "box_x", .label = L("East to west"), .type = FieldType::Number, .path = "boundary/size/@x", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "box_y", .label = L("Height"), .type = FieldType::Number, .path = "boundary/size/@y", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "box_z", .label = L("North to south"), .type = FieldType::Number, .path = "boundary/size/@z", .unit = L("m"), .min = 0, .if_there = true},
            // (the same where holes are cut into it: the first of several shapes is the field itself)
            {.key = "shape_radius", .label = L("Radius"), .type = FieldType::Number, .path = "boundaries/boundary/size/@r", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "shape_height", .label = L("Height"), .type = FieldType::Number, .path = "boundaries/boundary/size/@linear", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "shape_box_x", .label = L("East to west"), .type = FieldType::Number, .path = "boundaries/boundary/size/@x", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "shape_box_y", .label = L("Height"), .type = FieldType::Number, .path = "boundaries/boundary/size/@y", .unit = L("m"), .min = 0, .if_there = true},
            {.key = "shape_box_z", .label = L("North to south"), .type = FieldType::Number, .path = "boundaries/boundary/size/@z", .unit = L("m"), .min = 0, .if_there = true},
        }},
    };
    region.compare = {"density", "radius"};
    kinds.push_back(region);

    // the same places since 9.00: what one flies through, no longer what is mined there
    EntityKind field = region;
    field.id = "asteroidfield";
    field.label = L("Asteroid field or nebula");
    field.plural = L("Asteroid fields and nebulae");
    field.since = 900;
    field.until = 0;
    field.accept = [](const pugi::xml_node& r) { return r.child("fields").child("asteroid") || r.child("fields").child("nebula"); };
    field.name_text = [](const pugi::xml_node& r, const auto& name) {
        std::string out;
        auto add = [&](std::string_view ware) {
            if (ware.empty()) return;
            auto text = name("ware", ware);
            if (out.find(text) == std::string::npos) out += (out.empty() ? "" : ", ") + text;
        };
        for (auto a : r.child("fields").children("asteroid")) {  // "asteroid_ore_xl"
            std::string_view group = a.attribute("groupref").value();
            if (group.starts_with("asteroid_")) add(group.substr(9, group.rfind('_') - 9));
        }
        for (auto n : r.child("fields").children("nebula")) add(n.attribute("resources").value());
        return out;
    };
    field.sections = {region.sections[1]};
    kinds.push_back(field);

    // what "Medium" means for ore: the regions name a step, this list says how much that is
    EntityKind amounts;
    amounts.id = "regionyield";
    amounts.label = L("Resource amounts");
    amounts.plural = L("Resource amounts");
    amounts.area = "universe";
    amounts.until = 899;
    amounts.glyph = "Boxes";
    amounts.file = "libraries/regionyields.xml";
    amounts.rows = "/regionyields/resource";
    amounts.id_attribute = "ware";
    amounts.name = "";
    amounts.name_text = [](const pugi::xml_node& r, const auto& name) { return name("ware", r.attribute("ware").value()); };
    amounts.sections = {{"yields", L("Yield"), "rows", {
        {.key = "yields", .label = L("Yield"), .type = FieldType::Rows, .path = "yield",
         .columns = {{.key = "name", .label = L("Yield"), .type = FieldType::Choice, .path = "@name", .choices = yields},
                     {.key = "density", .label = L("Density"), .type = FieldType::Number, .path = "@resourcedensity", .min = 0},
                     {.key = "replenish", .label = L("Time to grow back"), .type = FieldType::Number, .path = "@replenishtime", .unit = L("min"), .min = 0},
                     {.key = "speed", .label = L("Mining speed"), .type = FieldType::Number, .path = "@gatherspeedfactor", .min = 0, .percent = true}}},
    }}};
    kinds.push_back(amounts);

    // the same since 9.00: a step holds an amount per ware, how fast it is mined is a list of its own
    EntityKind step = amounts;
    step.id = "resourceyield";
    step.since = 900;
    step.until = 0;
    step.rows = "/regionyields/yields/yield";
    step.id_attribute = "id";
    step.name_text = nullptr;
    step.sections = {{"yields", L("Yield"), "rows", {
        {.key = "wares", .label = L("Yield"), .type = FieldType::Rows, .path = "ware",
         .help = L("How much an area of this step holds, and how long after it was mined empty a new one appears."),
         .columns = {{.key = "ware", .label = L("Ware"), .type = FieldType::Ref, .path = "@id", .ref = "ware"},
                     {.key = "yield", .label = L("Amount in an area"), .type = FieldType::Integer, .path = "@yield", .min = 1},
                     {.key = "respawn", .label = L("Comes back after"), .type = FieldType::Number, .path = "@respawndelay", .unit = L("min"), .fallback = "0", .min = -1}}},
    }}};
    kinds.push_back(step);

    EntityKind speed = step;
    speed.id = "gatherspeed";
    speed.label = L("Mining speed");
    speed.plural = L("Mining speeds");
    speed.glyph = "Timer";
    speed.rows = "/regionyields/gatherspeeds/gatherspeed";
    speed.sections = {{"general", L("General"), "", {
        {.key = "factor", .label = L("Mining speed"), .type = FieldType::Number, .path = "@factor", .help = L("100 % is normal, 200 % twice as fast."), .fallback = "1", .min = 0, .percent = true},
        {.key = "rating", .label = L("Rating"), .type = FieldType::Integer, .path = "@rating", .help = L("The stars the game shows: 3 for each, 15 at most."), .min = 0, .max = 15, .bar = true},
    }}};
    speed.compare = {"factor", "rating"};
    kinds.push_back(speed);

    EntityKind extent = speed;
    extent.id = "resourcesize";
    extent.label = L("Resource area size");
    extent.plural = L("Resource area sizes");
    extent.glyph = "Boxes";
    extent.rows = "/regionyields/boundaries/boundary";
    extent.sections = {{"general", L("General"), "", {
        {.key = "radius", .label = L("Radius"), .type = FieldType::Number, .path = "size/@r", .unit = L("m"), .min = 0},
    }}};
    extent.compare = {"radius"};
    kinds.push_back(extent);

    // the map moves these; no area: the navigator does not list them
    EntityKind at;
    at.id = "clusterposition";
    at.no_copy = true;
    at.label = L("Position on the map");
    at.plural = L("Positions on the map");
    at.glyph = "Group";
    at.file = "maps/xu_ep2_universe/galaxy.xml";
    at.rows = "/macros/macro[@class='galaxy']/connections/connection";
    at.id_attribute = "name";
    at.name = "";
    at.accept = [](const pugi::xml_node& c) { return std::string_view(c.attribute("ref").value()) == "clusters"; };
    at.name_macro = [](const pugi::xml_node& c, const auto&) { return std::string(c.child("macro").attribute("ref").value()); };
    at.sections = {{"position", L("Position on the map"), "", {
        {.key = "x", .label = L("East"), .type = FieldType::Number, .path = "offset/position/@x", .unit = L("m")},
        {.key = "y", .label = L("Height"), .type = FieldType::Number, .path = "offset/position/@y", .unit = L("m")},
        {.key = "z", .label = L("North"), .type = FieldType::Number, .path = "offset/position/@z", .unit = L("m")},
    }}};
    kinds.push_back(at);

    // gates: made and taken out on the map
    EntityKind gate;
    gate.id = "gate";
    gate.no_copy = true;
    gate.label = L("Gate");
    gate.plural = L("Gates");
    gate.glyph = "Planet";
    gate.file = at.file;
    gate.rows = at.rows;
    gate.id_attribute = "name";
    gate.name = "";
    gate.accept = [](const pugi::xml_node& c) { return std::string_view(c.attribute("ref").value()) == "destination"; };
    gate.name_text = [](const pugi::xml_node& c, const auto& name) {
        // "../Cluster_01_connection/Cluster_01_Sector001_connection/...": the sector's macro has the same name but its end
        auto sector = [&](std::string_view path) -> std::string {
            auto end = path.find("_connection/", path.find("_connection/") + 1);
            auto begin = end == std::string_view::npos ? end : path.rfind('/', end);
            return begin == std::string_view::npos ? std::string(path) : name("sector", std::string(path.substr(begin + 1, end - begin - 1)) + "_macro");
        };
        return sector(c.attribute("path").value()) + " - " + sector(c.child("macro").attribute("path").value());
    };
    gate.sections = {{"general", L("General"), "", {
        {.key = "path", .label = L("From"), .path = "@path", .readonly = true},
        {.key = "to", .label = L("To"), .path = "macro/@path", .readonly = true},
    }}};
    kinds.push_back(gate);
}

}  // namespace x4
