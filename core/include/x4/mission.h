#pragma once
// Missions: the Mission Director scripts (md/*.xml, merged) as a readable course of steps with the values one can
// change safely: texts, rewards, waiting times, difficulty, amounts. A script is a program, not a table, so only
// literals become form values; what the game computes stays an expression and is never turned into a number.
// docs/MISSIONS.md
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
#include "x4/entity_kind.h"
#include "x4/gamefs.h"
#include "x4/schema.h"
#include "x4/text.h"
#include "x4/xml.h"

namespace x4 {

enum class MissionValueType {
    Text,        // a {page,id} (or readtext.{page}.{id}) inside an expression: saving points it to a text of the mod
    GameText,    // the game's own text on a mission's page, changed in place in one language
    String,      // a quoted text in the script
    Number,      // a literal: the number alone, its unit in `unit`
    Integer,
    Bool,
    Choice,      // a difficulty: level.easy ...
    Ref,         // a game thing the script names (ware.x, faction.x, macro.x): `text` the entity's id, `ref` its kind
    Expression,  // computed by the game: shown and edited as it is written
};

struct MissionValue {
    // where it is: `Cue:actions[1]/do_if[2]/reward_player[1]@money`, `#n` the n-th text of an expression. The cue name is
    // unique in its script; the path counts same-named siblings inside that cue only, so other cues may come and go.
    // `~n`: the n-th literal of a longer expression (`$Ship.distanceto.{$Station} lt 5km`). A game text: `text:30157,1001`
    std::string key;
    std::string label;         // a catalog key, or a name from the script made readable
    MissionValueType type = MissionValueType::Expression;
    std::string text;          // Text: the reference as written; Number: without its unit; else the value
    std::string display;       // Text: what the player reads; Choice: the level's name
    std::string unit;          // "Cr", "s", "min", "km" ... as the script writes it
    bool has_game = false;     // the game without the project has this value too
    std::string game_text, game_display;
    std::string via;           // the value is a variable's: the cue that sets it
    std::string ref;           // Ref: the entity kind ("ware", "faction", "sector", "ship" ...)
    bool standing = false;     // a relation, -1 to 1 in the script: shown in the menu's points (Field::standing)
    bool percent = false;      // a share, 1 in the script is 100 %: shown as percent (Field::percent)
    bool bar = false;          // a slider beside the number (Field::bar): `min` and `max` are its ends
    bool spoken = false;       // GameText: a voice recording says it, which stays as it is
    double min = -std::numeric_limits<double>::infinity();
    double max = std::numeric_limits<double>::infinity();
};

// a condition in words: pieces to translate (catalog keys) and pieces to print as they are (names, numbers)
struct MissionWord {
    bool key = false;
    std::string text;
};

struct MissionCondition {
    std::string kind;  // "event", "check", "any", "all" (the last two: of the deeper ones that follow)
    int depth = 0;
    std::vector<MissionWord> words;
    std::vector<MissionValue> values;
};

struct MissionStep {
    std::string kind;       // "offer", "mission", "objective", "briefing", "reward", "end", "wait" ... (docs/MISSIONS.md)
    std::string label;      // catalog key
    std::string caption;    // readable detail: the objective's action, a ware's name
    std::string condition;  // the innermost condition it stands under, as the script writes it
    std::vector<MissionWord> words;  // that condition in words; for kind "if" the step's own
    bool technical = false; // inner workings: hidden until asked for
    std::vector<MissionValue> values;
    // the element, for MissionOp::at; what may be done with it as a whole ("remove", "duplicate", "up", "down", "after")
    std::string place;
    std::vector<std::string> can;
};

struct MissionTrigger {
    std::string label;   // catalog key: what starts the cue
    std::string detail;  // the cue or event it names
};

struct MissionCue {
    std::string name, title;
    std::string note;        // the script's own comment attribute
    std::string calls;       // a cue made from a library: its name
    int depth = 0;
    bool library = false;
    bool technical = false;  // a debug aid
    std::string frame;       // a part of the frame of a mission made here: catalog key
    std::string step;        // a step of a mission of one's own: the building block it was made from
    std::vector<std::string> can;  // as MissionStep::can; "insert": a block may go to the end of its actions
    std::vector<MissionTrigger> triggers;
    std::vector<MissionCondition> conditions;
    std::vector<MissionStep> steps;
};

// one text variant of a generic mission: the game picks one of them for each offer
struct MissionVariant {
    std::string name;
    std::vector<MissionValue> values;
};

struct MissionSummary {
    std::string id;       // the script's virtual path
    std::string name;     // readable: the mission's name, the game's name for the story, or what the script is about
    bool name_key = false;  // `name` is a catalog key, not the game's text
    std::string script;   // mdscript/@name
    std::string group;    // catalog key
    std::vector<std::string> missions;  // the names of the missions in it, for the search
    std::string source;   // the extension that brings the script; empty for the base game
    bool modified = false;
    bool own = false;     // the script is the project's own file: shown, not edited (docs/MISSIONS.md)
};

struct MissionData {
    MissionSummary summary;
    std::vector<MissionVariant> variants;
    std::vector<MissionCue> cues;  // in script order, children after their parent
};

struct MissionChange {
    std::string key;
    std::string text;                 // Text: new readable text, or a reference as MissionValue::text has it
    std::optional<std::string> was;   // the value the user saw; another one there now is an error, not an overwrite
};

// a change of what a script consists of, or a batch of values changed before the next such change
struct MissionOp {
    std::string kind;                   // "values", "insert", "remove", "duplicate", "move"
    std::vector<MissionChange> changes; // values
    std::string at;                     // a MissionStep::place ("Cue:actions[1]/reward_player[1]") or a cue ("Cue:")
    std::string block;                  // insert: MissionBlock::id
    std::map<std::string, std::string> values;  // insert: the block's fields
    int by = 0;                         // move: -1 up, 1 down
};

// what can be put into a mission (mission_blocks.cpp)
struct MissionBlock {
    std::string id, label;       // label: catalog key
    const char* help = nullptr;  // catalog key
    std::string where;           // "actions": into any script; "step": a step of a mission of one's own
    std::vector<Field> fields;
    std::string example;         // the passage of Egosoft's scripts it follows
    bool needs_mission = false;  // sets something at the mission itself: the script must name one
};
const std::vector<MissionBlock>& mission_blocks();
const std::vector<Field>& new_mission_fields();  // what a new mission asks for

struct MissionProjectChange {
    std::string id, name;           // the script (`name`: maybe a catalog key)
    std::string where;              // the cue, readable; a variant's name
    std::string key, label;         // empty: something the outline does not show
    std::string before, after;
};

// what a script is about without its document: kept for every script, the documents are not (30 MB of XML)
struct MissionScan {
    bool mission = false;
    std::string script;
    std::vector<std::string> names;  // name expressions of its offers and missions, variables followed
    std::vector<TextKey> variants;   // first texts of a generic mission's variants
    std::vector<std::uint32_t> pages;  // text pages its variants are on
    std::vector<std::string> groups;   // the mission groups it names (libraries/missiongroups.xml)
    std::set<std::uint32_t> lines;     // spoken lines and help texts, by their text id
};
// scans of the game without the project, shared by the stores of successive reloads (only the project changes)
struct MissionScanCache {
    std::mutex mutex;
    std::shared_ptr<const GameFs> base;
    std::map<std::string, MissionScan> scans;
    std::map<std::string, std::set<std::uint32_t>> pages;  // of each text file the project has a patch for
};

// Reads and edits the missions of one pair of game views, as EntityStore does for entities. Thread-safe.
class MissionStore {
public:
    MissionStore(std::shared_ptr<const GameFs> game, std::shared_ptr<const GameFs> base, std::string project_id,
                 std::function<std::shared_ptr<const TextDb>(int lang)> texts, std::shared_ptr<MissionScanCache> cache = {});

