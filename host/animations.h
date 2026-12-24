#pragma once
// The editor's animation requests ("animation.*") over x4/animation.h and x4/motion.h. docs/ANIMATIONS.md, docs/EDITOR.md
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "x4/animation.h"
#include "x4/entity.h"
#include "x4/extension.h"

namespace x4host {

struct AnimationContext {
    std::shared_ptr<const x4::GameFs> game, base;  // with the open project and without it
    std::shared_ptr<const x4::EntityStore> store;  // keeps the merged documents
    std::optional<x4::Extension> project;
    std::function<void()> reload;  // the project has changed
};

class Animations {
public:
    nlohmann::json handle(const AnimationContext& ctx, const std::string& method, const nlohmann::json& params);

private:
    struct Person {  // what a character macro brings: bones at rest, face, kind
        x4::XacActor skeleton;
        x4::CharacterFace face;
        std::string component;
    };
    std::shared_ptr<const Person> person(const AnimationContext& ctx, const std::string& macro);
    std::shared_ptr<const x4::GltfFile> file(const std::string& path);
    std::shared_ptr<const std::vector<x4::GameAnimation>> game(const AnimationContext& ctx);
    bool fitted(const AnimationContext& ctx, const std::string& path, const std::string& component);  // the game fits its bone lengths

    std::mutex mutex_;  // guards what is kept
    std::shared_ptr<const x4::GameFs> people_of_;
    std::map<std::string, std::shared_ptr<const Person>> people_;
    std::shared_ptr<const x4::GameFs> game_of_;
    std::shared_ptr<const std::vector<x4::GameAnimation>> game_;
    std::string file_key_;
    std::shared_ptr<const x4::GltfFile> file_;
    std::mutex write_mutex_;  // one change of the mod at a time
};

}  // namespace x4host
