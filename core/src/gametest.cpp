#include "x4/gametest.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <regex>
#include <unordered_map>

#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/gamefs.h"
#include "x4/message.h"
#include "x4/project.h"
#include "x4/xml.h"

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace x4 {

namespace {

constexpr const char* kSteamApp = "392160";
constexpr std::size_t kTextLimit = 64u << 20;  // of a mod's XML that is looked through

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return out;
}
std::string utf8_text(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}
bool word_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

// the text between `open` and the next `close` after it
std::string between(std::string_view s, std::string_view open, std::string_view close) {
    const auto at = s.find(open);
    if (at == s.npos) return {};
    const auto from = at + open.size(), to = s.find(close, from);
    return to == s.npos ? std::string() : std::string(s.substr(from, to - from));
}

// "extensions\<dir>\<path>" anywhere in a message
bool named_extension(std::string_view text, std::string& dir, std::string& path) {
    const std::string s = normalize_path(text);  // (lower case, forward slashes)
    for (std::size_t at = 0; (at = s.find("extensions/", at)) != s.npos;) {
        at += 11;
        const auto slash = s.find('/', at);
        if (slash == s.npos) return false;
        dir = s.substr(at, slash - at);
        const auto end = s.find_first_of("'\"`\n<>|:", slash);
        path = s.substr(slash + 1, (end == s.npos ? s.size() : end) - slash - 1);
        while (path.starts_with("/")) path.erase(0, 1);
        if (!dir.empty() && dir.size() < 200) return true;
    }
    return false;
}

// a message with its long numbers left out (elements, objects, seconds): the same thing said again
std::string sort_of(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t n = i;
        while (n < s.size() && ((s[n] >= '0' && s[n] <= '9') || (n > i && ((s[n] >= 'a' && s[n] <= 'f') || s[n] == 'x')))) ++n;
        if (n - i >= 6 && (i == 0 || !word_char(s[i - 1]))) out += '#', i = n;
        else {
            const auto to = std::max(n, i + 1);
            out.append(s, i, to - i), i = to;
        }
    }
    return out;
}

// the name after `what` in a message: letters, digits, _ and .
std::string name_after(std::string_view text, std::string_view what) {
    auto at = text.find(what);
    if (at == text.npos) return {};
    at += what.size();
    while (at < text.size() && (text[at] == ' ' || text[at] == '\'')) ++at;
    auto end = at;
    while (end < text.size() && (word_char(text[end]) || text[end] == '.')) ++end;
    while (end > at && text[end - 1] == '.') --end;
    return std::string(text.substr(at, end - at));
}

int number_after(std::string_view text, std::string_view what) {
    const auto at = text.find(what);
    int n = 0;
    if (at != text.npos) std::from_chars(text.data() + at + what.size(), text.data() + text.size(), n);
    return n;
}

}  // namespace

const char* to_string(LogFinding::Kind k) {
    switch (k) {
        case LogFinding::Kind::NoPlace: return "noPlace";
        case LogFinding::Kind::ManyPlaces: return "manyPlaces";
        case LogFinding::Kind::Patch: return "patch";
        case LogFinding::Kind::Model: return "model";
        case LogFinding::Kind::Script: return "script";
        case LogFinding::Kind::Interface: return "interface";
        default: return "other";
    }
}

GameStart game_start(const std::filesystem::path& game, const std::filesystem::path& steam) {
    std::error_code ec;
#ifdef _WIN32
    const char *program = "X4.exe", *launcher = "steam.exe";
#else
    // (Linux' own X4 is "X4"; Windows' one there runs through Steam's Proton)
    const char *program = std::filesystem::exists(game / "X4", ec) ? "X4" : "X4.exe", *launcher = "steam.sh";
#endif
    if (!std::filesystem::exists(game / program, ec)) throw MessageError({L("There is no X4 program in %1."), {utf8_text(game)}});
    GameStart s;
    // (an own log, the scripts' messages with the errors, and no intro: one starts the game often while testing)
    s.arguments = {"-debug", "scripts", "-logfile", kTestLog, "-skipintro"};
    const auto exe = (steam.empty() ? find_steam_folder() : steam) / launcher;
    if (std::filesystem::exists(game.parent_path().parent_path() / (std::string("appmanifest_") + kSteamApp + ".acf"), ec) && std::filesystem::exists(exe, ec)) {
        s.steam = true;
        s.program = exe;
        s.arguments.insert(s.arguments.begin(), {"-applaunch", kSteamApp});
    } else s.program = game / program;
#ifndef _WIN32
    if (!s.steam && s.program.extension() == ".exe") throw MessageError({L("X4 for Windows starts on Linux only through Steam, and Steam does not know the one in %1."), {utf8_text(game)}});
#endif
    return s;
}

#ifdef _WIN32
void start_game(const GameStart& s) {
    std::wstring line = L"\"" + s.program.wstring() + L"\"";
    for (auto& a : s.arguments) line += L" " + std::wstring(a.begin(), a.end());  // (fixed words without spaces)
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(s.program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, s.program.parent_path().c_str(), &si, &pi))
        throw MessageError({L("%1 could not be started."), {utf8_text(s.program)}});
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

