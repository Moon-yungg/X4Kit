#pragma once
// What the station designer asks for beside the models: costs, production, modules that run into each other, and the
// plans the player drew in the game (frontend/src/stations/)
#include <nlohmann/json.hpp>

#include "models.h"

namespace x4host {

nlohmann::json handle_station(const ModelContext& ctx, const std::string& method, const nlohmann::json& params);

}  // namespace x4host
