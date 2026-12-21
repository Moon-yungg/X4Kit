#pragma once
// The editor's entity requests ("entity.*"): x4/entity.h as JSON. docs/ENTITIES.md
#include <functional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/entity.h"

namespace x4host {

// `write` turns edited documents into the project's patches and reloads the views: [{path, ops}]
using WriteFiles = std::function<nlohmann::json(const x4::EditedFiles&)>;

nlohmann::json handle_entity(const x4::EntityStore& store, const WriteFiles& write, const std::string& method,
                             const nlohmann::json& params);
// "project.changes": x4::project_summary for the page
nlohmann::json changes_json(const std::vector<x4::ProjectChange>& changes);

}  // namespace x4host
