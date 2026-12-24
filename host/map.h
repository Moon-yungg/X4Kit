#pragma once
// The editor's map requests ("map.*"): x4/map.h and x4/map_edit.h as JSON. docs/MAP.md
#include <functional>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "entities.h"
#include "x4/entity.h"
#include "x4/index.h"
#include "x4/script.h"

namespace x4host {

struct MapHelp {
    std::function<std::optional<x4::ScriptUses>(const std::vector<std::string>& keys, int lang)> naming;  // nullopt: the scripts are being read
    std::function<void(const std::string& mod)> load_after;                                              // the project after that one
};
nlohmann::json handle_map(const x4::EntityStore& store, const x4::AssetIndex& index, const WriteFiles& write, const MapHelp& help,
                          const std::string& method, const nlohmann::json& params);

}  // namespace x4host
