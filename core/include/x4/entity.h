#pragma once
// Game entities (a ware, a ship, a faction ...) as forms: what a modder edits, without files or XML in sight. What a kind
// is stands in entity_kind.h, what a save writes in edited.h. The store reads an entity's values from the merged game and turns edited values back
// into edited documents, from which make_diff writes the patches. docs/ENTITIES.md
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "x4/ani.h"
#include "x4/edited.h"
#include "x4/entity_kind.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/message.h"
#include "x4/orders.h"
#include "x4/text.h"
#include "x4/xml.h"

namespace x4 {

struct EntityValue {
    bool present = false;   // the attribute or element exists
    std::string text;       // the value as the file writes it
    std::string display;    // what the player reads: a resolved name, a referenced entity's name; else empty
    bool nowhere = false;   // the file has no place for it (Field::within)
    std::string source;     // Name: the text to edit where it has forms by gender ("[mp:Herold|fp:Heroldin]"), else empty
    std::vector<std::map<std::string, EntityValue>> rows;  // Rows
    std::string from = {};  // only on the way in: the name a row had before it was renamed, so that it stays the same row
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
    std::shared_ptr<const std::map<std::string, std::string>> sectors_of_zones() const;  // both lower case, by the maps
    mutable std::shared_ptr<const std::map<std::string, std::string>> sectors_of_zones_;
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
    std::string group_told(const EntityKind& kind, const pugi::xml_node& row) const;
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
    // which extension's patch brings a row, by its id: EntitySummary::source
    using Bringers = std::map<std::string, std::string, std::less<>>;
    std::shared_ptr<const Bringers> bringers(const EntityKind& kind) const;
    // whether a row is of the kind: by EntityKind::accept, or what else tells a mod's
    bool counts(const EntityKind& kind, const pugi::xml_node& row, const std::string& id) const;
    bool macro_file(std::string_view path) const;  // macros are in it: by its folder, or because the index leads there
    mutable std::map<std::pair<std::string, std::string>, std::shared_ptr<const Bringers>> bringers_;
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
