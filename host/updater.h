#pragma once
// X4Kit updating itself from its releases on GitHub, as CDKit does: look at latest.json -> download the zip (size and
// SHA-256 as the feed says) -> unpack it with Windows' own tar -> once the window is gone, put it over X4Kit's folder and
// start again. Never on its own: looking needs the setting "updates" (on unless switched off) or a click, the rest a click each. A build of one's
// own (number 0) only shows what there is. docs/RELEASING.md
//   page -> host: update.state | update.check {quiet} | update.download | update.cancel | update.prepare
//   host -> page: event "update" with the state
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "update_feed.h"

namespace x4host {

class UpdateService {
public:
    enum class State { Idle, Checking, UpToDate, OwnBuild, Available, Downloading, Ready, Failed };

    // `changed` from any thread. `last`/`keep`: when it last looked, in the settings; called by the worker
    UpdateService(std::function<void(nlohmann::json)> changed, std::function<long long()> last, std::function<void(long long)> keep);
    ~UpdateService();
    // a request "update.*" of the page: answered at once, the work goes to the worker. Throws x4::Error
    nlohmann::json request(const std::string& method, const nlohmann::json& params);

    // after the message loop: installs what update.prepare confirmed and starts X4Kit again with `arguments`
    static void install_prepared(const std::vector<std::wstring>& arguments);

private:
    // to the worker's queue, never waiting for it. `failure`: what the page shows if the job breaks down ("": nothing)
    void work(std::function<void()> job, std::string failure);
    void run();
    void look();  // check() as often as asked for
    void check(bool quiet);
    void download(const UpdateOffer& offer);
    void set(State s, std::string error = {}, std::string detail = {});
    nlohmann::json describe();

    std::function<void(nlohmann::json)> changed_;
    std::function<long long()> last_;
    std::function<void(long long)> keep_;
    std::mutex mutex_;  // guards what follows, up to the atomics
    std::condition_variable come_;
    std::deque<std::pair<std::function<void()>, std::string>> jobs_;
    bool stop_ = false;
    bool looking_ = false, loud_ = false;  // a check waits or runs; the user asked for one meanwhile
    State state_ = State::Idle;
    UpdateOffer offer_;
    std::string error_, detail_;  // a sentence the page translates, and the technical side of it
    std::filesystem::path staged_;
    std::atomic<std::uint64_t> received_{0};
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

}  // namespace x4host
