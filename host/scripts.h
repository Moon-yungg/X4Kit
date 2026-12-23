#pragma once
// The editor's script requests ("script.*") over x4/script.h. docs/SCRIPTS.md
#include <memory>
#include <mutex>
#include <string>

#include <nlohmann/json.hpp>

#include "entities.h"
#include "x4/index.h"
#include "x4/script.h"

namespace x4host {

class Scripts {
public:
    using Texts = std::function<std::shared_ptr<const x4::TextDb>(int lang)>;
    // the store of a pair of game views; what it learned of the untouched scripts outlives a reload (x4::ScriptScanCache)
    std::shared_ptr<const x4::ScriptStore> store(const std::shared_ptr<const x4::MissionStore>& missions, const std::shared_ptr<const x4::GameFs>& game,
                                                 const std::shared_ptr<const x4::GameFs>& base, const std::string& project, Texts texts,
                                                 std::function<std::shared_ptr<const x4::AssetIndex>()> assets);

private:
    std::mutex mutex_;
    std::shared_ptr<const x4::GameFs> game_;
    std::shared_ptr<const x4::ScriptStore> store_;
    std::shared_ptr<x4::ScriptScanCache> cache_ = std::make_shared<x4::ScriptScanCache>();
};

// `missions`: the store the scripts' documents come from
nlohmann::json handle_script(const x4::ScriptStore& store, const x4::MissionStore& missions, const WriteFiles& write, const std::string& method, const nlohmann::json& params);

}  // namespace x4host
