#include "x4/gamelog.h"

#include <charconv>
#include <cstdlib>
#include <regex>

#include "x4/gamefs.h"
#include "x4/xml.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

namespace x4 {

namespace {

// where a game keeps <id>/ of each player
std::vector<std::filesystem::path> player_folders() {
#ifdef _WIN32
    PWSTR p = nullptr;
    std::filesystem::path out;
    if (SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p) == S_OK) out = p;  // follows OneDrive redirection
    CoTaskMemFree(p);
    return {out / "Egosoft" / "X4"};
#else
    std::vector<std::filesystem::path> out;
    const char *config = std::getenv("XDG_CONFIG_HOME"), *home = std::getenv("HOME");
    if (config && *config) out.push_back(std::filesystem::path(config) / "EgoSoft" / "X4");
    if (home && *home) {
        out.push_back(std::filesystem::path(home) / ".config" / "EgoSoft" / "X4");
        out.push_back(std::filesystem::path(home) / ".var/app/com.valvesoftware.Steam/.config/EgoSoft/X4");
    }
    // Windows' X4 under Proton: the folder is in the prefix Steam made for the game
    for (auto& lib : steam_library_folders()) {
        const auto user = lib / "steamapps/compatdata/392160/pfx/drive_c/users/steamuser";
        for (auto documents : {"Documents", "My Documents"}) out.push_back(user / documents / "Egosoft" / "X4");
    }
    return out;
#endif
}

std::string trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
}

}  // namespace

std::filesystem::path find_user_folder() {
    std::filesystem::path best;
    std::filesystem::file_time_type best_time{};
    std::error_code ec;
    for (auto& base : player_folders())
    for (auto& de : std::filesystem::directory_iterator(base, ec)) {
        auto name = de.path().filename().string();
        if (!de.is_directory() || name.empty() || name.find_first_not_of("0123456789") != std::string::npos) continue;
        // newest of the files the game rewrites each session
        std::filesystem::file_time_type t{};
        for (auto f : {"uidata.xml", "debuglog.txt", "config.xml", "content.xml"}) {
            auto ft = std::filesystem::last_write_time(de.path() / f, ec);
            if (!ec && ft > t) t = ft;
        }
        if (best.empty() || t > best_time) {
            best = de.path();
            best_time = t;
        }
    }
    return best;
}

std::map<std::string, bool> read_user_extension_state(const std::filesystem::path& user_folder) {
    std::map<std::string, bool> out;
    auto file = user_folder / "content.xml";
    if (user_folder.empty() || !std::filesystem::exists(file)) return out;
    auto doc = load_xml_file(file);
    for (auto e : doc->document_element().children("extension")) {
        std::string_view v = e.attribute("enabled").value();
        out[e.attribute("id").value()] = v == "true" || v == "1";
    }
    return out;
}

GameLog parse_game_log(std::string_view text) {
    GameLog log;
    static const std::regex entry(R"(^\[([^\]]*)\] (-?\d+(?:\.\d+)?) ?(.*)$)");
    std::size_t line_no = 0;
    LogEntry* last = nullptr;
    while (!text.empty()) {
        auto nl = text.find('\n');
        std::string line(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        ++line_no;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line_no == 1 && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
        if (line.starts_with("Logfile started, time ")) {
            log.started = trim(line.substr(22));
            continue;
        }
        std::smatch m;
        if (std::regex_match(line, m, entry)) {
            std::string msg = m[3].str();
            if (msg.find_first_not_of('=') == std::string::npos && !msg.empty()) {  // ====== separator
                last = nullptr;
                continue;
            }
            LogEntry e;
            e.category = trim(m[1].str());
            const std::string time = m[2].str();  // (digits past what a number holds leave it at 0)
            std::from_chars(time.data(), time.data() + time.size(), e.time);
            e.text = trim(msg);
            e.line = line_no;
            log.entries.push_back(std::move(e));
            last = &log.entries.back();
        } else if (last && !trim(line).empty()) {
            last->text += last->text.empty() ? trim(line) : "\n" + trim(line);
        }
    }
    return log;
}

std::string missing_model(const LogEntry& e) {
    static const std::regex re(R"(Could not get Ptr to model [`'"]([^`'"]+)[`'"])");
    std::smatch m;
    return std::regex_search(e.text, m, re) ? m[1].str() : std::string();
}

}  // namespace x4