bool game_running() {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    bool found = false;
    for (BOOL on = Process32FirstW(all, &p); on && !found; on = Process32NextW(all, &p)) found = _wcsicmp(p.szExeFile, L"X4.exe") == 0;
    CloseHandle(all);
    return found;
}
#else
void start_game(const GameStart& s) {
    std::vector<std::string> words{s.program.string()};
    words.insert(words.end(), s.arguments.begin(), s.arguments.end());
    std::vector<char*> argv;
    for (auto& w : words) argv.push_back(w.data());
    argv.push_back(nullptr);
    const auto folder = s.program.parent_path().string();
    int said[2];  // closed by a program that starts; holds the error of one that does not
    if (pipe2(said, O_CLOEXEC) != 0) throw MessageError({L("%1 could not be started."), {utf8_text(s.program)}});
    const pid_t first = fork();
    if (first == 0) {  // (twice, so that the game is nobody's child here: it outlives X4Kit and leaves no zombie)
        if (fork() != 0) _exit(0);
        setsid();
        // X4Kit's own libraries (an AppImage's) are not the game's
        for (auto name : {"LD_LIBRARY_PATH", "LD_PRELOAD", "ELECTRON_RUN_AS_NODE"}) unsetenv(name);
        if (const int nothing = open("/dev/null", O_RDWR); nothing >= 0) dup2(nothing, 0), dup2(nothing, 1), dup2(nothing, 2);
        if (chdir(folder.c_str()) == 0) execv(argv[0], argv.data());
        const int code = errno;
        (void)!write(said[1], &code, sizeof code);
        _exit(1);
    }
    close(said[1]);
    int code = first < 0 ? errno : 0;
    if (first > 0) {
        waitpid(first, nullptr, 0);
        if (read(said[0], &code, sizeof code) != sizeof code) code = 0;
    }
    close(said[0]);
    if (code) throw MessageError({L("%1 could not be started."), {utf8_text(s.program)}});
}

bool game_running() {
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator("/proc", ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        const auto pid = it->path().filename().string();
        if (pid.find_first_not_of("0123456789") != pid.npos) continue;
        std::string name;
        std::getline(std::ifstream(it->path() / "comm"), name);
        if (name == "X4" || name == "X4.exe") return true;
    }
    return false;
}
#endif

GameLog parse_ui_log(std::string_view uidata, long long since) {
    GameLog log;
    XmlDoc doc;
    try {
        doc = parse_xml(uidata, "uidata.xml");
    } catch (const Error&) {
        return log;  // (the game may be writing it)
    }
    for (auto data : doc->document_element().children("data")) {
        const std::string_view text = data.child_value();
        const auto table = text.find("__CORE_DEBUGLOG_LOG = {");
        if (table == text.npos) continue;
        static constexpr std::string_view kMessage = "[\"message\"]=\"", kTime = "[\"timestamp\"]=";
        std::size_t line = 0;
        for (auto at = text.find(kMessage, table); at != text.npos; at = text.find(kMessage, at)) {
            at += kMessage.size();
            std::string said;  // a Lua string: \" \\ and a line's end after a backslash
            for (; at < text.size() && text[at] != '"'; ++at) said += text[at] == '\\' && at + 1 < text.size() ? text[++at] : text[at];
            const auto next = text.find(kMessage, at), when = text.find(kTime, at);
            long long time = 0;
            if (when < next && when != text.npos) std::from_chars(text.data() + when + kTime.size(), text.data() + text.size(), time);
            ++line;
            if (time < since) continue;
            LogEntry e;
            const auto colon = said.find(": ");
            const auto head = said.substr(0, colon == said.npos ? 0 : colon);
            e.category = head == "Error" ? "=ERROR=" : head == "Info" ? "General" : head;
            e.text = colon == said.npos ? said : said.substr(colon + 2);
            e.time = static_cast<double>(time);
            e.line = line;
            log.entries.push_back(std::move(e));
        }
    }
    return log;
}

ModTraces mod_traces(const std::filesystem::path& folder, std::string_view dir) {
    ModTraces out;
    out.dir = lower(dir);
    // (a packed mod: what its catalogs name, below; its texts stay unread)
    const auto files = is_packed_extension(folder) ? ProjectFiles{} : scan_project(folder);
    static const std::regex named(R"rx(<(?:mdscript|aiscript)\b[^>]{0,2000}?\bname\s*=\s*["']([^"']{1,200})["'])rx");
    for (auto* group : {&files.ext, &files.subst, &files.loose})
        for (auto& f : *group) {
            const auto path = normalize_path(f.path);
            out.files.insert(path);
            if (!path.ends_with(".xml")) continue;
            if (path.starts_with("md/") || path.starts_with("aiscripts/")) out.scripts.emplace(path.substr(path.find('/') + 1, path.size() - path.find('/') - 5), path);
            std::error_code ec;
            const auto size = std::filesystem::file_size(f.source, ec);
            if (ec || size > kTextLimit - std::min(kTextLimit, out.text.size())) continue;
            std::ifstream in(f.source, std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(in)), {});
            // the name a script goes by in the log is the one in the file, not the file's
            const auto head = text.substr(0, 8000);
            if (std::smatch m; path.find('/') != path.npos && std::regex_search(head, m, named)) out.scripts.emplace(lower(m[1].str()), path);
            out.text += lower(text) += '\n';
        }
    for (auto prefix : {"ext_", "subst_"})
        for (auto& cat : list_catalogs(folder, prefix)) {
            const auto c = Catalog::open(cat);
            for (auto& e : c.entries()) {
                out.files.insert(e.key);
                for (std::string_view in : {"md/", "aiscripts/"})
                    if (e.key.starts_with(in) && e.key.ends_with(".xml")) out.scripts.emplace(e.key.substr(in.size(), e.key.size() - in.size() - 4), e.key);
            }
        }
    return out;
}

