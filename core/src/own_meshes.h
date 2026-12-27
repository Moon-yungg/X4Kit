#pragma once
// Files of a mod's own models, as every import writes them (ship_project.cpp): meshes, collision, materials with their textures
#include <functional>
#include <string>
#include <vector>

#include <pugixml.hpp>

#include "x4/gltf.h"
#include "x4/image.h"
#include "x4/mesh.h"
#include "x4/message.h"

namespace x4 {

std::string backslashes(std::string s);  // a path as the game's files write it
std::vector<std::uint8_t> hull_xmf(const Mesh& m, const std::vector<std::string>& materials);  // needs normals and coordinates
Mesh welded(const Mesh& m);
std::vector<std::uint8_t> collision_xmf(const Mesh& c);
void fill_part(pugi::xml_node part, const Bounds& b, const std::vector<std::string>& materials, std::size_t lods);
Mesh box_mesh(const Bounds& b);
void index_entry(pugi::xml_node index, const std::string& name, const std::string& path);  // empty path: takes it out

struct MaterialOutput {
    pugi::xml_node collection;  // where they go
    pugi::xml_node library;     // the game's, for the values of its hull material
    const GltfFile& model;
    std::string name;           // of the collection
    std::function<std::string(const std::string& stem, const Image& img, TextureKind kind)> texture;  // writes one; its path for the material
    std::function<void()> step;
    std::vector<Message>& notes;
};
// one per material of the model that a group wears (-1: none), on the game's hull shader; the name of each group's
std::vector<std::string> write_materials(const MaterialOutput& to, const std::vector<int>& groups);

}  // namespace x4
