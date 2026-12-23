#pragma once
// The editor's reports ("report.*"): x4/report.h as JSON, and the snapshots of the game's versions X4Kit keeps in its data
// folder. docs/REPORTS.md
#include <string>

#include <nlohmann/json.hpp>

#include "entities.h"
#include "x4/entity.h"
#include "x4/extension.h"
#include "x4/gamefs.h"
#include "x4/report.h"

namespace x4host {

struct ReportContext {
    const x4::EntityStore& store;
    const x4::Extension* project = nullptr;
    x4::GameFsOptions options;
    const WriteFiles& write;
};
nlohmann::json handle_report(const ReportContext& c, const std::string& method, const nlohmann::json& params);
nlohmann::json clashes_json(const std::vector<x4::ClusterClash>& clashes, const x4::GameFs& game);
nlohmann::json findings_json(const std::vector<x4::Finding>& findings);

}  // namespace x4host
