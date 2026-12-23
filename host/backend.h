#pragma once
// The editor's data side: requests from the page run here on bounded worker threads, never on the window thread
// (CDKit's rule: the UI thread only dispatches and paints). Results go back through a callback the window marshals.
//   page -> host: {"type":"request","id":n,"method":"...","params":{...}}
//   host -> page: {"type":"response","id":n,"result":...,"generation":g?} | {"type":"error","id":n,"message":"...","text":"...","args":[...]}
//                 (generation: the request made the game be read again, its change is there from the "game" event with that
//                 number on; text and args: the message as the page can translate it, where there is one)
//                 {"type":"event","name":"game","data":{state,generation,folder,version,extensions,project,error}}
// Methods: docs/EDITOR.md.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "capture.h"
#include "animations.h"
#include "characters.h"
#include "ships.h"
#include "missions.h"
#include "scripts.h"

#include "x4/extension.h"
#include "x4/gamefs.h"
#include "x4/entity.h"
#include "x4/index.h"
#include "x4/text.h"

namespace x4host {

inline constexpr char kFilmHost[] = "films.x4kit.local";  // where the page finds the films of show_film

class Backend {
public:
    // `send` is called from worker threads with a complete JSON message for the page
    // `options`: what the command line gives; the settings and what is found here complete it (settings.h)
    // the window lets the page play this file, and gives its address under https://<kFilmHost>/; called by a worker
    std::function<std::string(const std::filesystem::path&)> show_film;
    // the window keeps these bytes until the page fetches them, once, from the address it gives; called by a worker
    std::function<std::string(std::vector<std::uint8_t>)> lend;
    explicit Backend(std::function<void(std::string)> send, x4::GameFsOptions options);
    ~Backend();  // drains: stops accepting, joins the workers and the loader

    void start();                            // opens the game in the background, then announces it
    void submit(const nlohmann::json& msg);  // a request from the page; returns at once
    void submit(const nlohmann::json& msg, std::function<void(nlohmann::json)> reply);  // the answer goes to `reply`, from a worker
    bool mcp_allowed();  // the setting "mcp"
    long long update_looked();  // when X4Kit last looked for an update of itself (seconds since 1970), kept in settings.json
    void keep_update_looked(long long when);

private:
    struct Views {
        std::shared_ptr<const x4::GameFs> game;  // with the open project, if any
        std::shared_ptr<const x4::GameFs> base;  // without it: what the project's patches are written against
        std::optional<x4::Extension> project;    // the one `game` was opened with
        std::string files;                       // files_stamp of its folder, from just before it was read
    };
    using Jobs = std::deque<std::function<void()>>;
    void work(Jobs& jobs);  // a worker's whole life

    void look_for_changes();
    nlohmann::json handle(const std::string& method, const nlohmann::json& params);
    // (re)opens the views on the loader thread; `with_base` also reopens the view without the project. From its return on
    // views() waits for the new ones. `change` runs under fs_mutex_, for what must change together with them; `remember`:
    // the project is the one open last once it has loaded
    void reload(bool with_base, const std::function<void()>& change = {}, bool remember = false);
    Views views();  // waits while a load runs; throws its error
    nlohmann::json game_state();
    nlohmann::json open_project(const std::filesystem::path& folder);
    void announce();
    // a language's texts with each text resolved once, for name display and text search; rebuilt per game view
    struct Texts {
        x4::TextDb db;
        std::vector<std::pair<x4::TextKey, std::string>> resolved;  // in key order
    };
    std::shared_ptr<const Texts> texts(const std::shared_ptr<const x4::GameFs>& fs, int lang);
    // the merged macro/component index of a game view, built once per view (index/*.xml with every extension)
    std::shared_ptr<const x4::AssetIndex> asset_index(const std::shared_ptr<const x4::GameFs>& fs);
    std::shared_ptr<const x4::EntityStore> entities(const Views& v, const std::string& project_id);
    std::shared_ptr<const x4::MissionStore> missions(const Views& v, const std::string& project_id);
    // each edited document becomes the project's patch (or its file when it is the project's own); one reload after all
    nlohmann::json write_files(const Views& v, const x4::Extension& project, const x4::EditedFiles& files, bool keep_texts = false);
    void remember_project(const std::filesystem::path& folder);
    void forget_open_project();
    void started_well();  // the project opened at the start did not bring X4Kit down: no longer counted (start())
    nlohmann::json start_note_;  // why the mod that was open last is not open (game state "notice"); set before the loader starts
    nlohmann::json change_settings(const nlohmann::json& values);

    std::function<void(std::string)> send_;

    std::mutex fs_mutex_;
    std::condition_variable fs_cv_;
    const x4::GameFsOptions command_line_;
    x4::GameFsOptions options_;               // command line and settings; guarded by fs_mutex_
    std::optional<x4::Extension> project_;    // guarded by fs_mutex_
    Views views_;                             // guarded by fs_mutex_
    std::string fs_error_;                    // guarded by fs_mutex_
    bool loading_ = false;                    // guarded by fs_mutex_
    std::uint64_t generation_ = 0;            // guarded by fs_mutex_: the number of the last load begun
    std::atomic<bool> start_counted_ = false;
    const std::chrono::steady_clock::time_point began_ = std::chrono::steady_clock::now();
    std::thread loader_;                      // one load at a time; joined before the next and at teardown
    std::mutex text_mutex_;                   // guards texts_ and texts_for_
    std::map<int, std::shared_ptr<const Texts>> texts_;
    std::shared_ptr<const x4::GameFs> texts_fs_;  // the view texts_ belong to (a reload makes a new one)
    std::mutex settings_mutex_;               // guards settings.json
    std::mutex index_mutex_;                  // guards index_ and index_fs_
    std::shared_ptr<const x4::AssetIndex> index_;
    std::shared_ptr<const x4::GameFs> index_fs_;
    std::mutex entity_mutex_;                 // guards entities_ and entities_fs_
    std::shared_ptr<const x4::EntityStore> entities_;
    std::shared_ptr<const x4::GameFs> entities_fs_;
    Missions missions_;                       // locks itself
    Scripts scripts_;                         // locks itself
    Characters characters_;                   // locks itself
    Ships ships_;                             // locks itself
    Animations animations_;                   // locks itself
    Voices voices_;                           // locks itself
    std::mutex reload_mutex_;                 // serialises reload() callers around loader_

    std::mutex mutex_;
    std::condition_variable cv_;
    Jobs jobs_;    // what only reads: several workers
    Jobs writes_;  // what changes the mod, the settings or what is open: one worker, so that each starts from what the one
                   // before it left, and a long import keeps no reading request waiting
    bool stopping_ = false;
    std::vector<std::thread> workers_;
};

// a file type's shell icon as RGBA (CDKit's rule: file and folder entities show the operating system's icons)
nlohmann::json file_icon(const std::string& name, bool directory);

}  // namespace x4host
