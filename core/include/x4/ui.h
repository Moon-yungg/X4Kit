#pragma once
// The game's user interface as far as an extension may change it (docs/formats/ui.md): the colours of its places, its
// pictures, and menus of the mod's own. The palette and the places themselves are entity kinds (colour, uiplace).
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "x4/entity.h"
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
// `picture` takes the place of the icon `name`, or makes a new one; only a-z, 0-9 and _ for a new name
UiPictureFiles replace_picture(const EntityStore& store, std::string_view name, const Image& picture);
UiPictureFiles reset_picture(const EntityStore& store, std::string_view name);
void write_picture(const GameFs& base, const std::filesystem::path& project, const UiPictureFiles& files);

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

// "My mod": a picture and a menu are one entry each instead of the files they are made of
std::vector<ProjectChange> with_ui_changes(const EntityStore& store, const std::filesystem::path& project, std::vector<ProjectChange> changes, int lang);

}  // namespace x4
