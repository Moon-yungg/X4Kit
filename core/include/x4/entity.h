#pragma once
// Game entities (a ware, a ship, a faction ...) as forms: what a modder edits, without files or XML in sight. A kind
// is a declarative description (EntityKind): where its rows are, which fields a form shows, which of them live in a
// second file (a ship's macro). The store reads an entity's values from the merged game and turns edited values back
// into edited documents, from which make_diff writes the patches. docs/ENTITIES.md
#include <array>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "x4/ani.h"
#include "x4/files.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/message.h"
#include "x4/orders.h"
#include "x4/text.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"

namespace x4 {

// marks a UI text in a description: English, the key of the translation catalogs (frontend/src/i18n.test.ts collects
// every L("...") and checks that each language has it)
constexpr const char* L(const char* text) { return text; }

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
    bool lower_macros = false;         // the game finds the macros and places these rows name only in lower case
    std::string name = "@name";        // where the readable name is (a text reference)
    std::string description;           // likewise, for the header
    std::string icon;                  // XPath of the icon name (row element, else the macro's: see icon_part)
    int icon_part = 0;
    std::string icon_prefix;           // instead of `icon`: the game's picture of a macro, "module_" + its name
    std::string group;                 // XPath of the value the navigator groups by
    // instead of `group`: a catalog key per row (ships by size)
    std::function<const char*(const pugi::xml_node&)> group_of;
    // another spelling of a row's id: tried when no row has the id itself (a zone macro stands for its sector)
    std::function<std::string(std::string_view)> alias;
    // instead of `icon`: worked out per row
    std::function<std::string(const pugi::xml_node&)> icon_of;
    // only there for references to name and pick (wares of one sort, pictures): no page, no changes of its own
    bool lookup = false;
    // its rows stand for something made elsewhere (a place on the map, a place of the interface): a second one would be of nothing
    bool no_copy = false;
    // the file itself is the one row (`rows` = "/*") and this its id: a page of settings, neither copied nor taken out
    std::string only;
    bool holds_others = false;  // rows of other kinds stand within its own: a change to them is not one of its
    // "New" without a template: a copy of this plain one of the game less these children and attributes ("@tags"); empty: only copies
    std::string blank;
    std::vector<std::string> blank_without;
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
    std::string macro_ref;             // XPath of the linked macro's name ("component/@ref"): part 1
    // a name made of other entities ("Argon Prime - Hatikvah's Choice"): `name(kind, id)` gives a name of one
    std::function<std::string(const pugi::xml_node& row, const std::function<std::string(const char* kind, std::string_view id)>& name)> name_text;
    // a row without a name of its own (modules.xml): the macro whose identification names it
    std::function<std::string(const pugi::xml_node& row,
                              const std::function<std::shared_ptr<const pugi::xml_document>(const std::string&)>& open)> name_macro;
    std::function<bool(const pugi::xml_node&)> accept;  // which rows are of this kind (all when empty)
    std::vector<Section> sections;
    std::vector<std::string> compare;  // keys of the fields that tell its entities apart: the table's columns to begin with
};

