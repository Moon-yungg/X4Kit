#pragma once
// Freely written scripts: every Mission Director script (md/*.xml, merged) and AI script (aiscripts/*.xml: how ships and
// people carry out orders) as a text and as cues or sections with their triggers and actions, what they name (wares,
// factions, sectors ...) and the way back from a thing to the scripts that name it.
// The missions (x4/mission.h) show what a player notices of some of these scripts; here is all of all of them.
// docs/SCRIPTS.md
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "x4/edited.h"
#include "x4/gamefs.h"
#include "x4/mission.h"
#include "x4/schema.h"
#include "x4/text.h"

namespace x4 {

// --- the text ---------------------------------------------------------------------------------------------------------

// A tag as it stands in a text that may be broken anywhere: somebody is typing in it. Views into that text.
struct ScriptTag {
    struct Attribute {
        std::string_view name, value;  // value: as written, entities not resolved
    };
    std::string_view name;
    std::size_t begin = 0, end = 0;  // from '<' to behind '>'
    std::vector<Attribute> attributes;
    bool closing = false, empty = false;  // </x>, <x/>
};
// every tag in order; comments, CDATA and declarations are passed over. Never throws, linear in the text
void scan_tags(std::string_view text, const std::function<void(const ScriptTag&)>& each);

// something an expression names outright, by the way it is written alone
struct ScriptLiteral {
    std::size_t pos = 0, len = 0;
    std::string key;  // "ware.x", "faction.x", "race.x", "macro.x" (lower case), "class.x", "{page,id}", "md.Script"
    std::string cue;  // of "md.Script.Cue"
};
std::vector<ScriptLiteral> script_literals(std::string_view expression);

// a line and a column as an editor counts them: from 1, in UTF-16 units
struct ScriptPosition {
    std::uint32_t line = 1, column = 1;
};

// --- one script -------------------------------------------------------------------------------------------------------

struct ScriptThing {
    std::string kind;  // an entity kind, or "text", "script", "cue", "character"; empty: it has a name but no page
    std::string id, name;
};
struct ScriptMark {  // a name in the text
    ScriptPosition at;
    std::uint32_t length = 0;
    std::string key;  // ScriptAnalysis::things
    std::string cue;  // the cue it stands in
};
struct ScriptProblem {
    ScriptPosition at;
    std::uint32_t length = 0;
    std::string element;            // which one it is about; may be empty
    std::string message;            // catalog key with %1, %2 for `args`
    std::vector<std::string> args;
    bool known = false;  // the saved script has it as well: not this change's doing
    bool warning = false;  // allowed by the game, but it upsets saved games (AI scripts)
};
struct ScriptAnalysis {
    bool readable = false;  // it is XML; else one problem says where it breaks
    std::vector<ScriptProblem> problems;
    std::vector<ScriptMark> marks;
    std::map<std::string, ScriptThing> things;
};

struct ScriptSummary {
    std::string id;      // the virtual path
    std::string name;    // readable
    bool name_key = false;
    std::string file;    // its name without ending
    std::string group;   // a catalog key, or an extension's name (`group_key` false)
    bool group_key = true;
    std::string source;  // the extension that brings it; empty: the base game
    bool ai = false;     // an AI script
    bool mission = false, modified = false, own = false;
    std::vector<std::string> missions;  // the names of the missions in it, for the search
};

// a piece of a value: text as written, a word to translate, or a thing with a page
struct ScriptPiece {
    std::string text;
    bool key = false;
    std::string kind, id;
};
struct ScriptNode {  // an element or a comment, in the script's order
    std::string at;  // the place for ScriptOp: element numbers from the root, "0/2/1"; empty for a comment
    std::string name;
    std::string label;  // catalog key; empty: the element's own name will do
    int depth = 0;
    std::uint32_t line = 1;
    struct Attribute {
        std::string name, value;
        std::vector<ScriptPiece> pieces;  // the value with what it names, when it names something
    };
    std::vector<Attribute> attributes;
    std::vector<ScriptPiece> words;  // a condition in words
    std::string comment;             // of a comment; a text element's own text
};

struct ScriptOp {
    std::string kind;  // "set", "insert", "remove", "move", "duplicate", "rename" (a cue, with what names it)
    std::string at;    // insert: the parent
    std::string into;  // insert: a part of the cue at `at`, made when it is missing: "conditions", "actions", "cues"; of an
                       // AI script's handler or attention likewise, "interrupts", "params" of the script or its order
    int index = -1;    // insert: before the n-th element; -1: at the end
    std::string name;  // insert: the element; rename: the new name
    std::map<std::string, std::optional<std::string>> values;  // set, insert: attributes; nullopt takes one away
    int by = 0;        // move: -1 up, 1 down; steps into and out of blocks (do_if ...)
};

// where a new script begins (docs/SCRIPTS.md, "New scripts")
struct NewScript {
    std::string file;                 // letters, digits, _
    std::string start;                // "empty", "start", "event", "repeat", "count"; AI scripts: "order", "aiscript"
    std::string event;                // event: the element, with its attributes
    std::map<std::string, std::string> values;  // of the event; "interval", "begin", "step" in the others
    std::string title{};              // order: its name for the player
};

// a readable name for an element, as a catalog key; empty: it has none
const char* script_element_label(std::string_view element);

// --- all scripts ------------------------------------------------------------------------------------------------------

// what a script names, without its document: kept for every script
struct ScriptScan {
    std::string name;  // mdscript/@name
    std::set<std::string> handlers, actions, conditions, orders;  // an AI script's: what its library offers all others, its order
    std::map<std::string, std::map<std::string, std::uint32_t>> names;  // ScriptLiteral::key -> cue -> how often
    std::map<std::string, std::uint32_t> elements;                      // how often each element is used
};
// of the game without the project, shared by the stores of successive reloads
struct ScriptScanCache {
    std::mutex mutex;
    std::shared_ptr<const GameFs> base;
    std::map<std::string, std::shared_ptr<const ScriptScan>> scans;
};

struct ScriptUse {
    ScriptSummary script;
    std::string name;  // the script's own name
    std::vector<std::pair<std::string, std::uint32_t>> cues;  // where, how often
    std::vector<std::string> keys;                            // how it is written there
    std::uint32_t count = 0;
};
struct ScriptUses {
    std::vector<ScriptUse> scripts;   // that name the thing itself
    std::string class_key;            // "class.satellite": what else reaches it
    std::vector<ScriptUse> by_class;  // that name its class
    double seconds = 0;               // the index took, when this call built it
};

struct ScriptText {  // a text of the project's own page
    TextKey key;
    std::map<int, std::string> wording;  // by language, readable
    std::uint32_t used = 0;              // in the mod: scripts, entities, menus, panels, Lua
};

// Reads and edits the scripts of one pair of game views. Thread-safe.
class ScriptStore {
public:
    using ClassOf = std::function<std::string(const std::string& macro)>;  // the class of a macro ("satellite"), for uses()
    ScriptStore(std::shared_ptr<const MissionStore> missions, std::shared_ptr<const GameFs> game, std::shared_ptr<const GameFs> base,
                std::string project_id, std::function<std::shared_ptr<const TextDb>(int lang)> texts, ClassOf class_of = {},
                std::shared_ptr<ScriptScanCache> cache = {});

