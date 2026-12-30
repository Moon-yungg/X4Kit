#pragma once
// The editor's requests for own ships, station modules and weapons ("ship.*", `kind` says which) over x4/ship.h.
// docs/SHIPS.md, docs/MODELS.md
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/edited.h"
#include "x4/extension.h"
#include "x4/index.h"
#include "x4/scene.h"
#include "x4/ship.h"

namespace x4host {

struct ShipContext {
    std::shared_ptr<const x4::GameFs> game, base;  // with the open project and without it
    std::shared_ptr<const x4::EntityStore> store;
    std::shared_ptr<const x4::AssetIndex> index;   // of `game`
    std::optional<x4::Extension> project;
    std::function<std::string(const std::string&)> readable;  // a {page,id} as the player reads it
    std::function<void()> reload;                             // the project has changed
    std::function<void(const nlohmann::json&)> progress;      // {step, done, all} while an import runs
};

class Ships {
public:
    nlohmann::json handle(const ShipContext& ctx, const std::string& method, const nlohmann::json& params);

private:
    std::shared_ptr<const x4::GltfFile> model(const ShipContext& ctx, const std::string& path, bool allow_outside);
    std::shared_ptr<const x4::ShipTemplate> like(const ShipContext& ctx, const std::string& ware, x4::OwnKind kind);

    std::mutex mutex_;  // guards what is kept
    std::string model_key_;
    std::shared_ptr<const x4::GltfFile> model_;
    std::shared_ptr<const x4::GameFs> templates_of_;
    std::map<std::string, std::shared_ptr<const x4::ShipTemplate>> templates_;  // "<kind>|<ware>"
    std::map<std::string, std::string> template_glb_;  // the same -> base64 .glb with pictures, together at most kMaxKept
    std::map<x4::OwnKind, std::vector<x4::ShipChoice>> choices_;  // (reading every weapon's component takes a moment)
    std::mutex write_mutex_;  // one import or removal at a time
};

}  // namespace x4host