    std::vector<MissionSummary> list(int lang) const;  // scripts that offer or start a mission
    std::optional<MissionData> read(std::string_view id, int lang) const;
    // the script as it would be with changes not saved yet
    std::optional<MissionData> read(std::string_view id, int lang, const std::vector<MissionOp>& pending) const;
    // Applies changes to a copy of the merged script. Throws Error for an unknown place, a value of the wrong form or one
    // that is no longer what `was` says. A new text goes to the project's own page (entity.h, set_name).
    EditedFiles edit(std::string_view id, const std::vector<MissionChange>& changes, int lang) const;
    // The same for changes of the script's steps, one after the other: a place counts in the script as the operations
    // before it leave it. What comes out is checked against the game's own schema; a problem the script did not have
    // before is an Error, so nothing the game could not read is written.
    EditedFiles edit(std::string_view id, const std::vector<MissionOp>& ops, int lang) const;

    // a mission of the project's own: md/<file>.xml with its frame (offer, acceptance, end) and its steps ("step" blocks)
    struct NewMission {
        std::string file;  // letters, digits, _
        std::map<std::string, std::string> values;  // new_mission_fields()
        std::vector<std::pair<std::string, std::map<std::string, std::string>>> steps;  // block, its fields
    };
    EditedFiles create(const NewMission& mission, int lang) const;
    EditedFiles remove(std::string_view id) const;  // an own script
    // the script and its variants' texts as the game has them (in `lang`)
    EditedFiles revert(std::string_view id, int lang) const;

