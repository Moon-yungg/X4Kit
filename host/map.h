#pragma once
// The editor's map requests ("map.*"): x4/map.h and x4/map_edit.h as JSON. docs/MAP.md
#include <string>

#include <nlohmann/json.hpp>

#include "entities.h"
#include "x4/entity.h"
#include "x4/index.h"

namespace x4host {

nlohmann::json handle_map(const x4::EntityStore& store, const x4::AssetIndex& index, const WriteFiles& write, const std::string& method,
                          const nlohmann::json& params);

}  // namespace x4host