    std::vector<ScriptSummary> list(int lang) const;
    std::optional<ScriptSummary> find(std::string_view id, int lang) const;

    // the script as the game sees it, formatted; `version` changes with it
    struct Source {
        std::string text, version;
    };
    Source source(std::string_view id) const;

    // The names and the problems of an edited text of script `id`. Never throws for what is in the text
    ScriptAnalysis analyze(std::string_view id, std::string_view text, int lang) const;
    // its elements; throws Error when it is no XML
    std::vector<ScriptNode> outline(std::string_view text, int lang) const;
    // The text after one change of its elements, formatted, or the first problem it did not have before
    struct Applied {
        std::string text;
        std::string at;  // the element it was about, where it stands now
        std::optional<ScriptProblem> refused;
    };
    // `id`: the script the text is of; what an insertion into an AI script needs for saved games is added by it
    Applied apply(std::string_view text, const ScriptOp& op, std::string_view id = {}) const;

    // Turns an edited text into the files to write. `version`: what the text was made from; another script there by now is an
    // Error. Problems that are not `known` are an Error too unless `force`; text that is no script always is.
    EditedFiles edit(std::string_view id, std::string_view text, std::string_view version, bool force) const;
    struct Created {
        std::string id;
        EditedFiles files;
    };
    Created create(const NewScript& script, int lang = kEnglish) const;  // lang: of the texts it writes
    EditedFiles remove(std::string_view id) const;  // an own script
    EditedFiles revert(std::string_view id) const;  // the game's script without the project's changes

