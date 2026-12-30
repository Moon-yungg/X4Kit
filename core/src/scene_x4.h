#pragma once
// The game's own models for read_scene (scene_x4.cpp)
#include <filesystem>

#include "x4/gltf.h"
#include "x4/scene.h"

namespace x4 {

// `game`: for materials, textures and geometry the model takes from it; may be null
GltfFile read_x4_scene(const std::filesystem::path& file, SceneFormat format, const GameFs* game);

}  // namespace x4
