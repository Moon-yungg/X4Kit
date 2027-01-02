#pragma once
// A kind of entity as a declarative description: where its rows are, which fields a form shows, which of them live in a
// second file (a ship's macro). The kinds themselves are data in core/src/entities/. docs/ENTITIES.md
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "x4/message.h"
#include "x4/xml.h"

namespace x4 {

class GameFs;
class AssetIndex;

enum class FieldType {
    Text,     // a plain attribute or text
    Name,     // a {page,id} reference, edited as the text the player reads (saving writes the project's texts)
    Number,   // decimal
    Integer,
    Bool,     // "1"/"0" (or "true"/"false", as the file writes it)
    Choice,   // one of `choices`
    Ref,      // another entity's id, of kind `ref`
    Tags,     // a space separated word list
    Rows,     // repeated child elements with `columns` (a recipe's ingredients, a ware's owners)
};

struct FieldChoice {
    std::string value, label;  // label: a catalog key
    std::string group = {};    // offered only for entities of this group (EntityKind::group_of); empty: for all
};

struct Field {
    std::string key;    // unique in its kind (or its row)
    std::string label;  // catalog key
    FieldType type = FieldType::Text;
    // from the row element: "price/@min", "@group"; Rows: the repeated elements "production"; "@ref#2": the third part of
    // a resource area's id, "<size>_<ware>_<yield>_<speed>" (get_path)
    std::string path;
    int part = 0;       // 0: the kind's own row; 1: the linked macro (EntityKind::macro_ref); 2: that macro's component; 3: its projectile's macro;
                        // 4: the movements of that component's parts, as ship_motion.h makes a document of them;
                        // 5: the macro of the ship's hangar for ships of the size `hangar` (docs/ENTITIES.md, "Hangars")
                        // 6: the ship's landing pads, as pads_of makes a document of them (docs/ENTITIES.md, "Landing pads")
    std::string hangar; // part 5: the tag of that size, "dock_s"; "cargo_hold": the ship's hold instead of a hangar
    std::string unit;   // catalog key shown after the value ("m³", "Cr", "s")
    std::string ref;    // Ref: the kind it points to
    std::string ref_by;  // Ref: what of that kind's row the value names, when not its id ("component/@ref": the macro)
    // key of the field it belongs to (a ship's equipment to the ship): changed along with it, both are one change of the
    // project, listed and taken back as that
    std::string goes_with;
    // keys of fields that usually hold the same: when they did, the page offers to change them along
    std::vector<std::string> twins;
    std::string help;   // catalog key: one sentence for the tooltip
    std::string fallback;  // what the game takes when the value is not there, where that is known ("true")
    std::vector<FieldChoice> choices;
    // Choice: where every other value in use stands, "libraries/factions.xml|//licence/@type": a mod adds its own
    // (EntityStore::choices)
    std::string found_in;
    double min = -std::numeric_limits<double>::infinity();
    double max = std::numeric_limits<double>::infinity();
    bool readonly = false;
    bool standing = false;       // a relation, -1 to 1 in the file: shown in the menu's points, -30 to 30
    bool percent = false;        // a part or a factor, 1 in the file is the whole: shown as 100 %. Not for a file that counts in percent itself (unit "%")
    bool bar = false;            // a slider beside the number, from min to max: both are set and the game's values spread over them
    bool ungrouped = false;      // a number shown without thousands separators (a year)
    bool quoted = false;         // Ref: the file writes the id as a script text, 'ter_defence'
    bool optional = false;       // Ref: may as well be nothing, the page offers to empty it
    bool share = false;          // a weight in a row: shown with its part of all rows' weights, in percent
    bool bracketed = false;      // Tags: written "[a, b]" (jobs.xml, modules.xml), a single one plain; `ref`: they are entities
    int since = 0;               // the game version that brought it (900): left out of the forms in an older game
    int until = 0;               // the last game version that uses it (899): in a newer one shown only where it is filled
    bool repeats = false;        // Rows: a key may be added again, new rows start with the columns' `fallback`
    // Rows: only these elements are rows, none comes or goes and the others are left alone (a ship's equipment places
    // among all its connections); a form changes the columns that are not `readonly`
    bool (*fixed_rows)(const pugi::xml_node& element) = nullptr;
    // with fixed_rows: rows whose key starts with this are X4Kit's own (a new place for a turret). They come and go, and all
    // their columns can be changed
    std::string own_rows;
    // with fixed_rows: the game's rows can be taken out as well, and come back as they were. A list says so by leaving out one its
    // EntityChange::base has, or, without a base, by a cell "gone" in the row
    bool can_go = false;
    bool zero_no_limit = false;  // 0 does not mean none: the game does not count then
    bool spoken = false;         // Name: the game says it aloud when a recording of the text is there (docs/formats/text.md, "Spoken names")
    bool if_there = false;       // the page leaves it out for an entity whose file has no such place (a small ship's bridge)
    // before a new value is written: puts right what goes with it in `element`, or throws Error when it cannot be there
    void (*with_value)(pugi::xml_node element, const std::string& value, const GameFs& game, const AssetIndex& index) = nullptr;
    void (*settle)(pugi::xml_node element) = nullptr;  // Rows: after they were written, what the rows ask of each other
    // Rows: each row's fields, paths from the repeated element; the first is its key and fixed, unless it is Tags: then
    // it is edited like the others and a row is recognised by its place and content
    std::string along;           // Rows: an attribute that a new row takes over from the elements beside it (a script's cluster="$World")
    std::string within;          // an element that has to be there already: without it the page leaves the field out and saving refuses it
    std::vector<Field> columns;
};

struct Section {
    std::string id, label;   // label: catalog key
    std::string widget;      // a special editor of the page ("price", "recipes" ...); empty: plain fields
    std::vector<Field> fields;
    int since = 0;           // as Field::since
};

// What an entry of libraries/mapdefaults.xml describes. Its macro's name tells (the game's way and the X4 Sector Creator's), else what it holds;
// None: the galaxy, and the maps of demos and scenarios, some of them there several times
enum class MapPlace { None, Cluster, Sector };
MapPlace map_place_of(const pugi::xml_node& dataset);
std::string cluster_of_sector(std::string_view macro);  // by the names, as they are written; empty: they do not tell

struct EntityKind {
    std::string id;              // "ware"
    std::string label, plural;   // catalog keys: "Ware", "Wares"
    std::string area;            // the activity bar's area: "economy", "ships", "factions" ...
    std::string glyph;           // a name of frontend/src/icons.ts Glyph
    std::string file;            // "libraries/wares.xml"
    std::string rows;            // XPath of the row elements in it: "/wares/ware"
    std::string id_attribute = "id";
    // instead of the attribute alone: the id of a row whose attribute is not unique (the answers of three diplomatic events)
    std::function<std::string(const pugi::xml_node&)> id_of;
    bool lower_macros = false;         // the game finds the macros and places these rows name only in lower case
    std::string name = "@name";        // where the readable name is (a text reference)
    std::string description;           // likewise, for the header
    std::string icon;                  // XPath of the icon name (row element, else the macro's: see icon_part)
    int icon_part = 0;
    std::string icon_prefix;           // instead of `icon`: the game's picture of a macro, "module_" + its name
    std::string group;                 // XPath of the value the navigator groups by
    // instead of `group`: a catalog key per row (ships by size)
    std::function<const char*(const pugi::xml_node&)> group_of;
    std::string under;                 // the kind whose entities its rows belong to: listed below them there. `group` holds
                                       // their id; a sector's cluster is told by the map (map.members)
    // another spelling of a row's id: tried when no row has the id itself (a zone macro stands for its sector)
    std::function<std::string(std::string_view)> alias;
    // instead of `icon`: worked out per row
    std::function<std::string(const pugi::xml_node&)> icon_of;
    // only there for references to name and pick (wares of one sort, pictures): no page, no changes of its own
    bool lookup = false;
    // its rows stand for something made elsewhere (a place on the map, a place of the interface): a second one would be of nothing
    bool no_copy = false;
    // its ids count rows that are named alike (keys of one action): without one, the next would take its name
    bool no_remove = false;
    // the file itself is the one row (`rows` = "/*") and this its id: a page of settings, neither copied nor taken out
    std::string only;
    bool holds_others = false;  // rows of other kinds stand within its own: a change to them is not one of its
    // "New" without a template: a copy of this plain one of the game less these children and attributes ("@tags"); empty: only copies
    std::string blank;
    std::vector<std::string> blank_without;
    void (*blank_with)(pugi::xml_node row) = nullptr;  // ... and with what it begins
    int since = 0, until = 0;  // the game versions that have it: not offered in others
    // children of an element in the schema's order, by element name: where X4Kit puts one that is missing
    std::map<std::string, std::vector<std::string>> order;
    // elements of another file that name a row by its id: a duplicate gets its own, and they go with it
    struct Companion {
        std::string file, elements, attribute;  // "libraries/god.xml", XPath "//quota", "gamestart"
    };
    std::vector<Companion> companions;
    // mission scripts that name a row by its id: a duplicate joins them, and leaves them again
    bool (*join_scripts)(pugi::xml_document& script, std::string_view from, std::string_view to) = nullptr;
    bool (*leave_scripts)(pugi::xml_document& script, const pugi::xml_document& game, std::string_view id) = nullptr;
    // a fresh duplicate that still has the original's id: puts right what a copy cannot share, or throws when this one is not to be copied
    void (*copied)(pugi::xml_node copy) = nullptr;
    std::string macro_ref;             // XPath of the linked macro's name ("component/@ref"): part 1
    std::string shows_macro;           // instead: of a macro that is another entity's, only shown in 3D; never copied, changed or told as this one's
    // a name made of other entities ("Argon Prime - Hatikvah's Choice"): `name(kind, id)` gives a name of one
    std::function<std::string(const pugi::xml_node& row, const std::function<std::string(const char* kind, std::string_view id)>& name)> name_text;
    // a row without a name of its own (modules.xml): the macro whose identification names it
    std::function<std::string(const pugi::xml_node& row,
                              const std::function<std::shared_ptr<const pugi::xml_document>(const std::string&)>& open)> name_macro;
    std::function<bool(const pugi::xml_node&)> accept;  // which rows are of this kind (all when empty)
    // `accept` goes by a name the game keeps to and a mod need not. A mod's row is of this kind, too, when any of these says so:
    std::function<bool(const pugi::xml_node&)> of_mod;  // the row itself
    std::vector<std::string> classes;                   // rows of index/macros.xml: the macro's class
    struct Named {
        std::string file, by;                           // something names it: "libraries/factions.xml", XPath "//color/@ref"
        std::string among = {};                         // XPath of all that name one of its sort: named there but not by `by`, it is of another kind
    };
    std::vector<Named> named;                           // (without `of_mod` the open project's own rows count, too: they may not be named yet)
    std::string first_of;                               // a list that can grow long: what this kind's fields name comes first ("weapon")
    std::vector<Section> sections;
    std::vector<std::string> compare;  // keys of the fields that tell its entities apart: the table's columns to begin with
};

// every kind X4Kit can edit, in navigator order (core/src/entities/*.cpp)
const std::vector<EntityKind>& entity_kinds();
const EntityKind* find_entity_kind(std::string_view id);
// whether a ware is equipment of a sort: "weapon", "turret", "shield", "engine", "thruster". By its tags, its group, or the beginning
// of its id or macro: a mod names its wares as it likes, and some of the game's lack the tag (mines) or the group (Split and Terran ones)
bool is_equipment(const pugi::xml_node& ware, std::string_view sort);
// whether a <connection> of a ship's component is a place where equipment hangs
bool is_mount(const pugi::xml_node& connection);
inline constexpr const char* kPlaceGone = "con_x4kitgone_";  // before the name of a place that was taken out and holds more than that
// whether a <connection> of a ship's macro holds its bridge. The game's are all called "bridge_..."; a mod's hangs where a bridge does, and is no
// cockpit of a small ship
bool holds_bridge(const pugi::xml_node& connection);
inline std::string row_id(const EntityKind& kind, const pugi::xml_node& row) {
    return !row ? "" : !kind.only.empty() ? kind.only : kind.id_of ? kind.id_of(row) : row.attribute(kind.id_attribute.c_str()).value();
}

// The ships a job's <ship><select faction tags size> can spawn: the entries of libraries/ships.xml whose <category> has
// every tag, names the faction (or none) and has the size, then their groups in libraries/shipgroups.xml. `tags` as
// written ("[trader, container]" or one word); empty faction or size: any. Weight is the group's weight of the macro.
struct JobShip {
    std::string macro, group, entry;
    int weight = 1;
};
std::vector<JobShip> job_ships(const pugi::xml_document& ships, const pugi::xml_document& groups, std::string_view faction,
                               std::string_view tags, std::string_view size);
const Field* find_field(const EntityKind& kind, std::string_view key);
bool reverts_with(const Field& f, std::string_view key);  // whether taking back the change of field `key` takes `f` back

}  // namespace x4