    // what the game's schema offers at a place, by element names from the root; ai: the AI scripts' schema
    std::optional<SchemaElement> describe(const std::vector<std::string>& path, bool ai = false) const;
    std::map<std::string, std::uint32_t> element_counts(bool ai = false) const;  // how often the game's scripts use each element

    // The scripts that name an entity. Builds the index of all scripts first when it is not there; `wait` false: nullopt
    // while another call builds it
    std::optional<ScriptUses> uses(std::string_view kind, std::string_view id, int lang, bool wait = true) const;
    // the same for names as scripts write them ("macro.cluster_01_macro")
    std::optional<ScriptUses> naming(const std::vector<std::string>& keys, int lang, bool wait = true) const { return uses_of(keys, {}, lang, wait); }

    // texts of one's own for scripts: they stand on the page X4Kit keeps for the project
    std::vector<ScriptText> texts() const;
    std::pair<TextKey, EditedFiles> add_text(std::string_view text, int lang) const;
    EditedFiles set_text(TextKey key, std::string_view text, int lang) const;
    EditedFiles remove_text(TextKey key) const;  // Error while something of the mod names it

    // what an expression's literal stands for; nullopt: nothing that has a name here
    std::optional<ScriptThing> thing(const std::string& key, int lang) const;
    bool is_script(std::string_view id) const;
    bool own(std::string_view id) const { return missions_->own(normalize_path(id)); }

private:
    std::optional<ScriptUses> uses_of(const std::vector<std::string>& keys, const std::string& macro, int lang, bool wait) const;
    struct Index;
    std::shared_ptr<const Index> index(bool wait, double* seconds = nullptr) const;
    std::shared_ptr<const Schema> schema(bool ai) const;
    std::shared_ptr<const ScriptScan> scan(const std::string& path) const;
    bool touched(const std::string& path) const;
    std::vector<std::pair<SchemaProblem, std::string>> ai_problems(const pugi::xml_document& doc) const;  // with the element's name
    std::vector<std::string> keys_of(std::string_view kind, std::string_view id, std::string* macro) const;
    // problems of `after` that `before` does not have, `known` ones too when asked
    std::vector<ScriptProblem> problems(const pugi::xml_document* before, const pugi::xml_document& after, std::string_view text, bool known) const;
    std::uint32_t own_page() const;
    Created create_ai(const NewScript& script, const std::string& dir, int lang) const;
    void refuse_problems(const pugi::xml_document& doc) const;

    std::shared_ptr<const MissionStore> missions_;
    std::shared_ptr<const GameFs> game_, base_;
    std::string project_;
    std::function<std::shared_ptr<const TextDb>(int)> texts_;
    ClassOf class_of_;
    std::shared_ptr<ScriptScanCache> cache_;
    mutable std::mutex mutex_;        // guards what follows
    mutable std::shared_ptr<const Schema> schemas_[2];
    mutable std::map<std::pair<std::string, int>, std::optional<ScriptThing>> things_;
    mutable std::mutex build_mutex_;  // one build of the index at a time
    mutable std::shared_ptr<const Index> index_;
};

// The scripts that name an entity, and which of them that breaks when it is removed (one that names only the macro of a ship
// goes on while the game has that: EntityUses::macro_stays). nullopt as ScriptStore::uses
struct EntityScriptUse {
    ScriptUse use;
    bool breaks = true;
};
std::optional<std::vector<EntityScriptUse>> scripts_of(const ScriptStore& scripts, const EntityStore& store, std::string_view kind, std::string_view id,
                                                        bool macro_stays, int lang, bool wait = true);

}  // namespace x4
