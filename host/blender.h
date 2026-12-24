#pragma once
// "Open in Blender" for the page: blender.open {path} starts it, blender.look {files} says what it has written since.
// docs/MODELS.md, "Live with Blender"
#include <filesystem>
#include <string>

#include <nlohmann/json.hpp>

namespace x4host {

// `folder`: the chosen one (settings.json, blenderFolder), empty: found on this computer
nlohmann::json handle_blender(const std::filesystem::path& folder, const std::string& method, const nlohmann::json& params);

}  // namespace x4host
