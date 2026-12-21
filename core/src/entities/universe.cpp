// The universe: clusters and sectors (libraries/mapdefaults.xml), what can be mined (region_definitions.xml), and where
// a cluster lies on the map (galaxy.xml)
#include <string>

#include "entities.h"

namespace x4 {

namespace {

// mapdefaults.xml also describes demo and scenario maps, some of them several times: those are not the galaxy
bool part_of_galaxy(const pugi::xml_node& d, bool sector) {
    std::string macro = d.attribute("macro").value();
    for (auto& c : macro)
        if (c >= 'A' && c <= 'Z') c += 32;
    if (macro.starts_with("demo_") || macro.starts_with("timelines_") || macro.find("cluster") == std::string::npos) return false;
    return (macro.find("_sector") != std::string::npos) == sector;
}

// "Zone002_Cluster_37_Sector001_macro" stands for the sector it lies in; the libraries mix the case of these names
std::string sector_of(std::string_view macro) {
    std::string s(macro);
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z') c += 32;
    if (auto at = s.find("cluster_"); at != std::string::npos && s.find("_sector", at) != std::string::npos) s.erase(0, at);
    return s;
}

Field share(const char* key, const char* label, const char* path, const char* help) {
    return {.key = key, .label = label, .type = FieldType::Number, .path = path, .help = help, .min = 0};
}

EntityKind place(const char* id, const char* label, const char* plural, const char* glyph) {
    EntityKind k;
    k.id = id;
    k.label = label;
    k.plural = plural;
    k.area = "universe";
    k.glyph = glyph;
    k.file = "libraries/mapdefaults.xml";
    k.rows = "/defaults/dataset";
    k.id_attribute = "macro";
    k.name = "properties/identification/@name";
    k.description = "properties/identification/@description";
    return k;
}

}  // namespace

void add_universe_kinds(std::vector<EntityKind>& kinds) {
    const Field name{.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "properties/identification/@name"};
    const Field description{.key = "description", .label = L("Description"), .type = FieldType::Name, .path = "properties/identification/@description"};

    auto sector = place("sector", L("Sector"), L("Sectors"), "Planet");
    sector.accept = [](const pugi::xml_node& d) { return part_of_galaxy(d, true); };
    sector.sections = {
        {"general", L("General"), "", {name, description}},
        {"area", L("Conditions"), "", {
            share("sunlight", L("Sunlight"), "properties/area/@sunlight", L("How much energy solar power plants make here; 1 is normal.")),
            share("economy", L("Economy"), "properties/area/@economy", L("How busy the sector is, from 0 to 1.")),
            share("security", L("Security"), "properties/area/@security", L("How safe the sector is, from 0 to 1.")),
            {.key = "tags", .label = L("Tags"), .type = FieldType::Tags, .path = "properties/area/@tags"},
        }},
        {"rules", L("Rules"), "", {
            {.key = "jobs", .label = L("NPC ships appear here"), .type = FieldType::Bool, .path = "properties/area/@jobs", .fallback = "true"},
            {.key = "god", .label = L("The game places stations here"), .type = FieldType::Bool, .path = "properties/area/@god", .fallback = "true"},
            {.key = "factionlogic", .label = L("Factions fight over it"), .type = FieldType::Bool, .path = "properties/area/@factionlogic", .fallback = "true"},
        }},
    };
    sector.alias = sector_of;
    sector.compare = {"sunlight", "economy", "security"};
    kinds.push_back(sector);

    auto cluster = place("cluster", L("Cluster"), L("Clusters"), "Group");
    cluster.accept = [](const pugi::xml_node& d) { return part_of_galaxy(d, false); };
    cluster.sections = {
        {"general", L("General"), "", {name, description,
            {.key = "music", .label = L("Music"), .path = "properties/sounds/music/@ref"},
        }},
        {"planets", L("Planets"), "rows", {
            {.key = "planets", .label = L("Planets"), .type = FieldType::Rows, .path = "properties/system/planets/planet",
             .columns = {{.key = "name", .label = L("Name"), .type = FieldType::Name, .path = "@name"},
                         {.key = "maxpopulation", .label = L("Population"), .type = FieldType::Integer, .path = "@maxpopulation", .min = 0}}},
        }},
    };
    cluster.compare = {"music"};
    kinds.push_back(cluster);

    EntityKind region;
    region.id = "region";
    region.label = L("Resource region");
    region.plural = L("Resource regions");
    region.area = "universe";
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
            {.key = "density", .label = L("Density"), .type = FieldType::Number, .path = "@density", .min = 0},
            {.key = "radius", .label = L("Radius"), .type = FieldType::Number, .path = "boundary/size/@r", .unit = L("m"), .min = 0},
        }},
    };
    region.compare = {"density", "radius"};
    kinds.push_back(region);

    // the map moves these; no area: the navigator does not list them
    EntityKind at;
    at.id = "clusterposition";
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
