#pragma once
// The editor's requests for the game's interface ("ui.*") over x4/ui.h: colours of single places, pictures, own menus.
// The palette and the places themselves go through entity.*. docs/EDITOR.md
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/entity.h"
#include "x4/extension.h"

namespace x4host {

struct InterfaceContext {
    std::shared_ptr<const x4::GameFs> base;  // the game without the open project
    std::shared_ptr<const x4::EntityStore> store;
    std::optional<x4::Extension> project;
    std::function<void()> reload;  // the project has changed
};

nlohmann::json handle_interface(const InterfaceContext& ctx, const std::string& method, const nlohmann::json& params);

}  // namespace x4host
