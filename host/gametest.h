#pragma once
// The editor's requests "test.*" over x4/gametest.h: the open mod into the game, X4 started with a log, and what the game
// said about the mod. docs/EDITOR.md "Test in the game"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/extension.h"
#include "x4/gamefs.h"

namespace x4host {

struct GameTestContext {
    std::shared_ptr<const x4::GameFs> game;
    std::optional<x4::Extension> project;
    std::filesystem::path user;   // the player's folder, where the game writes
    std::filesystem::path steam;  // empty: the installed Steam
    std::function<nlohmann::json(int lang)> changes;  // project.changes
};
nlohmann::json handle_game_test(const GameTestContext& ctx, const std::string& method, const nlohmann::json& params);

// both before the window opens; not thread-safe. A bench stands in for the game (extensions/, user/) in tests of the
// editor; an automated run without one never touches the game
void set_test_bench(std::filesystem::path folder);
void keep_game_off();

}  // namespace x4host
