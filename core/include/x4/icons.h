#pragma once
// Icon names (<icon active="ware_hullparts"/>, icon="ship_s_fighter_01") -> texture files, through the merged
// libraries/icons.xml. Its rules and their evidence: docs/formats/texture.md, "Icons"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

#include "x4/gamefs.h"
#include "x4/texture.h"

namespace x4 {

struct IconEntry {
    std::string name;      // as written; may hold one '*' (a pattern)
    std::string texture;   // as written ("assets\textures\ui\wares\ware_x.tga"); empty for an entry of states
    std::string active, inactive, selected;  // an entry of states names three other icons instead of a texture
    std::uint32_t width = 0, height = 0;     // the size the UI draws it at, not the texture's
    bool wildcard = false;
};

struct IconMatch {
    const IconEntry* entry = nullptr;  // null: icons.xml has no such name (a pattern counts only when its file exists)
    std::string wanted;                // the texture path the entry asks for, '*' filled in, without its extension
    std::string file;                  // the virtual file that holds it; empty when it is missing
};

class IconIndex {
public:
    // the merged libraries/icons.xml of `fs`; `fs` must outlive the index
    static IconIndex load(const GameFs& fs);
    // `exists`: is there a file at this normalized virtual path
    static IconIndex build(const pugi::xml_document& icons, std::function<bool(const std::string&)> exists);

    const std::vector<IconEntry>& entries() const { return entries_; }

    // names are matched without case; an exact entry wins over patterns, among those the longest whose file exists; an
    // entry of states stands for its `active` icon. The match points into this index
    IconMatch find(std::string_view name) const;

    // the file for a texture path as game data writes it (backslashes, .tga/.png or no extension): the .gz beside it,
    // else .dds, else as written; empty when there is none
    std::string texture_file(std::string_view texture) const;

private:
    std::vector<IconEntry> entries_;
    std::unordered_map<std::string, std::size_t> exact_;  // lower-cased name -> entry
    std::vector<std::size_t> patterns_;                   // in the order of the file
    std::function<bool(const std::string&)> exists_;
};

// the icon the game's menus show when `name` is not a valid one: ship_notfound, module_notfound, upgrade_notfound for
// the pictures of macros behind those prefixes, ware_default for a ware, else "solid" (a plain square)
std::string icon_fallback(std::string_view name);

// a texture (or any whole file) as the game sees it: the last extension that ships the path wins
std::vector<std::uint8_t> read_whole(const GameFs& fs, std::string_view path);

// the picture, its larger side at most `max_side` (0: full size); throws Error when the icon has no file or it cannot
// be decoded
Image load_icon(const GameFs& fs, const IconMatch& icon, std::uint32_t max_side = 0);

}  // namespace x4
