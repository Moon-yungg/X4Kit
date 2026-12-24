#pragma once
// What the user chose (settings.json): the X4 folder, the player's folder, Workshop items, defaults for new mods, the
// recent mods. The command line wins over it for one run. How the page looks (language, theme, density) is the page's own
// (frontend/src/services/viewState.ts). docs/EDITOR.md, "Settings"
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/gamefs.h"

namespace x4host {

// where X4Kit keeps its own files: %LOCALAPPDATA%\X4Kit (Linux: ~/.config/x4kit), or the folder of --data (tests leave the user's alone)
std::filesystem::path data_folder();
void set_data_folder(std::filesystem::path folder);  // before the window opens; not thread-safe

std::filesystem::path chosen_blender(const nlohmann::json& settings);  // the folder of Blender the user chose, or empty

// callers serialise these two
nlohmann::json read_settings();  // {} when missing or broken
void keep_settings();            // from now on nothing is written: an MCP server beside the editor leaves its choices alone
void write_settings(const nlohmann::json& settings);  // throws when it cannot
// the same for what X4Kit notes by itself (recent mods, times): false when it cannot, which never stops the work at hand
bool keep_if_possible(const nlohmann::json& settings) noexcept;

// whether AI programs may work in the open editor (editor_pipe.h); yes unless switched off
bool mcp_allowed(const nlohmann::json& settings);

// `command_line` completed by the settings, then by what is found on this computer
x4::GameFsOptions with_settings(const x4::GameFsOptions& command_line, const nlohmann::json& settings);

// `settings` changed by `values` (null: back to "find it"). Returns "" or what was refused, then nothing changed:
// "game" (no X4 folder), "user" (no player's folder), "blender" (none in it), "folder" (no such folder). Throws x4::Error on an unknown key or type
std::string change_settings(nlohmann::json& settings, const nlohmann::json& values);

// settings plus "game" and "user": {"folder", "by": "commandLine" | "setting" | "found" | ""}, "workshop" always given
nlohmann::json describe_settings(const x4::GameFsOptions& command_line, const nlohmann::json& settings);

nlohmann::json system_accent();  // Windows' accent colour "#rrggbb", or null

}  // namespace x4host
