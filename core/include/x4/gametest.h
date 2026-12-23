#pragma once
// "Test in the game": starts X4 so that it writes a log, and finds in what it says the messages that concern one mod.
// docs/formats/gamelog.md "Testing a mod"
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "x4/gamelog.h"

namespace x4 {

inline constexpr char kTestLog[] = "x4kit_test.txt";  // in the user folder; a name of its own: the player's debuglog.txt stays

// how the game is started with that log: through Steam when it is Steam's copy (started by itself it would hand over to
// Steam and lose the arguments), else X4.exe
struct GameStart {
    std::filesystem::path program;
    std::vector<std::string> arguments;
    bool steam = false;
};
// `steam`: the Steam folder, empty for the installed one. Throws MessageError when there is no X4.exe
GameStart game_start(const std::filesystem::path& game, const std::filesystem::path& steam = {});
void start_game(const GameStart& s);  // returns at once
bool game_running();

// What the game keeps of its own messages in uidata.xml (the debug log menu's list), written when it ends, with or without
// a log file: entries said since `since` (seconds since 1970). Tolerant like parse_game_log
GameLog parse_ui_log(std::string_view uidata, long long since = 0);

// by what a message of the game can be told to be about a mod
struct ModTraces {
    std::string dir;                             // its folder under extensions/, lower case
    std::unordered_set<std::string> files;       // normalized paths, as in the mod
    std::unordered_map<std::string, std::string> scripts;  // its Mission Director and AI scripts: name in lower case -> path
    std::unordered_set<std::string> ids;         // what it adds or changes, lower case (the caller's: project_summary)
    std::string text;                            // its XML, lower case
};
ModTraces mod_traces(const std::filesystem::path& folder, std::string_view dir);

struct LogFinding {
    enum class Kind { NoPlace, ManyPlaces, Patch, Model, Script, Interface, Other };
    Kind kind = Kind::Other;
    bool mine = false;       // about the mod
    std::string owner;       // the folder of the extension it names, lower case; empty: none
    std::string text;        // the first message of this sort
    std::size_t count = 0;
    std::size_t line = 0;
    std::string path;        // the file it names, as in the mod (libraries/wares.xml)
    std::string selector;    // the place a patch looked for
    std::string script, cue;
    std::string script_path;   // of the mod: md/<file>.xml
    int script_line = 0;
    std::string model;
    bool model_there = false;  // Model: the mod has the file
    std::vector<std::string> ids;  // of ModTraces::ids, those it names
};
const char* to_string(LogFinding::Kind k);

// the errors of a log by what they are about, alike ones together, in the order they first came, the mod's first.
// Left out: the missing signatures every mod has
std::vector<LogFinding> log_findings(const GameLog& log, const ModTraces& mod);

}  // namespace x4
