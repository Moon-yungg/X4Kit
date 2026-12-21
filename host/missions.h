#pragma once
// The editor's mission requests ("mission.*") over x4/mission.h, and missions in "My mod". docs/MISSIONS.md
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include <nlohmann/json.hpp>

#include "entities.h"
#include "x4/mission.h"

namespace x4host {

class Missions {
public:
    using Texts = std::function<std::shared_ptr<const x4::TextDb>(int lang)>;
    // the store of a pair of game views; kept until the game is loaded again, what it learned of the untouched scripts
    // longer (x4::MissionScanCache)
    std::shared_ptr<const x4::MissionStore> store(const std::shared_ptr<const x4::GameFs>& game, const std::shared_ptr<const x4::GameFs>& base,
                                                  const std::string& project, Texts texts);

private:
    std::mutex mutex_;
    std::shared_ptr<const x4::GameFs> game_;
    std::shared_ptr<const x4::MissionStore> store_;
    std::shared_ptr<x4::MissionScanCache> cache_ = std::make_shared<x4::MissionScanCache>();
};

nlohmann::json handle_mission(const x4::MissionStore& store, const WriteFiles& write, const std::string& method, const nlohmann::json& params);

}  // namespace x4host
