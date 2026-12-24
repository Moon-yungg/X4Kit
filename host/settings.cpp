#include "settings.h"

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <cstdlib>
#endif

#include <format>
#include <fstream>

#include "json_text.h"
#include "x4/blender.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/gamelog.h"

namespace x4host {

using nlohmann::json;

namespace {

std::filesystem::path g_data;
bool g_keep = false;

std::string utf8(const std::filesystem::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

// a hand-edited file may hold anything: only a string counts as a folder
std::filesystem::path folder_of(const json& settings, const char* key) {
    auto it = settings.find(key);
    return it != settings.end() && it->is_string() ? x4::utf8_path(it->get<std::string>()) : std::filesystem::path();
}

bool is_user_folder(const std::filesystem::path& p) {
    std::error_code ec;
    for (auto name : {"config.xml", "content.xml", "uidata.xml"})
        if (std::filesystem::exists(p / name, ec)) return true;
    return false;
}

std::filesystem::path own_folder() {
#ifdef _WIN32
    std::wstring path(32768, 0);
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return std::filesystem::path(path).parent_path();
#else
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

}  // namespace

bool mcp_allowed(const json& settings) {
    auto on = settings.find("mcp");
    return on == settings.end() || !on->is_boolean() || on->get<bool>();
}

std::filesystem::path data_folder() {
    if (!g_data.empty()) return g_data;
#ifdef _WIN32
    PWSTR p = nullptr;
    std::filesystem::path out;
    if (SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p) == S_OK) out = p;
    CoTaskMemFree(p);
    return out / "X4Kit";
#else
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config == '/') return std::filesystem::path(config) / "x4kit";
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home ? home : "") / ".config" / "x4kit";
#endif
}

void keep_settings() { g_keep = true; }

std::filesystem::path chosen_blender(const json& settings) { return folder_of(settings, "blenderFolder"); }

void set_data_folder(std::filesystem::path folder) { g_data = std::filesystem::absolute(folder); }

json read_settings() {
    std::ifstream f(data_folder() / "settings.json");
    auto s = json::parse(f, nullptr, false);
    return s.is_object() ? s : json::object();
}

void write_settings(const json& settings) {
    if (g_keep) return;
    x4::write_file(data_folder() / "settings.json", dump_json(settings, 2));  // (whole or not at all: a full disk does not cost those there are)
}

bool keep_if_possible(const json& settings) noexcept {
    try {
        write_settings(settings);
        return !g_keep;
    } catch (...) {
        return false;
    }
}

x4::GameFsOptions with_settings(const x4::GameFsOptions& command_line, const json& settings) {
    auto o = command_line;
    if (o.game.empty()) o.game = folder_of(settings, "gameFolder");
    // the game moved to another drive since it was chosen: better the one there is than none
    if (command_line.game.empty() && !o.game.empty() && !x4::is_game_folder(o.game))
        if (auto found = x4::find_game_folder(); x4::is_game_folder(found)) o.game = found;
    if (o.user_folder.empty()) o.user_folder = folder_of(settings, "userFolder");
    if (o.user_folder.empty()) o.user_folder = x4::find_user_folder();
    if (auto own = settings.find("extensions"); own != settings.end() && own->is_object())
        for (auto& [id, on] : own->items())
            if (on.is_boolean()) o.overrides[id] = on.get<bool>();
    auto workshop = settings.find("workshop");
    o.workshop = workshop == settings.end() || !workshop->is_boolean() || workshop->get<bool>();
    // as the CLI: the extensions the game reads beside the player's folder
    if (!o.user_folder.empty()) {
        auto dir = o.user_folder.parent_path() / "extensions";
        std::error_code ec;
        if (std::filesystem::is_directory(dir, ec)) o.extension_dirs.push_back(dir);
    }
    return o;
}

std::string change_settings(json& settings, const json& values) {
    auto next = settings;
    for (auto& [key, value] : values.items()) {
        const bool folder = key == "gameFolder" || key == "userFolder" || key == "modFolder" || key == "blenderFolder";
        if (!folder && key != "author" && key != "workshop" && key != "mcp" && key != "updates" && key != "recentProjects" && key != "extensions") throw x4::Error("unknown setting " + key);
        if (value.is_null() || value == "") {
            next.erase(key);
            continue;
        }
        if (key == "extensions") {  // {id: on}: X4Kit's own choice; an id left out follows the game
            if (!value.is_object()) throw x4::Error("bad value for extensions");
            for (auto& [id, on] : value.items())
                if (!on.is_boolean() || id.empty() || id.size() > 200) throw x4::Error("bad value for extensions");
        }
        if (key == "workshop" || key == "mcp" || key == "updates" ? !value.is_boolean() : key == "recentProjects" ? !value.is_array() : key == "extensions" ? !value.is_object() : !value.is_string())
            throw x4::Error("bad value for " + key);
        if (folder) {
            auto path = x4::utf8_path(value.get<std::string>());
            std::error_code ec;
            if (key == "gameFolder") {
                path = x4::game_folder_near(path);
                if (path.empty()) return "game";
            } else if (key == "userFolder") {
                if (!is_user_folder(path)) return "user";
            } else if (key == "blenderFolder") {
                path = x4::find_blender(path).parent_path();
                if (path.empty()) return "blender";
            } else if (!std::filesystem::is_directory(path, ec)) {
                return "folder";
            }
            next[key] = utf8(path.make_preferred());
        } else {
            next[key] = value;
        }
    }
    settings = std::move(next);
    return {};
}

json describe_settings(const x4::GameFsOptions& command_line, const json& settings) {
    json out = settings;
    const auto used = with_settings(command_line, settings);
    out["workshop"] = used.workshop;
    out["mcp"] = mcp_allowed(settings);
    if (auto on = settings.find("updates"); on == settings.end() || !on->is_boolean()) out["updates"] = true;  // looks unless switched off
#ifdef _WIN32
    out["cli"] = utf8(own_folder() / "x4kit-cli.exe");
#else
    // (an AppImage's own folder is another one at every start: there the file itself answers to "mcp")
    const char* image = std::getenv("APPIMAGE");
    out["cli"] = image && *image ? std::string(image) : utf8(own_folder() / "x4kit-cli");
#endif
    auto place = [&](const std::filesystem::path& cli, const char* key, const std::filesystem::path& folder) {
        const char* by = folder.empty() ? "" : !cli.empty() ? "commandLine" : folder == folder_of(settings, key) ? "setting" : "found";
        return json{{"folder", utf8(folder)}, {"by", by}};
    };
    out["game"] = place(command_line.game, "gameFolder", used.game.empty() ? x4::find_game_folder() : used.game);
    const auto chosen = chosen_blender(settings);
    out["blender"] = place({}, "blenderFolder", !chosen.empty() && !x4::find_blender(chosen).empty() ? chosen : x4::find_blender().parent_path());
    out["user"] = place(command_line.user_folder, "userFolder", used.user_folder);
    return out;
}

json system_accent() {
#ifndef _WIN32
    return nullptr;  // (no one place for it: the page keeps its own)
#else
    DWORD abgr = 0, size = sizeof abgr;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, nullptr, &abgr,
                     &size) != ERROR_SUCCESS)
        return nullptr;
    return std::format("#{:02x}{:02x}{:02x}", abgr & 0xff, (abgr >> 8) & 0xff, (abgr >> 16) & 0xff);
#endif
}

}  // namespace x4host
