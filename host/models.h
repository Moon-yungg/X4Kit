#pragma once
// The editor's model requests ("model.*"): meshes of a component, macro or .xmf file for the 3D view.
// docs/EDITOR.md, "Models". Called by the backend on a worker thread with the views it holds.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/model.h"

namespace x4host {

struct ModelContext {
    std::shared_ptr<const x4::GameFs> game;      // with the open project
    std::shared_ptr<const x4::AssetIndex> index; // the merged macro/component index of that view
    // "{page,id}" (or any game text value) -> what the player reads in the page's language
    std::function<std::string(const std::string&)> resolve_text;
    // takes the buffers of an answer and gives the address the page fetches them from (docs/EDITOR.md, "Large answers");
    // empty: they go into the answer as base64
    std::function<std::string(std::vector<std::uint8_t>)> lend;
};

// handles a "model.*" method; throws x4::Error for an unknown one
nlohmann::json handle_model(const ModelContext& ctx, const std::string& method, const nlohmann::json& params);

// how movements take a part along, for the page (frontend/src/doors.ts, PartMotion)
nlohmann::json moves_json(const std::vector<x4::ModelMove>& moves);

}  // namespace x4host