    // what the game's mission offers pay: the numbers of md/lib_reward_balancing.xml, and what share of the sum each kind
    // of mission takes (mission_rewards.cpp). The whole has the id kRewardScript
    struct RewardNumber {
        std::string group;  // "money", "relation" (a factor per difficulty), "rules"
        std::string level;  // "level.easy" ...
        MissionValue value;
    };
    struct RewardShare {
        MissionSummary mission;
        MissionValue value;           // percent
        bool costs_refunded = false;  // what the player spends is paid on top
    };
    struct Rewards {
        std::vector<RewardNumber> values;
        std::vector<RewardShare> shares;
    };
    static constexpr const char* kRewardScript = "md/lib_reward_balancing.xml";
    Rewards rewards(int lang) const;
    EditedFiles edit_rewards(const std::vector<MissionChange>& changes, int lang) const;
    EditedFiles revert_rewards(int lang) const;

    std::vector<MissionProjectChange> project_changes(int lang) const;
    bool is_mission(const std::string& path) const;
    bool own(const std::string& path) const;  // a file of the project, not of the game

    std::shared_ptr<const pugi::xml_document> document(const std::string& path, bool with_project = true) const;
    std::string script_name(const std::string& path) const { return scan(path).script; }  // mdscript/@name
    std::string project_dir() const;  // Extension::dir of the project: its own files are extensions/<dir>/

private:
    const MissionScan& scan(const std::string& path) const;
    std::string readable(std::string_view expression, int lang) const;
    MissionSummary summary(const std::string& path, const MissionScan& s, int lang) const;
    void change(EditedFiles& files, const std::string& path, const std::vector<MissionChange>& changes, int lang) const;
    void restructure(EditedFiles& files, const std::string& path, const MissionOp& op, int lang) const;
    void check(const pugi::xml_document& before, const pugi::xml_document& after) const;  // throws for new problems
    bool touched(const std::string& path) const;  // the project has a file at this path
    const std::set<TextKey>& changed_texts() const;  // game texts the project words differently, in any language
    bool only_new_pages(const std::string& text_file) const;  // the project's patch of it changes no text the game has

    std::shared_ptr<const GameFs> game_, base_;
    std::string project_;
    std::function<std::shared_ptr<const TextDb>(int)> texts_;
    std::shared_ptr<MissionScanCache> cache_;
    mutable std::mutex mutex_;  // guards the two maps
    mutable std::map<std::pair<std::string, bool>, std::shared_ptr<const pugi::xml_document>> documents_;
    mutable std::map<std::string, MissionScan> own_scans_;  // scripts the project touches
    mutable std::optional<std::set<TextKey>> changed_texts_;
    mutable std::shared_ptr<const Schema> schema_;  // loaded with the first change of steps
    using ForeignNames = std::map<std::string, std::set<std::string>>;
    std::shared_ptr<const ForeignNames> foreign_names() const;
    mutable std::mutex foreign_mutex_;
    mutable std::shared_ptr<const ForeignNames> foreign_;  // read with the first removal from a script of the game
};

// a script identifier as words: "$Reward_Ch7_Money" -> "Reward Ch7 Money", "AcceptMission" -> "Accept Mission"
std::string readable_name(std::string_view identifier);

}  // namespace x4
