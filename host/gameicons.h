#pragma once
// The editor's icon requests ("icon.*"): the game's own pictures (wares, ships, factions ...) by icon name, as PNG.
// docs/formats/texture.md, "Icons". Called by the backend on a worker thread with the view it holds.
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/gamefs.h"

namespace x4host {

// icon.get  {name, size = 64}   -> {"png": "<base64>"} or null when the game has no such picture
// icon.many {names, size = 64}  -> {"icons": [ {"png"} | null, ... ]} in the order of `names` (at most 1000); a name
//                                  "texture:<path>" is a texture itself
// `size`: the larger side at most, 1 to 1024. The icon index and the encoded pictures are kept per game view (bounded)
// and dropped with it. Safe to call from several workers. Throws x4::Error for an unknown method or bad parameters
nlohmann::json handle_icon(const std::shared_ptr<const x4::GameFs>& game, const std::string& method,
                           const nlohmann::json& params);

}  // namespace x4host
