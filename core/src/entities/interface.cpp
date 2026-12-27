// The colours of the game's user interface (libraries/colors.xml): the palette and the places that use it. Every menu,
// the HUD and the map read them by name (docs/formats/ui.md, "Colours")
#include <cstdio>
#include <string_view>

#include "entities.h"

namespace x4 {
namespace {

// a place's name begins with the part of the interface it belongs to
const char* place_group(const pugi::xml_node& row) {
    const std::string_view id = row.attribute("id").value();
    const auto part = id.substr(0, id.find('_'));
    static constexpr std::pair<std::string_view, const char*> parts[] = {
        {"holomap", L("Map")},
        {"mapblip", L("Map")},
        {"crosshair", L("Crosshair")},
        {"weaponpointer", L("Crosshair")},
        {"text", L("Text")},
        {"boxtext", L("Text")},
        {"targetsystem", L("Markers in space")},
        {"targetmonitor", L("Target display")},
        {"faction", L("Factions")},
        {"dockui", L("Docked display")},
        {"resource", L("Resources")},
        {"compass", L("Compass")},
        {"messageticker", L("Messages")},
        {"button", L("Buttons and input")},
        {"slider", L("Buttons and input")},
        {"dropdown", L("Buttons and input")},
        {"checkbox", L("Buttons and input")},
        {"editbox", L("Buttons and input")},
        {"scrollbar", L("Buttons and input")},
        {"row", L("Tables and windows")},
        {"table", L("Tables and windows")},
        {"frame", L("Tables and windows")},
        {"toplevel", L("Tables and windows")},
        {"icon", L("Pictures")},
        {"statusbar", L("Bars and charts")},
        {"shieldhullbar", L("Bars and charts")},
        {"graph", L("Bars and charts")},
        {"flowchart", L("Bars and charts")},
        {"dialogmenu", L("Conversations")},
        {"loadingscreen", L("Loading screen")},
        {"chat", L("Chat")},
        {"chatuser", L("Chat")},
    };
    for (auto& [name, label] : parts)
        if (part == name) return label;
    return L("Other");
}

}  // namespace

void add_interface_kinds(std::vector<EntityKind>& kinds) {
    EntityKind place;
    place.id = "uiplace";
    place.no_copy = true;
    place.label = L("Coloured place");
    place.plural = L("Coloured places");
    place.area = "interface";
    place.glyph = "Paint";
    place.file = "libraries/colors.xml";
    place.rows = "/colormap/mappings/mapping";
    place.name = "@id";
    place.group_of = place_group;
    // the colour it shows, "#rrggbb": the page draws a swatch instead of a picture
    place.icon_of = mapped_colour;
    place.sections = {{"general", L("General"), "", {
        {.key = "colour", .label = L("Colour"), .type = FieldType::Ref, .path = "@ref", .ref = "colour",
         .help = L("Which colour of the palette this place of the interface shows.")},
    }}};
    place.compare = {"colour"};
    kinds.push_back(place);
}

}  // namespace x4