// every kind X4Kit can edit, in navigator order (core/src/entities/*.cpp)
const std::vector<EntityKind>& entity_kinds();
const EntityKind* find_entity_kind(std::string_view id);
// (not from the result of a call: it points into the row or the kind)
inline const char* row_id(const EntityKind& kind, const pugi::xml_node& row) {
    return !row ? "" : kind.only.empty() ? row.attribute(kind.id_attribute.c_str()).value() : kind.only.c_str();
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

struct EntityValue {
    bool present = false;   // the attribute or element exists
    std::string text;       // the value as the file writes it
    std::string display;    // what the player reads: a resolved name, a referenced entity's name; else empty
    std::string source;     // Name: the text to edit where it has forms by gender ("[mp:Herold|fp:Heroldin]"), else empty
    std::vector<std::map<std::string, EntityValue>> rows;  // Rows
    // Field::spoken, only on the way in: new recordings (.wav or .ogg) by language; an empty one takes the mod's out
    std::map<int, std::vector<std::uint8_t>> voice = {};
};
bool operator==(const EntityValue& a, const EntityValue& b);  // text and rows; display is derived

struct EntitySummary {
    std::string id, name, group, icon;
    std::string group_name;            // the group as the navigator shows it: a readable name, or a catalog key
    bool modified = false;             // the project changes it
    bool added = false;                // the project adds it
    std::string source;                // the extension that adds the entity; empty for the base game
    std::string macro;                 // its linked macro's name, for references by it (Field::ref_by)
    std::string kind;                  // a lookup kind's row: the kind that has a page for it, if any
};

struct EntityData {
    const EntityKind* kind = nullptr;
    EntitySummary summary;
    std::string description;
    std::string macro, macro_path;     // part 1, when linked
    std::string component_path;        // part 2, when the kind has fields there
    std::string shot, shot_path;       // part 3: the projectile's macro, likewise
    std::string motion_path;           // part 4: "<source geometry>.ani", likewise
    std::map<std::string, EntityValue> values;       // by field key, with the project
    std::map<std::string, EntityValue> game_values;  // without it (empty for an entity the project adds)
};

// all entities of a kind side by side, some of their fields as columns
struct EntityTable {
    struct Row {
        EntitySummary summary;
        std::vector<EntityValue> values, game;  // by column, with the project and without (empty: the project adds it)
    };
    std::vector<const Field*> fields;
    std::vector<Row> rows;  // in the file's order
};

struct EntityChange {
    std::string key;
    EntityValue value;  // Name: `text` holds the new readable text, not a reference
    // Field::fixed_rows: the rows as they were when the form began to change them. Only what differs from these is written: another
    // form of the same model (its other variants share the rows) may have been saved meanwhile
    std::optional<EntityValue> base = {};
};
struct EntityEdit {
    const EntityKind* kind = nullptr;
    std::string id;
    std::vector<EntityChange> changes;
};

// edited documents of one or more changes, by virtual path; each becomes the project's patch for that path. A file of
// the project's own ("extensions/<id>/...", a duplicated ship's macro) is written whole; a null document deletes it
using EditedFiles = std::map<std::string, XmlDoc>;

// Writes each edited document as the project's patch against the game without it. Every patch is made before the first
// is written, so a failure leaves the project as it was; a patch without operations is removed from the project.
struct WrittenPatch {
    std::string path;
    std::size_t ops = 0;  // 0: nothing differs from the game any more
};
DiffOptions project_diff_options(std::string_view path);  // how the patch of this file is made
// The patch the project gets for one game file: the mod's patch there as it is, with only the operations of this edit
// added (a replace of a value the mod set already takes the new value in place); the whole difference to the game
// when there is none yet. Over a patch that is there it never writes the whole difference: when the additions would
// not give `edited` (operations that miss in this game may still miss), it throws Error and nothing is written.
// Empty `text`: nothing differs from the game any more. A mod's patches stay the author's: comments, order, `if`;
// a patch X4Kit wrote itself (byte for byte what it would write now) is written anew as a whole. A whole file of the
// mod's (<index> instead of <diff>), which the game appends, becomes the patch that says the same, the author's text in it as it was.
// Texts of a mod that has them in one t/0001.xml go there: a file for one language beside it would hide it (GameFs::any_language)
struct ProjectPatch {
    std::string text;
    std::size_t ops = 0;   // of the whole patch
    std::size_t added = 0; // by this edit
    bool whole = false;
    std::string fresh;               // the operations this edit writes, as they stand in `text`
    std::vector<std::string> taken;  // operations of the mod's patch that this edit takes out or rewrites, as written
    std::string file;                // where it belongs in the project
};
// the bytes of one operation of a patch parsed from `text` (offsets from that parse): from its '<' to the end of its
// element, with the rest of its line when `whole_line` and the line held nothing else; nullopt when they do not match
std::optional<std::pair<std::size_t, std::size_t>> patch_op_span(std::string_view text, pugi::xml_node op, bool whole_line);
ProjectPatch project_patch(const GameFs& base, const std::filesystem::path& project, const std::string& path,
                           const pugi::xml_document& edited);

// `more`: other files of the same edit (a model, its note), already written beside their places: they take effect together
std::vector<WrittenPatch> write_project_files(const GameFs& base, const std::filesystem::path& project, const EditedFiles& files,
                                              FileSet* more = nullptr);

// one change the project makes, in words the page can print
struct ProjectChange {
    std::string kind, id, name;     // the entity; empty kind: a file no kind describes
    std::string path;               // the patched file
    std::string field, label;       // the field's key and label; empty: the whole entity or an unknown place
    std::string action;             // "changed", "added", "removed"; "missing": it patches a file the game lacks;
                                    // "broken": it is no XML (`after` says where)
    std::string before, after;      // readable values for a changed field (a choice or yes/no: a catalog key)
    std::string target;             // the node, for the advanced view
    std::string where;              // of a mission: which step
};

// what names an entity, elsewhere in the game's files (the scripts: ScriptStore::uses)
struct EntityUse {
    std::string kind, id, name;  // who does; empty kind: no kind describes it, `id` is what the file calls it
    std::string path;            // the file
    bool by_macro = false;       // by its macro only: goes on working while the macro is there (EntityUses::macro_stays)
    bool page = false;           // it has a page of its own
    bool minor = false;          // advertising signs, colours of clothes, who stands around: nobody misses it, no reason to warn
};
struct EntityUses {
    std::vector<EntityUse> uses;  // by kind, then by name
    bool macro_stays = false;     // removing it leaves its model and values in the game: only its ware goes
};

// Reads and edits entities of one pair of game views. Thread-safe; merged documents are kept while the store lives.
class EntityStore {
public:
    // `game`: with the project; `base`: without it. `texts` gives a language's texts of the game view.
    EntityStore(std::shared_ptr<const GameFs> game, std::shared_ptr<const GameFs> base,
                std::shared_ptr<const AssetIndex> index, std::string project_id,
                std::function<std::shared_ptr<const TextDb>(int lang)> texts);

    std::vector<EntitySummary> list(const EntityKind& kind, int lang) const;
    std::vector<FieldChoice> choices(const Field& f, int lang) const;  // the field's own, then those of Field::found_in
    std::vector<EntitySummary> removed(const EntityKind& kind, int lang) const;  // the game's that the project took out (put_back)
    std::optional<EntityData> read(const EntityKind& kind, std::string_view id, int lang) const;
    // the other entities of the kind that fire the same projectile: a change of it (part 3) is theirs, too. Empty for a
    // copy that gets its own with the first change
    std::vector<EntitySummary> same_shot(const EntityKind& kind, std::string_view id, int lang) const;
    // `fields`: keys, empty for EntityKind::compare. Throws Error for an unknown one and for lists of rows
    EntityTable table(const EntityKind& kind, const std::vector<std::string>& fields, int lang) const;

    // Applies changes to copies of the merged documents. Throws Error for an unknown field, a readonly one or a value
    // outside its range. A changed Name writes a text of the project's own page in `lang` and in English.
    EditedFiles edit(const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes, int lang) const;
    // several entities at once: each file once, with all changes. An Error names the entity it is about
    EditedFiles edit(const std::vector<EntityEdit>& edits, int lang) const;
    // a copy of entity `from` under a new id; a kind with a macro gets a macro file of its own, so that the copy's
    // values are its own
    // `without`: fields the copy does not take over (what unlocks a game start)
    EditedFiles duplicate(const EntityKind& kind, std::string_view from, std::string_view new_id, std::string_view name,
                          int lang, const std::vector<std::string>& without = {}) const;
    // a plain new one (EntityKind::blank)
    // `like`: an element from elsewhere whose children it gets
    EditedFiles create(const EntityKind& kind, std::string_view new_id, std::string_view name, int lang, const pugi::xml_node& like = {}) const;
    EditedFiles remove(const EntityKind& kind, std::string_view id) const;

    // after a reload: the documents `before` has read that are still the same (the game's own, and those the project
    // touches neither then nor now), so that a save does not read them all anew
    void take_over(const EntityStore& before);

    // What names an entity; also one that the project has removed. Reads the libraries and all macros at the first call
    // (about a second), after a save only the changed ones. `kind`: also "character" (`id`: its macro)
    EntityUses uses(std::string_view kind, std::string_view id, int lang) const;

    // everything the project's patches change, in entity terms where a kind describes the file
    std::vector<ProjectChange> project_changes(int lang) const;

    // values of what the project adds or changes that cannot be true together: a minimum above its maximum, an average
    // price outside of the two. The game loads them without a word. What the game itself has that way is not told
    struct Contradiction {
        std::string kind, id, name;  // the entity
        std::string field, label;    // the first of the fields it is about and its label (a catalog key)
        Message message;
    };
    std::vector<Contradiction> contradictions(int lang) const;

    // the tracks a ship would have with these rows of "motions", by its <source geometry>: to be seen before they are saved
    std::optional<std::pair<std::string, std::vector<AniTrack>>> motion_tracks(const EntityKind& kind, std::string_view id, const EntityValue& rows, int lang) const;

    // a ship whose turrets fold out and never fire: it has nobody to give them targets (docs/ENTITIES.md, "Who fires the turrets")
    bool turrets_without_officer(const EntityKind& kind, std::string_view id) const;

    // a {page,id} value as the player reads it; any other text as it is
    std::string readable(std::string_view raw, int lang, bool forms = false) const;  // forms: keep those by gender

    // the tasks ships can have, by the AI scripts of the game view; read once
    std::shared_ptr<const std::vector<OrderInfo>> orders() const;

    // the merged document of a path in the game view (with the project) or the base view
    std::shared_ptr<const pugi::xml_document> document(const std::string& path, bool with_project = true) const;

    // whether a path is a file the project itself brings, in contrast to a patch of a game file
    bool own_file(std::string_view path) const;
    bool exists(const std::string& path) const;  // in the game view
    const std::string& project() const { return project_; }  // its id; empty: none is open
    // the folder name its own files stand under (extensions/<dir>/); the id when the game view does not have it
    std::string project_dir() const;
    const AssetIndex& index() const { return *index_; }
    const GameFs& base() const { return *base_; }
    const GameFs& game() const { return *game_; }  // with the project
    // the open project's folder, as the game view loads it; empty without one
    std::filesystem::path project_folder() const;
    // the operations of the project's patch of `path` that change this entity (its row, inside it, or adding it), as the
    // author wrote them: what "What gets written" shows of the mod's own work
    std::vector<std::string> patch_lines(const EntityKind& kind, std::string_view id, const std::string& path) const;

    // The project's texts that nothing of the project names any more once `files` are written (a removed entity's name, a
    // name given back to the game): the text files without them, to be written after `files`. Only texts on the page
    // X4Kit made and only those these very edits let go: a text a script builds the reference to is never guessed away
    EditedFiles unused_texts(const EditedFiles& files) const;

    // How ships come to and leave a landing pad, for all ships that have it: the cells `line`, `leave` and `path` of the ships' field
    // `pads`. An entry per landing place (or path, in the order of LandingPad) with ";" between them; empty: as the pad has it
    struct PadPoints {
        std::string line, leave, path;
        bool empty() const { return line.empty() && leave.empty() && path.empty(); }
        bool operator==(const PadPoints&) const = default;
    };
    bool has_pad(const std::string& pad) const;
    PadPoints pad_points(const std::string& pad) const;
    EditedFiles edit_pad(const std::string& pad, const PadPoints& points) const;

    // puts back an entity of the game that the project took out
    EditedFiles put_back(const EntityKind& kind, std::string_view id) const;

private:
    struct FileUses;
    struct UsesIndex {
        std::map<std::string, std::shared_ptr<const FileUses>> files;
        std::map<std::string, std::pair<const EntityKind*, std::string>> by_macro;  // lower case
    };
    std::shared_ptr<const FileUses> read_uses(const std::string& path) const;
    std::shared_ptr<const UsesIndex> uses_index() const;
    std::shared_ptr<const pugi::xml_document> motions(const pugi::xml_node& component, bool with_project, std::string* path = nullptr) const;
    const GameFs* motion_files(const std::string& path) const;  // whose .ani counts as the original; null: nobody has one
    void edit_motions(EditedFiles& files, const Field& f, const EntityValue& value, const std::string& macro_file, const std::string& macro_name, const EntityKind& kind, const EntityValue* from = nullptr) const;
    void edit_into(EditedFiles& files, const EntityKind& kind, std::string_view id, const std::vector<EntityChange>& changes, int lang) const;
    bool same_without_project(const std::string& path) const;
    pugi::xml_node find_row(const pugi::xml_document& doc, const EntityKind& kind, std::string_view id) const;
    std::vector<std::string> scripts_naming(std::string_view id) const;
    pugi::xml_node referenced(const Field& f, const EntityKind& kind, const std::string& value) const;
    std::string macro_path(const EntityKind& kind, const pugi::xml_node& row, std::string* macro) const;
    std::string component_path(const pugi::xml_node& macro) const;
    std::string shot_path(const pugi::xml_node& macro, std::string* shot) const;
    pugi::xml_node shot_to_edit(EditedFiles& files, const std::string& macro_file, const std::string& macro, bool own_one = false) const;
    struct Hangar {
        std::string name, path;
        std::shared_ptr<const pugi::xml_document> doc;  // keeps `macro`
        pugi::xml_node macro;                           // null: the ship has none of that size
    };
    Hangar hangar_of(const pugi::xml_node& ship, std::string_view size, bool with_project, const EditedFiles* files = nullptr) const;
    // <pads><pad name="con_..." macro="dockarea_..."><offset/></pad></pads>: what the ship's macro hangs on its component there
    std::shared_ptr<const pugi::xml_document> pads_of(const pugi::xml_node& ship, const pugi::xml_node& component, bool with_project = true) const;
    PadPoints points_of(const std::string& hangs, bool with_project = true) const;  // of a pad or its copy
    void restore_bays(EditedFiles& files, const std::string& pad) const;  // for all ships with that pad: its approach as it was
    void drop_pad(EditedFiles& files, const std::string& pad, const std::string& ship) const;  // a copy (kPadCopy) no other ship has
    // the approach of one pad; returns the macro that hangs on the ship then
    std::string point_pad(EditedFiles& files, const std::string& pad, const PadPoints& points, bool whole, const std::string& ship, const std::set<std::string>& taken) const;
    void edit_pads(EditedFiles& files, const Field& f, const EntityValue& value, const std::string& macro_file, const std::string& macro_name, const EntityKind& kind, const EntityValue* from = nullptr) const;
    // whether another macro of the project hangs something on this place of the same component
    bool place_in_use(const EditedFiles& files, std::string_view component, std::string_view place) const;
    // calls `each` with every ship macro the project writes, as `files` have it; false from it ends the walk
    void own_macros(const EditedFiles* files, const std::function<bool(const pugi::xml_node&)>& each) const;
    bool small_ship_has_pad(const EditedFiles* files) const;  // one X4Kit gave it
    void settle_docking(EditedFiles& files) const;  // the orders to dock take small ships as a destination while one of the project has a pad
    bool hangar_in_use(std::string_view name, std::string_view but_for_ship) const;  // by a macro the project writes
    bool hold_shared(const EditedFiles& files, std::string_view name, std::string_view but_for_ship) const;  // by any other ship of the game or a mod
    void drop_hangar(EditedFiles& files, const Hangar& hangar, const std::string& ship, bool made = false) const;  // made: X4Kit gave it to a ship that had none
    void edit_hangar(EditedFiles& files, const Field& f, const EntityValue& value, const std::string& macro_file, const std::string& macro_name, const EntityKind& kind) const;
    bool lacks_officer(const pugi::xml_node& component, const std::string& ship_class) const;
    pugi::xml_node component_to_edit(EditedFiles& files, const std::string& macro_file, const std::string& macro) const;
    const char* group_of_macro(const EntityKind& kind, const pugi::xml_node& row) const;  // size group by macro class or component tags
    std::string icon_of(const EntityKind& kind, const pugi::xml_node& row) const;
    EntityValue value_of(const Field& f, const pugi::xml_node& element, int lang) const;
    std::string name_of(const EntityKind& kind, const pugi::xml_node& row, int lang) const;
    // `whose`: the elements the name is of: one that others name, too, gets a text of its own
    std::string set_name(EditedFiles& files, const std::string& current, const std::string& text, int lang, const std::vector<pugi::xml_node>& whose = {}) const;
    // the same for a name with recordings: gives the reference that stands in the file then. `in_place`: a text of the game stays the one
    // it is and gets the recording (an entity of the game); else the entity gets a text of its own
    std::string set_spoken(EditedFiles& files, const std::string& current, const EntityValue& value, int lang, const std::vector<pugi::xml_node>& whose, bool in_place) const;

    std::shared_ptr<const GameFs> game_, base_;
    bool same_others_ = false;  // both views load the other extensions alike
    std::shared_ptr<const AssetIndex> index_;
    std::string project_;
    std::function<std::shared_ptr<const TextDb>(int)> texts_;
    mutable std::mutex mutex_;
    mutable std::map<std::pair<std::string, bool>, std::shared_ptr<const pugi::xml_document>> documents_;
    // rows by what Field::ref_by reads in them, lower case, per kind and path; the documents above keep the nodes alive
    using RowsByValue = std::map<std::string, pugi::xml_node>;
    mutable std::map<std::pair<std::string, std::string>, std::shared_ptr<const RowsByValue>> by_value_;
    mutable std::shared_ptr<const std::vector<OrderInfo>> orders_;
    mutable std::mutex uses_mutex_;
    mutable std::shared_ptr<const UsesIndex> uses_;
    mutable std::map<std::string, std::shared_ptr<const FileUses>> known_uses_;  // taken over, until the index is made
};

// one value at a simple path below an element ("price/@min", "production[@method='default']/@time", "text()"; a step
// "connection[macro='bridge_']" is the first one with a <macro> whose ref starts so, and is never created);
// set creates missing elements and attributes, an empty value removes the attribute
// "@ref#0" to "#3": one part of an id "<size>_<ware>_<yield>_<speed>", counted from its end as a size has a "_" itself;
// setting one of an id not there yet fills up the others
// a path that begins with "//" starts at the first such element anywhere below, which is never created
// "angles()": the <quaternion> of an <offset> as "yaw pitch roll" in degrees (angles_text)
std::optional<std::string> get_path(const pugi::xml_node& element, std::string_view path);
void set_path(pugi::xml_node element, std::string_view path, std::string_view value);

// A rotation as a form shows it, "yaw pitch roll" in degrees to two digits: first about the way it looks (+z), then
// up (+) or down, then sideways (+: to the right, +x). frontend/src/angles.ts does the same for the page
std::string angles_text(const std::array<float, 4>& q);
std::array<float, 4> angles_rotation(std::string_view text);  // throws Error for anything but three numbers within a turn

}  // namespace x4
