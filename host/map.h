#pragma once
// The editor's map requests ("map.*"): x4/map.h and x4/map_edit.h as JSON. docs/MAP.md
#include <functional>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "entities.h"
#include "x4/edited.h"
#include "x4/index.h"
#include "x4/script.h"

namespace x4host {

struct MapHelp {
    std::function<std::optional<x4::ScriptUses>(const std::vector<std::string>& keys, int lang)> naming;  // nullopt: the scripts are being read
    std::function<void(const std::string& mod)> load_after;                                              // the project after that one
};
// what a page changes in a sector seen from above (map.sectorPlan): {moved: {"<kind>:<id>": {x, y, z}}, added: [{kind, what, x, y, z}], gone: ["<kind>:<id>"]},
// so that what came into the sector meanwhile is left alone. `start`: files edited already, for one write
// what a page changed in a cluster: {gone: [way], added: [{key, from, to}], ways: {<way or key>: [points]}}
x4::EditedFiles arrange_cluster(const x4::EntityStore& store, const std::string& cluster, const nlohmann::json& changes, x4::EditedFiles start);
x4::EditedFiles arrange_sector(const x4::EntityStore& store, const std::string& sector, const nlohmann::json& changes, x4::EditedFiles start);
nlohmann::json handle_map(const x4::EntityStore& store, const x4::AssetIndex& index, const WriteFiles& write, const MapHelp& help,
                          const std::string& method, const nlohmann::json& params);

}  // namespace x4host
