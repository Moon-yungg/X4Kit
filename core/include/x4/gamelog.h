#pragma once
// The game's debug log (debuglog.txt in the user folder) and the user folder itself. docs/formats/gamelog.md
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace x4 {

// Documents\Egosoft\X4\<id> with the newest activity (several ids when several accounts played); empty if none.
// On Linux ~/.config/EgoSoft/X4/<id>, and the same folder of Windows' X4 inside its Proton prefix
std::filesystem::path find_user_folder();

// <extension id="..." enabled="true|false"/> of the user folder's content.xml: the player's choices in the game's
// extension menu, which override content.xml `enabled` of each extension. Empty when the file is missing.
std::map<std::string, bool> read_user_extension_state(const std::filesystem::path& user_folder);

struct LogEntry {
    std::string category;  // "General", "=ERROR=", "FileIO", ... (padding trimmed)
    double time = 0;       // game seconds as logged
    std::string text;      // the message; continuation lines joined with '\n'
    std::size_t line = 0;  // 1-based line of the entry's first line
};

struct GameLog {
    std::string started;  // "Sun Dec 20 22:36:53 2026" from the header, empty if absent
    std::vector<LogEntry> entries;  // separator lines (=====) left out
};

// tolerant: lines that are not entries continue the previous one; never throws on content
GameLog parse_game_log(std::string_view text);

// asset path of "Could not get Ptr to model `...`!" style messages, empty when the entry is not one
std::string missing_model(const LogEntry& e);

}  // namespace x4
