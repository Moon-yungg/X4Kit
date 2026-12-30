#pragma once
// Models from other programs, whatever the file format: .glb, .gltf (with its own files beside it), .fbx (binary and
// ASCII, 2006 on) and .obj with .mtl, read into one scene in glTF's shape and space (x4/gltf.h: right-handed, y up,
// metres, counter-clockwise front faces, v down); also the game's own .xmf and component .xml. Characters and ships are imported from it. docs/formats/models_in.md
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "x4/gltf.h"

namespace x4 {

class GameFs;

enum class SceneFormat { Unknown, Glb, Gltf, Fbx, Obj, Xmf, Component };

// by the file's first bytes, else its extension
SceneFormat scene_format(const std::filesystem::path& file, std::span<const std::uint8_t> head);
const char* to_string(SceneFormat f);  // "glTF Binary", "glTF", "FBX", "OBJ", "XMF", "X4 component"
// what a file picker offers: ".glb", ".gltf", ".fbx", ".obj", ".xmf", ".xml"
const std::vector<std::string>& scene_extensions();

struct SceneOptions {
    // files the model names outside its own folder (textures, an .mtl, a .gltf's buffers) are read only when allowed;
    // without, each is left out and named in the notes
    bool allow_outside = false;
    // look for pictures beside the model by their names ("hull_basecolor.png", "Hull_Normal.tga") for materials that
    // name none, as many exporters leave them out of OBJ and FBX files
    bool find_textures = true;
    // the animations too (GltfFile::clips): FBX stacks sampled 30 times a second, glTF clips as read_gltf gives them
    bool clips = false;
    // of an .xmf or component .xml: where materials, textures and geometry come from that are not in its own mod
    const GameFs* game = nullptr;
};

// reads a model file; throws Error (MessageError with words for the user) for what cannot be read. Everything a
// format has and the scene cannot hold (FBX shape keys, NURBS, lights) is listed in GltfFile::notes.
// Limits: 2 GB a file, 4 million vertices and triangles, 1 GB of pictures
GltfFile read_scene(const std::filesystem::path& file, const SceneOptions& options = {});

// the same from bytes, with no other file to read (fuzzing, tests): a .gltf's buffers must be data URIs
GltfFile read_scene(std::span<const std::uint8_t> bytes, SceneFormat format, bool clips = false);

// whether the scene has a skeleton a character could move with (a skin with weights); OBJ never has
bool scene_has_skeleton(const GltfFile& g);

}  // namespace x4
