#pragma once
// The game's user interface as far as an extension may change it (docs/formats/ui.md): the colours of its places, its
// pictures, and menus of the mod's own. The palette and the places themselves are entity kinds (colour, uiplace).
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "x4/edited.h"
#include "x4/image.h"
#include "x4/message.h"

namespace x4 {

// --- colours -------------------------------------------------------------------------------------------------------------

struct UiColour {
    int r = 255, g = 255, b = 255, a = 255;
    double glow = 0;
};

// One place gets a colour of its own: a new palette colour "<place>_own" (or the place's own one, changed) that nothing
// else uses. Throws MessageError for an unknown place or a value out of range.
EditedFiles own_place_colour(const EntityStore& store, std::string_view place, const UiColour& colour);

// A palette colour leaves `colours` (the document being edited): the places that show it get the game's colour back.
// Throws MessageError when the game itself needs it.
void release_colour(pugi::xml_document& colours, const pugi::xml_document& game, std::string_view colour);

// --- pictures ------------------------------------------------------------------------------------------------------------

struct UiPicture {
    std::string name;                     // as libraries/icons.xml has it, or as a pattern there gives it
    std::string file;                     // the texture that is shown now
    std::uint32_t width = 0, height = 0;  // the size the interface draws it at; 0: not said
    bool replaced = false, added = false; // by the project
};
// every picture of the game view by name; one entry that only names others (states) is left out
std::vector<UiPicture> ui_pictures(const EntityStore& store);

struct UiPictureFiles {
    EditedFiles documents;
    std::string file;                 // in the project's folder
    std::vector<std::uint8_t> bytes;  // empty: the file goes
};
// `picture` takes the place of the icon `name`, or makes a new one; only a-z, 0-9 and _ for a new name. A new one gets the
// size of the picture `like`: a banner is drawn in another shape than a symbol
UiPictureFiles replace_picture(const EntityStore& store, std::string_view name, const Image& picture, std::string_view like = {});
UiPictureFiles reset_picture(const EntityStore& store, std::string_view name);
void write_picture(const GameFs& base, const std::filesystem::path& project, const UiPictureFiles& files);

// --- music of the mod's own (libraries/sound_library.xml, docs/ENTITIES.md) ------------------------------------------------

struct OwnMusic {
    std::string id, name, file;  // file: in the project's folder
};
std::vector<OwnMusic> own_music(const EntityStore& store);  // those add_music made
// a new sound of the library that plays `sound` (.ogg Vorbis or .wav, taken as it is) again and again, as the clusters' music
UiPictureFiles add_music(const EntityStore& store, std::string_view id, std::string_view name, std::span<const std::uint8_t> sound);
UiPictureFiles remove_music(const EntityStore& store, std::string_view id);

// --- menus of the mod's own ------------------------------------------------------------------------------------------------

struct UiEffect {
    std::string type;    // "credits", "item", "relation", "message"
    std::string target;  // the ware or the faction
    double amount = 0;   // credits, pieces, relation points (-1 .. 1)
    std::string text;    // message
};
struct UiMenuRow {
    std::string id;      // stays the same while the menu lives: a button's "only once" hangs on it
    std::string type;    // "heading", "text", "picture", "space", "value", "button"
    std::string text;    // plain text, or a {page,id}
    std::string colour;  // text: a coloured place ("text_positive"); empty: the usual one
    std::string picture; // picture, button: an icon name
    int size = 64;       // picture: height; space: height
    std::string value;   // "money", "name", "sector", "relation"
    std::string faction; // value relation
    std::string action;  // button: "effects", "game", "menu", "close"
    std::string target;  // button: a page of the game (ui_game_pages) or the id of another menu
    double cost = 0;     // button with effects, in credits
    bool once = false;
    std::vector<UiEffect> effects;
};
struct UiMenu {
    std::string id, title, picture;
    int width = 600;
    bool bar = true;     // has an entry in the bar at the top of the screen
    std::vector<UiMenuRow> rows;
};

struct UiGamePage {
    const char* id;
    const char* label;   // catalog key
    const char* menu;    // the game's menu and what it is opened with, as Lua
    const char* param;
};
const std::vector<UiGamePage>& ui_game_pages();

// a menu from its note's JSON text (.x4kit/menus/<id>.json) and back; hostile input throws Error
UiMenu read_ui_menu(std::string_view json);
std::string write_ui_menu(const UiMenu& menu);
// what keeps a menu from working, in words for the user; `others`: the ids of the mod's other menus
std::vector<Message> check_ui_menu(const UiMenu& menu, const EntityStore& store, const std::vector<std::string>& others);

std::vector<UiMenu> project_menus(const std::filesystem::path& project);
std::string menu_event_name(std::string_view mod, std::string_view menu);  // what mission scripts see as `screen`

// what the game loads: the Lua file with every menu, and the mission script behind their buttons (empty: none needed)
std::string menus_lua(std::string_view mod, const std::vector<UiMenu>& menus);
std::string menus_script(std::string_view mod, const std::vector<UiMenu>& menus);

// Saves a menu (new or changed) into the project: its texts in `lang`, the note, and the files the game loads. The mod's
// ui.xml keeps what its author wrote there. Throws MessageError for a menu that cannot work and for a generated file
// that was changed by hand; nothing is written then.
void save_ui_menu(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, UiMenu menu, int lang);
void remove_ui_menu(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, std::string_view id);

// --- panels of the mod's own, free on the screen (docs/formats/ui.md, "Free layout") ------------------------------------------

struct UiPanelItem {
    std::string id;
    std::string type;     // "box", "text", "bar", "picture"
    double x = 0, y = 0, w = 100, h = 20;  // pixels of a screen 1080 high, from the upper left corner; text: h is not used
    double angle = 0;     // degrees, clockwise; not for texts
    std::string colour = "#ffffff";
    int opacity = 100;    // 0 .. 100
    std::string text;     // text: plain or {page,id}; before the value, when there is one
    int size = 18;        // text: the font size as the game counts it
    std::string align = "left";  // text: "left", "centre", "right"
    std::string value;    // text, bar: one of ui_panel_values; empty: none
    std::string faction;  // value relation
    std::string picture;  // an icon name
    std::string back;     // bar: the colour behind it; empty: none
};
struct UiPanel {
    std::string id, title;            // the title is for the editor alone
    bool flight = true, foot = false, menus = false;  // shown while flying a ship, on foot, over open menus
    std::string side = "left";        // which edge it keeps its distance to on screens of another shape: "left", "centre", "right"
    std::vector<UiPanelItem> items;   // later ones lie over earlier ones
};
struct UiPanelValue {
    const char* id;
    const char* label;   // catalog key
    bool percent;        // 0 .. 100: a bar can show it
};
const std::vector<UiPanelValue>& ui_panel_values();

UiPanel read_ui_panel(std::string_view json);  // hostile input throws Error
std::string write_ui_panel(const UiPanel& panel);
std::vector<Message> check_ui_panel(const UiPanel& panel, const EntityStore& store);
std::vector<UiPanel> project_panels(const std::filesystem::path& project);
std::string panels_lua(std::string_view mod, const std::vector<UiPanel>& panels);
// as save_ui_menu: texts in `lang`, the note .x4kit/panels/<id>.json, ui/x4kit_panels.lua and the line in ui.xml
void save_ui_panel(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, UiPanel panel, int lang);
void remove_ui_panel(const EntityStore& store, const GameFs& base, const std::filesystem::path& project, std::string_view id);

// --- the game's HUD: other places and sizes -----------------------------------------------------------------------------------

struct UiHudPart {
    std::string id;           // one of ui_hud_places
    double x = 0, y = 0;      // moved by, in pixels of a screen 1080 high (right, down)
    double scale = 1;
};
struct UiHudPlace {
    const char* id;
    const char* label;        // catalog key
    const char* child;        // the element's name in the game's scene
    double x, y, w, h;        // where it is on a 1920x1080 screen, measured in the cockpit of a small ship
    double middle;            // the height it grows and shrinks around
    double pixel;             // pixels per unit of the scene there
};
const std::vector<UiHudPlace>& ui_hud_places();
struct UiHud {
    std::vector<UiHudPart> parts;  // only those that differ from the game
    std::string made_from;         // md5 of the game's script they were made with
};
struct UiHudState {
    UiHud hud;
    bool stale = false;       // the game's script is another now: save again
    std::string rival;        // another active mod that replaces the same script; empty: none
};
UiHud read_ui_hud(std::string_view json);
UiHud project_hud(const std::filesystem::path& project);
UiHudState hud_state(const GameFs& base, const std::filesystem::path& project);
std::string hud_lua(const std::vector<UiHudPart>& parts);  // what is appended to the game's script
// The mod gets the installed game's ui/core/lua/monitors.lua with hud_lua behind it, under subst/: a copy of the game's
// code, made from the player's own game. No parts: the files go
void save_ui_hud(const GameFs& base, const std::filesystem::path& project, std::vector<UiHudPart> parts);

inline constexpr const char* kPanelsFile = "ui/x4kit_panels.lua";
inline constexpr const char* kHudFile = "ui/core/lua/monitors.xpl";     // what the game loads
inline constexpr const char* kHudSource = "ui/core/lua/monitors.lua";   // the same as text, beside it as in the game

// "My mod": a picture and a menu are one entry each instead of the files they are made of
std::vector<ProjectChange> with_ui_changes(const EntityStore& store, const std::filesystem::path& project, std::vector<ProjectChange> changes, int lang);

}  // namespace x4