std::vector<LogFinding> log_findings(const GameLog& log, const ModTraces& mod) {
    std::vector<LogFinding> out;
    std::unordered_map<std::string, std::size_t> seen;
    for (auto& e : log.entries) {
        if (e.category != "=ERROR=" || e.text.find("signature") != e.text.npos) continue;
        auto [at, fresh] = seen.try_emplace(sort_of(e.text), out.size());
        if (!fresh) {
            ++out[at->second].count;
            continue;
        }
        LogFinding f;
        f.text = e.text.substr(0, 4000);
        f.count = 1;
        f.line = e.line;
        using Kind = LogFinding::Kind;
        const std::string_view text = f.text;
        const std::string low = lower(text);
        std::string file;
        if (named_extension(text, f.owner, file)) f.path = file;
        // read in the running game (9.00): "No matching node for path '<sel>' in patch file 'extensions\<dir>\libraries\wares'. Skipping node."
        if (text.find("in patch file '") != text.npos || text.find("for patch file or") != text.npos) {
            f.kind = low.starts_with("no matching node") ? Kind::NoPlace : low.starts_with("multiple matching") ? Kind::ManyPlaces : Kind::Patch;
            const auto open = text.find("for path '"), close = text.rfind("' in patch file");  // (the selector holds quotes itself)
            if (open != text.npos && close != text.npos && close > open + 10) f.selector = text.substr(open + 10, close - open - 10);
            if (f.selector.ends_with("' node")) f.selector.resize(f.selector.size() - 6);
            if (!f.path.empty() && !f.path.ends_with(".xml")) f.path += ".xml";
        } else if (f.model = missing_model(e); !f.model.empty()) {
            f.kind = Kind::Model;
            // named without extensions/<dir>/, and without the ending
            auto m = normalize_path(f.model);
            if (const auto own = "extensions/" + mod.dir + "/"; m.starts_with(own)) m.erase(0, own.size());
            for (auto ext : {"", ".xac", ".xmf", ".xml"}) f.model_there |= mod.files.contains(m + ext);
            f.mine = f.model_there || (!m.empty() && mod.text.find(m) != mod.text.npos);
        } else if (low.find("md cue") != low.npos || low.find("ai script") != low.npos || low.find("ai order") != low.npos || low.find(" script '") != low.npos ||
                   low.find("in script") != low.npos) {
            f.kind = Kind::Script;
            if (auto cue = name_after(text, "MD cue"); !cue.empty()) {  // md.<Script>.<Cue>, with or without the md.
                if (lower(cue).starts_with("md.")) cue.erase(0, 3);
                const auto dot = cue.find('.');
                f.script = cue.substr(0, dot);
                if (dot != cue.npos) f.cue = cue.substr(dot + 1);
            } else {
                for (auto what : {"AI script", "in script", "script '"})
                    if (f.script = name_after(text, what); !f.script.empty()) break;
                if (lower(f.script).starts_with("md.")) f.script.erase(0, 3);
            }
            f.script_line = number_after(text, "line ");
            if (auto s = mod.scripts.find(lower(f.script)); s != mod.scripts.end()) f.mine = true, f.script_path = s->second;
        } else if (low.find("lua") != low.npos || low.starts_with("x4kit") || (f.owner == mod.dir && f.path.starts_with("ui/"))) f.kind = Kind::Interface;
        for (std::size_t i = 0; i < low.size();) {
            if (!word_char(low[i])) { ++i; continue; }
            auto end = i;
            while (end < low.size() && word_char(low[end])) ++end;
            const auto word = low.substr(i, end - i);
            i = end;
            // (a word of the language, "faction" or "engine", is no trace: ids of the game carry a _ or a digit)
            if (word.find_first_of("_0123456789") != word.npos && mod.ids.contains(word) && std::find(f.ids.begin(), f.ids.end(), word) == f.ids.end()) f.ids.push_back(word);
        }
        if (!f.owner.empty()) f.mine = f.mine || f.owner == mod.dir;
        // another mod's patch that fails at something this one changes as well is that one's
        else if (!f.ids.empty() || (!mod.dir.empty() && low.find("'" + mod.dir + "'") != low.npos)) f.mine = true;
        out.push_back(std::move(f));
    }
    std::stable_partition(out.begin(), out.end(), [](auto& f) { return f.mine; });
    return out;
}

}  // namespace x4
