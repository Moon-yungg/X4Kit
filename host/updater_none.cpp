// The updater of a build that must not update itself (-DX4KIT_UPDATES=OFF, `deploy.py --nexus`): Nexus Mods takes no
// program that does. Stands in for updater.cpp, so nothing in such a build opens a connection; the page shows no updates
#include "updater.h"
#include "x4/error.h"

namespace x4host {

UpdateService::UpdateService(std::function<void(nlohmann::json)>, std::function<long long()>, std::function<void(long long)>) {}
UpdateService::~UpdateService() = default;

nlohmann::json UpdateService::request(const std::string& method, const nlohmann::json&) {
    if (method != "update.state" && method != "update.check") throw x4::Error("this X4Kit does not update itself");
    return {{"state", "none"}, {"version", X4KIT_VERSION}, {"build", 0}, {"error", ""}, {"detail", ""}, {"received", 0},
            {"offer", {{"version", ""}, {"build", 0}, {"published", ""}, {"size", 0}, {"notes", ""}, {"page", ""}}}};
}

void UpdateService::install_prepared(const std::vector<std::wstring>&) {}

}  // namespace x4host
