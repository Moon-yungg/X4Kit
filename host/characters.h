#pragma once
// The editor's character requests ("character.*") over x4/character.h. docs/CHARACTERS.md
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/character.h"
#include "x4/entity.h"
#include "x4/extension.h"

namespace x4host {

struct CharacterContext {
    std::shared_ptr<const x4::GameFs> game, base;  // with the open project and without it
    std::shared_ptr<const x4::EntityStore> store;  // keeps the merged documents
    std::optional<x4::Extension> project;
    std::function<void()> reload;                          // the project has changed
    std::function<void(const nlohmann::json&)> progress;   // {step, done, all} while an import runs
};

class Characters {
public:
    nlohmann::json handle(const CharacterContext& ctx, const std::string& method, const nlohmann::json& params);

private:
    struct Materials {
        std::map<std::string, x4::GameMaterial> all;
        std::set<std::string> egosoft;  // the rest is another mod's: an import must not need it
    };
    std::shared_ptr<const Materials> materials(const std::shared_ptr<const x4::GameFs>& base);
    std::shared_ptr<const x4::GltfFile> model(const std::string& path);
    std::shared_ptr<const x4::CharacterFace> face_of(const CharacterContext& ctx, const std::string& macro);

    std::mutex mutex_;  // guards what is kept
    std::shared_ptr<const x4::GameFs> materials_of_;
    std::shared_ptr<const Materials> materials_;
    std::shared_ptr<const x4::GameFs> face_of_;  // the face of the character last imported on
    std::string face_like_;
    std::shared_ptr<const x4::CharacterFace> face_;
    // the model file read last: a preview after every changed choice, then the import
    std::string model_key_;
    std::shared_ptr<const x4::GltfFile> model_;
    std::mutex write_mutex_;  // one import, change or removal at a time
};

}  // namespace x4host
