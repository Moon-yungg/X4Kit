#pragma once
// The editor's requests about skies ("sky.*"): x4/sky.h as JSON (x4/sky_json.h). docs/SKIES.md
#include <functional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/edited.h"

namespace x4host {

struct SkyContext {
    const x4::EntityStore& store;
    const x4::GameFs& game;
    const x4::GameFs& base;
    std::function<void()> reload;
};
nlohmann::json handle_sky(const SkyContext& ctx, const std::string& method, const nlohmann::json& params);

}  // namespace x4host
