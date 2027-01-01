#include "backend.h"

#include <set>

#include "x4/ui.h"
#include "x4/entity.h"
#include "x4/gamelog.h"
#include "blender.h"
#include "entities.h"
#include "gameicons.h"
#include "gametest.h"
#include "interface.h"
#include "json_text.h"
#include "map.h"
#include "reports.h"
#include "mcp.h"
#include "models.h"
#include "settings.h"
#include "sky.h"
#include "stations.h"

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#endif

#include <algorithm>

#include "x4/catalog.h"
#include "x4/collision.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/film.h"
#include "x4/media.h"
#include "x4/message.h"
#include "x4/project.h"
#include "x4/sound.h"
#include "x4/summary.h"
#include "x4/text.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr std::size_t kWorkers = 2;              // for reading: a merge of a big library is ~100 ms; two keep the tree responsive
constexpr auto kStartedWell = std::chrono::seconds(20);  // a mod open that long did not bring X4Kit down
thread_local std::uint64_t t_reloaded = 0;       // the load the request this worker carries out has begun (its answer's "generation")

// changes when an XML file of the mod's folder does: names, sizes and times, no content
std::string files_stamp(const std::filesystem::path& folder) {
    std::vector<std::string> found;
    std::error_code ec, one;
    for (auto it = std::filesystem::recursive_directory_iterator(folder, std::filesystem::directory_options::skip_permission_denied, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->path().filename() == ".git") it.disable_recursion_pending();
        if (it->path().extension() != ".xml" || !it->is_regular_file(one)) continue;
        const auto name = it->path().u8string();
        found.push_back(std::format("{}|{}|{}\n", std::string(name.begin(), name.end()), it->file_size(one), it->last_write_time(one).time_since_epoch().count()));
    }
    std::sort(found.begin(), found.end());
    std::string all;
    for (auto& f : found) all += f;
    return all;
}

constexpr std::size_t kMaxText = 16 * 1024 * 1024;  // larger files are not sent to the page as text

std::string step_kind(const x4::MergeStep& s) {
    if (s.replaced) return "replaced";
    if (s.appended) return "appended";
    if (s.ignored) return "ignored";
    return "patch";
}

std::string utf8(const std::filesystem::path& p) {
    auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

json report_messages(const x4::PatchReport& rep) {
    json msgs = json::array();
    for (auto& o : rep.ops)
        if (o.status != x4::OpStatus::Applied && o.status != x4::OpStatus::SkippedByIf &&
            !(o.status == x4::OpStatus::NotFound && o.silent))
            msgs.push_back({{"op", o.index}, {"kind", x4::to_string(o.kind)}, {"sel", o.sel},
                            {"status", x4::to_string(o.status)}, {"message", o.message}});
    return msgs;
}

json overlap_json(const x4::Overlap& o) {
    return {{"kind", x4::to_string(o.kind)}, {"target", o.target}, {"earlier", o.earlier},
            {"later", o.later}, {"earlierSel", o.earlier_sel}, {"laterSel", o.later_sel}};
}

// what goes to the one writing worker. An export only makes a new file outside the mod: it need not wait for an import
bool takes_turns(const std::string& method) {
    if (method == "settings.set") return true;
    if (method.ends_with(".export")) return false;
    const auto& known = mcp_methods();  // (complete: frontend/src/mcp.test.ts)
    return std::any_of(known.begin(), known.end(), [&](auto& m) { return m.writes && method == m.name; });
}

bool changes_mod(const std::string& method) {
    return takes_turns(method) && !method.starts_with("settings.") && !method.starts_with("test.") && (!method.starts_with("project.") || method == "project.author");
}

// where a file new to the game goes in the project: a path below its folder that every Windows takes and that is no part of
// how a mod is packed. `vpath` as the game would name it, with or without extensions/<mod>/
std::filesystem::path new_file_place(const x4::Extension& project, std::string vpath) {
    if (const auto own = "extensions/" + x4::normalize_path(project.dir) + "/"; vpath.starts_with(own)) vpath.erase(0, own.size());
    if (vpath.starts_with("extensions/")) throw x4::Error("the game has no " + vpath + ", and a new file belongs into the open mod");
    const bool type = vpath.ends_with(".xml") || vpath.ends_with(".lua") || vpath.ends_with(".txt") || vpath.ends_with(".md");
    if (!type || vpath.size() > 200) throw x4::Error("a new file ends in .xml, .lua, .txt or .md: " + vpath);
    for (std::size_t at = 0; at <= vpath.size();) {
        const auto end = std::min(vpath.find('/', at), vpath.size());
        const auto part = vpath.substr(at, end - at), stem = part.substr(0, part.find('.'));
        const bool device = stem == "con" || stem == "prn" || stem == "aux" || stem == "nul" ||
                            (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '0' && stem[3] <= '9');
        const bool odd = std::any_of(part.begin(), part.end(), [](char c) { return c < 32 || c > 126 || std::string_view("<>:\"|?*").contains(c); });
        if (part.empty() || part.front() == '.' || part.front() == ' ' || part.back() == '.' || part.back() == ' ' || device || odd)
            throw x4::Error("not a path for a new file: " + vpath);
        at = end + 1;
    }
    const auto file = x4::in_folder(project.folder, x4::utf8_path(vpath));
    // (a junction in the mod may lead out of it)
    const auto root = std::filesystem::weakly_canonical(project.folder), real = std::filesystem::weakly_canonical(file);
    if (std::mismatch(root.begin(), root.end(), real.begin(), real.end()).first != root.end()) throw x4::Error("not a path inside the mod: " + vpath);
    if (std::filesystem::exists(file)) throw x4::Error("the mod already has " + vpath);
    return file;
}

}  // namespace

Backend::Backend(std::function<void(std::string)> send, x4::GameFsOptions options)
    : send_(std::move(send)), command_line_(std::move(options)), options_(with_settings(command_line_, read_settings())) {
    for (std::size_t i = 0; i < kWorkers; ++i) workers_.emplace_back([this] { work(jobs_); });
    workers_.emplace_back([this] { work(writes_); });
}

void Backend::work(Jobs& jobs) {
#ifdef _WIN32
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);  // the shell icon calls need COM
#endif
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [&] { return stopping_ || !jobs.empty(); });
            if (stopping_ && jobs.empty()) break;
            job = std::move(jobs.front());
            jobs.pop_front();
        }
        try {
            job();
            if (start_counted_ && std::chrono::steady_clock::now() - began_ > kStartedWell) started_well();
        } catch (...) {  // (not even the answer could be made: out of memory)
        }
    }
#ifdef _WIN32
    CoUninitialize();
#endif
}

Backend::~Backend() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        jobs_.clear();  // queued requests are dropped: the page is gone
        writes_.clear();
    }
    cv_.notify_all();
    for (auto& w : workers_) w.join();
    std::lock_guard reload(reload_mutex_);
    if (loader_.joinable()) loader_.join();
    if (start_counted_) started_well();
}

void Backend::start() {
    // the mod open when X4Kit was last closed opens again, unless the command line names one
    if (options_.extension_folders.empty()) {
        std::lock_guard lock(settings_mutex_);
        auto s = read_settings();
        if (auto last = s.find("openProject"); last != s.end() && last->is_string()) {
            const auto folder = x4::utf8_path(last->get<std::string>());
            std::error_code ec;
            // Counted until X4Kit has run a while or was closed in order. A mod that brought it down twice in a row stays
            // closed: X4Kit must always start
            const auto count = s.find("openTries");
            const auto tries = count != s.end() && count->is_number_integer() ? count->get<long long>() : 0;
            const bool there = std::filesystem::exists(folder / "content.xml", ec);
            if (there && tries < 2) {
                options_.extension_folders = {folder};
                s["openTries"] = tries + 1;
                start_counted_ = keep_if_possible(s);
            } else {
                start_note_ = {{there ? "failedProject" : "missingProject", utf8(folder)}};  // the page says so once
                s.erase("openProject");
                s.erase("openTries");
                keep_if_possible(s);
            }
        }
    }
    // a project given on the command line opens with the game
    if (!options_.extension_folders.empty()) {
        try {
            project_ = x4::parse_extension(options_.extension_folders.front());
        } catch (const std::exception&) {
            options_.extension_folders.clear();
        }
    }
    reload(true);
}

void Backend::started_well() {
    start_counted_ = false;
    std::lock_guard lock(settings_mutex_);
    auto s = read_settings();
    if (s.erase("openTries")) keep_if_possible(s);
}

void Backend::reload(bool with_base, const std::function<void()>& change, bool remember) {
    // the loader is its own thread, not a pool worker: requests waiting in views() hold workers and must not starve it
    std::lock_guard serial(reload_mutex_);
    if (loader_.joinable()) loader_.join();
    x4::GameFsOptions opt;
    std::optional<x4::Extension> project;
    std::shared_ptr<const x4::GameFs> old_base;
    {
        std::lock_guard lock(fs_mutex_);
        if (change) change();
        loading_ = true;
        t_reloaded = ++generation_;
        opt = options_;
        project = project_;
        old_base = views_.base;
    }
    auto load = [this, opt, project, old_base, with_base, remember] {
        Views v;
        std::string error;
        try {
            if (project) v.files = files_stamp(project->folder);
            if (!project) {
                v.game = v.base = x4::GameFs::open(opt);
            } else {
                if (!with_base && old_base) {
                    v.base = old_base;  // the game without the project does not change when the project does
                } else {
                    auto without = opt;
                    without.extension_folders.clear();
                    without.exclude_ids = {project->id};
                    v.base = x4::GameFs::open(without);
                }
                v.game = x4::GameFs::open(opt, v.base.get());  // laid over the other: only the project is read
            }
        } catch (const std::exception& e) {
            error = e.what();
            v = {};
        } catch (...) {
            error = "the game could not be read";
            v = {};
        }
        v.project = project;
        if (error.empty() && remember && project) remember_project(project->folder);
        {
            std::lock_guard lock(fs_mutex_);
            views_ = std::move(v);
            fs_error_ = error;
            loading_ = false;
        }
        fs_cv_.notify_all();
        announce();
    };
    try {
        loader_ = std::thread(load);
    } catch (const std::system_error&) {  // (no more threads: nobody may wait for this one)
        load();
    }
}

void Backend::announce() {
    try {
        json state;
        try {
            state = game_state();
        } catch (const std::exception& e) {
            state = {{"state", "error"}, {"error", e.what()}};
        }
        send_(dump_json({{"type", "event"}, {"name", "game"}, {"data", std::move(state)}}));
    } catch (...) {  // (out of memory; the page asks for the state itself when it starts)
    }
}

Backend::Views Backend::views() {
    std::unique_lock lock(fs_mutex_);
    fs_cv_.wait(lock, [this] { return !loading_; });
    if (!fs_error_.empty() || !views_.game) throw x4::Error(fs_error_.empty() ? "the game is not loaded" : fs_error_);
    return views_;
}

json Backend::game_state() {
    std::lock_guard lock(fs_mutex_);
    json project = nullptr;
    if (project_)
        project = {{"id", project_->id}, {"name", project_->name}, {"folder", utf8(project_->folder)}};
    if (loading_) return {{"state", "loading"}, {"generation", generation_}, {"project", project}};
    if (!fs_error_.empty() || !views_.game) return {{"state", "error"}, {"generation", generation_}, {"error", fs_error_}, {"project", project},
                {"noGame", !x4::is_game_folder(options_.game.empty() ? x4::find_game_folder() : options_.game)}};
    auto& fs = *views_.game;
    json ext = json::array();
    for (auto& e : fs.load_order()) ext.push_back({{"id", e.id}, {"name", e.name}, {"version", e.version}});
    // every extension found, for the switches in the settings: whether the game loads it (the player's choice, else its
    // content.xml) and whether X4Kit does
    const auto player = x4::read_user_extension_state(options_.user_folder);
    std::set<std::filesystem::path> loaded;
    for (auto& e : fs.load_order()) loaded.insert(e.folder);
    std::map<std::string, std::string> ids;  // id -> the folder of the one that counts
    // switched on and yet not loaded: why, with the name of what it needs
    auto left = [&](const x4::Extension& e) -> json {
        if (!x4::id_fits_folder(e) && !loaded.contains(e.folder)) return {{"why", "reserved"}};
        if (const auto [first, fresh] = ids.emplace(x4::normalize_path(e.id), utf8(e.folder.filename())); !fresh) return {{"why", "double"}, {"detail", first->second}};
        auto it = fs.left_out().find(e.id);
        if (it == fs.left_out().end()) return nullptr;
        auto& [why, detail] = it->second;
        if (why == x4::LeftOut::Ring) return {{"why", "ring"}};
        if (why == x4::LeftOut::Unreadable) return {{"why", "unreadable"}, {"detail", detail}};
        const auto same = [&](const std::string& id) { return x4::normalize_path(id) == x4::normalize_path(detail); };
        for (auto& other : fs.extensions())
            if (same(other.id)) return {{"why", "off"}, {"detail", other.name.empty() ? other.id : other.name}};
        for (auto& d : e.dependencies)
            if (same(d.id) && !d.name.empty()) return {{"why", "missing"}, {"detail", d.name}};
        return {{"why", "missing"}, {"detail", detail}};
    };
    json installed = json::array();
    for (auto& e : fs.extensions())
        installed.push_back({{"id", e.id}, {"name", e.name}, {"description", e.description}, {"folder", utf8(e.folder)},
                             {"game", player.contains(e.id) ? player.at(e.id) : e.enabled}, {"on", loaded.contains(e.folder)}, {"dir", e.dir}, {"left", left(e)},
                             {"egosoft", e.id.starts_with("ego_dlc_") && x4::id_fits_folder(e)}, {"project", project_ && project_->id == e.id},
                             {"workshop", e.workshop}});
    for (auto& b : fs.bad_folders())
        installed.push_back({{"id", b.id}, {"name", b.name}, {"description", ""}, {"folder", b.inner.empty() ? utf8(b.folder) : utf8(b.folder / x4::utf8_path(b.inner))}, {"game", false}, {"on", false},
                             {"dir", utf8(b.folder.filename())}, {"egosoft", false}, {"project", false}, {"workshop", ""},
                             {"left", {{"why", b.inner.empty() ? "broken" : "nested"}, {"detail", b.inner.empty() ? b.error : b.inner}}}});
    return {{"state", "ready"},
            {"generation", generation_},
            {"notice", start_note_},
            {"installed", installed},
            {"folder", utf8(fs.game_folder())},
            {"version", fs.game_version()},
            {"extensions", ext},
            {"warnings", fs.warnings()},
            {"project", project}};
}

json Backend::change_settings(const json& values) {
    json settings;
    {
        std::lock_guard lock(settings_mutex_);
        settings = read_settings();
        if (auto refused = x4host::change_settings(settings, values); !refused.empty()) return {{"refused", refused}};
        write_settings(settings);
    }
    auto next = with_settings(command_line_, settings);
    bool other_game;
    {
        std::lock_guard lock(fs_mutex_);
        other_game = next.game != options_.game || next.user_folder != options_.user_folder || next.workshop != options_.workshop ||
                     next.overrides != options_.overrides;
        next.extension_folders = options_.extension_folders;  // the open project stays open
        options_ = next;
    }
    if (other_game) {
        reload(true);
        announce();  // (the page shows that it reads, also after "not found")
        std::unique_lock lock(fs_mutex_);
        fs_cv_.wait(lock, [this] { return !loading_; });  // answered when the other game is there: the page waits with it
    }
    return describe_settings(command_line_, settings);
}

void Backend::remember_project(const std::filesystem::path& folder) {
    // newest first, no duplicates, at most 10; a broken file is replaced
    std::lock_guard lock(settings_mutex_);
    auto s = read_settings();
    json recent = json::array({utf8(folder)});
    for (auto& r : s.value("recentProjects", json::array()))
        if (r.is_string() && r != recent[0] && recent.size() < 10) recent.push_back(r);
    s["recentProjects"] = recent;
    s["openProject"] = utf8(folder);  // opened again at the next start
    s.erase("openTries");
    keep_if_possible(s);
}

void Backend::forget_open_project() {
    std::lock_guard lock(settings_mutex_);
    auto s = read_settings();
    if (s.erase("openProject") + s.erase("openTries")) keep_if_possible(s);
}

std::shared_ptr<const Backend::Texts> Backend::texts(const std::shared_ptr<const x4::GameFs>& fs, int lang) {
    std::lock_guard lock(text_mutex_);
    if (texts_fs_ != fs) {
        texts_.clear();
        texts_fs_ = fs;
    }
    // built under the lock: a second request for the same language waits instead of building it twice
    std::function<std::shared_ptr<const Texts>(int)> get = [&](int l) -> std::shared_ptr<const Texts> {
        if (auto it = texts_.find(l); it != texts_.end()) return it->second;
        auto english = l == x4::kEnglish ? nullptr : get(x4::kEnglish);  // the fallback, built whole first
        auto t = std::make_shared<Texts>();
        if (english && !std::ranges::contains(x4::TextDb::languages(*fs), l)) return texts_[l] = english;  // (a game without that language)
        t->db = x4::TextDb::load(*fs, l);
        x4::ResolveOptions opt;
        opt.fallback = english ? &english->db : nullptr;
        t->resolved.reserve(t->db.texts().size());
        for (auto& [k, raw] : t->db.texts()) t->resolved.emplace_back(k, x4::resolve_text(t->db, raw, k.page, opt));
        texts_[l] = t;
        return t;
    };
    return get(lang);
}

std::shared_ptr<const x4::AssetIndex> Backend::asset_index(const std::shared_ptr<const x4::GameFs>& fs) {
    std::lock_guard lock(index_mutex_);
    if (index_fs_ != fs || !index_) {
        index_ = std::make_shared<x4::AssetIndex>(x4::AssetIndex::load(*fs));  // keeps a file check on *fs:
        index_fs_ = fs;                                                         // index_fs_ keeps fs alive with it
    }
    return index_;
}

std::shared_ptr<const x4::EntityStore> Backend::entities(const Views& v, const std::string& project_id) {
    std::lock_guard lock(entity_mutex_);
    if (entities_fs_ != v.game || !entities_) {
        auto fresh = std::make_shared<x4::EntityStore>(
            v.game, v.base, asset_index(v.game), project_id, [this, game = v.game](int lang) {
                auto t = texts(game, lang);
                return std::shared_ptr<const x4::TextDb>(t, &t->db);
            });
        if (entities_) fresh->take_over(*entities_);  // what the save did not touch is not read anew
        entities_ = std::move(fresh);
        entities_fs_ = v.game;
    }
    return entities_;
}

std::shared_ptr<const x4::MissionStore> Backend::missions(const Views& v, const std::string& project_id) {
    return missions_.store(v.game, v.base, project_id, [this, game = v.game](int lang) {
        auto t = texts(game, lang);
        return std::shared_ptr<const x4::TextDb>(t, &t->db);
    });
}

json Backend::write_files(const Views& v, const x4::Extension& project, const x4::EditedFiles& files, bool keep_texts) {
    json out = json::array();
    // (asked before the files change; a text somebody made for scripts stays until they remove it)
    auto all = keep_texts ? x4::EditedFiles{} : entities(v, project.id)->unused_texts(files);
    if (!all.empty())  // (in one go with the edit: all of it is written or nothing. It began from the edited texts where there are any)
        for (auto& [path, doc] : files) {
            if (all.contains(path)) continue;
            auto& copy = all[path];
            if (doc) copy = std::make_unique<pugi::xml_document>(), copy->reset(*doc);
        }
    try {
        for (auto& w : x4::write_project_files(*v.base, project.folder, all.empty() ? files : all)) out.push_back({{"path", w.path}, {"ops", w.ops}});
    } catch (...) {  // (some may be written: the view has to show what is there now)
        reload(false);
        throw;
    }
    reload(false);
    return out;
}

json Backend::open_project(const std::filesystem::path& folder) {
    auto ext = x4::parse_extension(folder);  // throws without a content.xml
    reload(true, [&] {
        project_ = ext;
        options_.extension_folders = {folder};
    }, true);
    return {{"id", ext.id}, {"name", ext.name}, {"folder", utf8(folder)}, {"packed", x4::is_packed_extension(folder)}};
}

bool Backend::mcp_allowed() {
    std::lock_guard lock(settings_mutex_);
    return x4host::mcp_allowed(read_settings());
}

long long Backend::update_looked() {
    std::lock_guard lock(settings_mutex_);
    const auto s = read_settings();
    auto it = s.find("updateLooked");
    return it != s.end() && it->is_number_integer() ? it->get<long long>() : 0;
}

void Backend::keep_update_looked(long long when) {
    std::lock_guard lock(settings_mutex_);
    auto s = read_settings();
    s["updateLooked"] = when;
    keep_if_possible(s);
}

// Names of the game may hold its markup (ESC and a colour or an icon), which only the page's <GameText> shows. Every answer
// loses it here, so that no list, tooltip or drawing can print the codes; left are the ones that show the colours or edit them.
static bool keeps_markup(const std::string& method) {
    static const std::set<std::string, std::less<>> kept = {"entity.list", "entity.removed", "entity.get", "entity.table", "entity.texts", "entity.research",
                                                            "project.check", "project.changes", "text.search", "mission.get", "script.get", "script.texts"};
    return kept.contains(method) || method.starts_with("report.");
}
static void without_markup(json& j) {
    if (j.is_string()) {
        auto& s = j.get_ref<std::string&>();
        if (s.find('\x1b') != std::string::npos) s = x4::plain_text(s);
    } else if (j.is_structured()) {
        for (auto& x : j) without_markup(x);
    }
}

void Backend::submit(const json& msg) {
    submit(msg, [this](json reply) { send_(dump_json(reply)); });
}

void Backend::submit(const json& msg, std::function<void(json)> answer) {
    auto id = msg.value("id", json());
    auto method = msg.value("method", std::string());
    auto params = msg.value("params", json::object());
    auto mod = msg.value("mod", std::string());  // the one the page shows (frontend/src/bridge.ts)
    std::lock_guard lock(mutex_);
    if (stopping_) return;
    const bool writes = takes_turns(method);
    (writes ? writes_ : jobs_).emplace_back([this, writes, id, method, params, mod, answer = std::move(answer)] {
        json reply;
        t_reloaded = 0;
        try {
            if (writes && changes_mod(method)) {
                look_for_changes();
                std::lock_guard open(fs_mutex_);
                if (!mod.empty() && mod != (project_ ? utf8(project_->folder) : std::string()))
                    throw x4::MessageError({x4::L("Not saved: these edits were made in the mod in %1. Open it again to save them."), {mod}});
            }
            auto result = handle(method, params);
            if (!keeps_markup(method)) without_markup(result);
            reply = {{"type", "response"}, {"id", id}, {"result", std::move(result)}};
        } catch (const x4::MessageError& e) {
            reply = {{"type", "error"}, {"id", id}, {"message", e.what()}};
            reply.update(error_json(e));
        } catch (const std::exception& e) {
            reply = {{"type", "error"}, {"id", id}, {"message", e.what()}};
        } catch (...) {
            reply = {{"type", "error"}, {"id", id}, {"message", "unknown error"}};
        }
        if (t_reloaded) reply["generation"] = t_reloaded;
        answer(std::move(reply));
    });
    cv_.notify_all();  // (each of the two queues has workers of its own)
}

// Another program (a text editor, git) may have changed the mod's files since they were read, and a save made from the old
// ones would write over that. So before anything is written the mod is read again if its files are not as they were
void Backend::look_for_changes() {
    Views v;
    {
        std::unique_lock lock(fs_mutex_);
        fs_cv_.wait(lock, [this] { return !loading_; });
        v = views_;
    }
    if (v.project && files_stamp(v.project->folder) != v.files) reload(false);
}

json Backend::handle(const std::string& method, const json& params) {
    if (method == "app.info") return {{"version", X4KIT_VERSION}};
    if (method == "game.state") return game_state();
    if (method.starts_with("blender.")) return handle_blender(chosen_blender(read_settings()), method, params);
    if (method == "files.icon") return file_icon(params.value("name", ""), params.value("directory", false));

    // projects: an extension in source form, always active on top of the game (docs/PROJECTS.md)
    if (method == "project.open") return open_project(x4::utf8_path(params.value("path", "")));
    if (method == "project.new") {
        auto folder = x4::utf8_path(params.value("path", ""));
        x4::NewProject p;
        p.id = params.value("id", "");
        p.name = params.value("name", "");
        p.author = params.value("author", "");
        auto v = views();  // the game version and the installed DLCs, as the CLI's new does
        p.game_version = v.base->game_version();
        for (auto& e : v.base->extensions())
            if (e.id.starts_with("ego_dlc_")) p.optional_dependencies.push_back(e.id);
        x4::create_project(folder, p);
        return open_project(folder);
    }
    if (method == "settings.get") {
        std::lock_guard lock(settings_mutex_);
        return describe_settings(command_line_, read_settings());
    }
    if (method == "settings.set") return change_settings(params.value("values", json::object()));
    if (method == "settings.systemAccent") return system_accent();
    if (method == "project.unpack") {
        // the source form of a packed mod, then opened in its place; progress as "unpack" events
        const auto from = x4::utf8_path(params.value("from", std::string())), to = x4::utf8_path(params.value("to", std::string()));
        int shown = -1;
        x4::unpack_extension(from, to, [&](std::uint64_t done, std::uint64_t total) {
            const int percent = total ? static_cast<int>(done * 100 / total) : 100;
            if (percent == shown) return;
            shown = percent;
            send_(dump_json({{"type", "event"}, {"name", "unpack"}, {"data", {{"percent", percent}}}}));
        });
        return open_project(to);
    }
    if (method == "project.copy") {
        std::filesystem::path from;
        {
            std::lock_guard lock(fs_mutex_);
            if (!project_) throw x4::Error("no project is open");
            from = project_->folder;
        }
        return open_project(x4::copy_project(from, x4::utf8_path(params.value("to", std::string()))));
    }
    if (method == "project.close") {
        reload(true, [&] {
            project_.reset();
            options_.extension_folders.clear();
        });
        forget_open_project();  // closed by the user: the next start begins without a mod
        return true;
    }

    auto v = views();
    auto& fs = *v.game;
    const auto& project = v.project;
    // A packed mod keeps its patches in catalogs: a loose patch beside them would hold all of the mod's changes a second
    // time. Until X4Kit edits packed mods (as an add-on or unpacked), it writes nothing into one.
    if (project && changes_mod(method)) x4::require_unpacked(project->folder);

    const VoiceContext spoken{v.game, v.base, project, [this, game = v.game](int lang) {
                                  auto t = texts(game, lang);
                                  return std::shared_ptr<const std::vector<std::pair<x4::TextKey, std::string>>>(t, &t->resolved);
                              }, [this] { reload(false); }};
    if (method.starts_with("voice.") || method.starts_with("capture.")) return voices_.handle(spoken, method, params);
    if (method == "sound.tracks") {
        json out = json::array();
        if (params.value("kind", std::string()) == "voicesequence") {
            const int lang = params.value("lang", x4::kEnglish);
            const auto words = texts(v.game, lang), english = texts(v.game, x4::kEnglish);
            for (auto& s : x4::voice_tracks(*v.game, *entities(v, project ? project->id : std::string())->document("libraries/voicesequences.xml"), params.value("id", std::string()), lang))
                out.push_back({{"path", s.path}, {"title", x4::resolve_text(words->db, s.title, 0, {.fallback = &english->db})}, {"weight", 1}});
            return out;
        }
        for (auto& s : x4::sound_tracks(*v.game, *entities(v, project ? project->id : std::string())->document("libraries/sound_library.xml"), params.value("id", std::string())))
            out.push_back({{"path", s.path}, {"title", s.title}, {"weight", s.weight}});
        return out;
    }
    if (method == "film.open") {
        if (const auto video = params.value("video", std::string()); !video.empty()) {  // by its file: the page "Media"
            const auto at = x4::film_file(*v.game, video.ends_with(".mkv") ? video.substr(0, video.size() - 4) : video);
            if (at.empty() || !show_film) throw x4::Error("no video file for this film");
            return {{"url", show_film(at)}};
        }
        const auto films = entities(v, project ? project->id : std::string())->document(std::string(x4::kFilmLibrary));
        const auto film = films->document_element().find_child_by_attribute("film", "id", params.value("id", std::string()).c_str());
        const auto file = film ? x4::film_file(*v.game, film.attribute("video").value()) : std::filesystem::path();
        if (file.empty() || !show_film) throw x4::Error("no video file for this film");
        return {{"url", show_film(file)}};
    }
    if (method == "media.list" || method == "media.remove") {
        if (!project) return json::array();
        if (method == "media.remove") {
            const auto path = params.value("path", std::string()), own = "extensions/" + x4::normalize_path(project->dir) + "/";
            const auto store = entities(v, project->id);
            const auto music = x4::own_music(*store);  // (its entry in the library goes along)
            if (const auto m = std::ranges::find_if(music, [&](auto& x) { return own + x.file == x4::normalize_path(path); }); m != music.end())
                x4::write_picture(*v.base, project->folder, x4::remove_music(*store, m->id));
            else if (const auto at = x4::normalize_path(path); at.starts_with(own) && x4::own_film(*store, at.substr(own.size())))  // (nor would its scene show anything)
                x4::write_picture(*v.base, project->folder, x4::remove_film(*store, at.substr(own.size())));
            else x4::remove_media(*v.game, *v.base, *project, path);
            reload(false);
            return json::array();
        }
        json out = json::array();
        for (auto& m : x4::project_media(*v.game, *v.base, *project)) out.push_back({{"kind", m.kind}, {"path", m.path}, {"size", m.size}, {"replaces", m.replaces}, {"voice", m.voice}, {"usedBy", m.used_by}});
        return out;
    }
    if (method == "sound.file") return sound_file(*v.game, params.value("path", std::string()));
    if (method.starts_with("icon.")) return handle_icon(v.game, method, params);
    auto script_store = [&](const std::shared_ptr<const x4::MissionStore>& scripts) {
        return scripts_.store(scripts, v.game, v.base, project ? project->id : std::string(), [this, game = v.game](int lang) {
            auto t = texts(game, lang);
            return std::shared_ptr<const x4::TextDb>(t, &t->db);
        }, [this, game = v.game] { return asset_index(game); });
    };
    if (method.starts_with("map."))
        return handle_map(*entities(v, project ? project->id : std::string()), *asset_index(v.game), [&](const x4::EditedFiles& files) {
            if (!project) throw x4::Error("no project is open");
            return write_files(v, *project, files);
        }, {[&](const std::vector<std::string>& keys, int lang) { return script_store(missions(v, project ? project->id : std::string()))->naming(keys, lang, false); },
            [&](const std::string& mod) {
                if (!project) throw x4::Error("no project is open");
                if (mod != project->id) x4::load_after(project->folder, mod);
            }}, method, params);
    if (method.starts_with("report.")) {
        const WriteFiles write = [&](const x4::EditedFiles& files) {
            if (!project) throw x4::Error("no project is open");
            return write_files(v, *project, files);
        };
        auto o = [&] { std::lock_guard lock(fs_mutex_); return options_; }();
        return handle_report({*entities(v, project ? project->id : std::string()), project ? &*project : nullptr, std::move(o), write}, method, params);
    }
    if (method == "project.changes") {
        if (!project) return json::array();
        return changes_json(x4::with_voice_changes(project->folder, x4::with_animation_changes(*entities(v, project->id), project->folder, project->dir, x4::project_summary(*entities(v, project->id), *missions(v, project->id), project->folder, project->dir,
                                                params.value("lang", x4::kEnglish))), [&](const x4::VoiceLine& l) { return Voices::words(spoken, l); }));
    }
    if (method.starts_with("test.")) {
        auto o = [&] { std::lock_guard lock(fs_mutex_); return options_; }();
        return handle_game_test({v.game, project, o.user_folder, o.steam, [&](int lang) { return handle("project.changes", {{"lang", lang}}); }}, method, params);
    }
    // an imported ship, module or weapon taken out of the mod goes with its meshes, textures and component (host/ships.cpp)
    if ((method == "entity.remove" || method == "entity.revert") && project && params.value("field", std::string()).empty())
        for (auto& s : x4::project_models(project->folder))
            if (x4::to_string(s.kind) == params.value("kind", std::string()) && s.ware == params.value("id", std::string())) {
                x4::remove_ship(*entities(v, project->id), *v.base, project->folder, s.id, s.kind, params.value("lang", x4::kEnglish));
                reload(false);
                return json::array();
            }
    if (method == "entity.uses") {  // for the page and before something is removed; the page asks again while the scripts are read
        const auto store = entities(v, project ? project->id : std::string());
        const auto kind = params.value("kind", std::string()), id = params.value("id", std::string());
        const int lang = params.value("lang", x4::kEnglish);
        const auto all = store->uses(kind, id, lang);
        json uses = json::array(), scripts = json::array();
        for (auto& u : all.uses) uses.push_back({{"kind", u.kind}, {"id", u.id}, {"name", u.name}, {"path", u.path}, {"page", u.page}, {"breaks", !u.minor && !(u.by_macro && all.macro_stays)}, {"minor", u.minor}});
        const auto named = x4::scripts_of(*script_store(missions(v, project ? project->id : std::string())), *store, kind, id, all.macro_stays, lang, false);
        if (named)
            for (auto& s : *named) scripts.push_back({{"id", s.use.script.id}, {"name", s.use.script.name}, {"nameKey", s.use.script.name_key}, {"breaks", s.breaks}});
        return {{"macroStays", all.macro_stays}, {"uses", std::move(uses)}, {"scripts", std::move(scripts)}, {"pending", !named}};
    }
    if (method.starts_with("entity.") || method.starts_with("pad.")) {
        auto store = entities(v, project ? project->id : std::string());
        return handle_entity(*store, [&](const x4::EditedFiles& files) {
            if (!project) throw x4::Error("no project is open");
            return write_files(v, *project, files);
        }, method, params);
    }
    if (method.starts_with("animation."))
        return animations_.handle({v.game, v.base, entities(v, project ? project->id : std::string()), project, [this] { reload(false); }}, method, params);
    if (method.starts_with("character."))
        return characters_.handle({v.game, v.base, entities(v, project ? project->id : std::string()), project, [this] { reload(false); },
                                   [this](const json& p) { send_(dump_json({{"type", "event"}, {"name", "character"}, {"data", p}})); }},
                                  method, params);
    if (method.starts_with("ship.")) {
        const int lang = params.value("lang", x4::kEnglish);
        return ships_.handle({v.game, v.base, entities(v, project ? project->id : std::string()), asset_index(v.game), project,
                              [this, game = v.game, lang](const std::string& s) -> std::string {
                                  auto key = x4::parse_text_ref(s);
                                  if (!key) return s;
                                  auto t = texts(game, lang);
                                  auto it = std::lower_bound(t->resolved.begin(), t->resolved.end(), *key, [](auto& e, const x4::TextKey& k) { return e.first < k; });
                                  return it != t->resolved.end() && it->first == *key ? it->second : x4::missing_text(*key);
                              },
                              [this] { reload(false); },
                              [this](const json& p) { send_(dump_json({{"type", "event"}, {"name", "ship"}, {"data", p}})); }},
                             method, params);
    }
    if (method.starts_with("ui."))
        return handle_interface({v.base, entities(v, project ? project->id : std::string()), project, [this] { reload(false); }}, method, params);
    if (method.starts_with("mission."))
        return handle_mission(*missions(v, project ? project->id : std::string()), [&](const x4::EditedFiles& files) {
            if (!project) throw x4::Error("no project is open");
            return write_files(v, *project, files);
        }, method, params);
    if (method.starts_with("script.")) {
        const auto scripts = missions(v, project ? project->id : std::string());
        return handle_script(*script_store(scripts), *scripts, [&](const x4::EditedFiles& files) {
            if (!project) throw x4::Error("no project is open");
            return write_files(v, *project, files, true);
        }, method, params);
    }
    if (method.starts_with("sky.")) {
        const auto store = entities(v, project ? project->id : std::string());
        return handle_sky({*store, *v.game, *v.base, [this] { reload(false); }}, method, params);
    }
    if (method.starts_with("model.") || method.starts_with("station.")) {
        // the 3D view's requests live in host/models.cpp
        const int lang = params.value("lang", x4::kEnglish);
        // names as the forms read them: any number of references in one text ("{999840,204810} {999840,101}"), the mods' texts too
        auto store = entities(v, project ? project->id : std::string());
        ModelContext ctx{v.game, asset_index(v.game), [store, lang](const std::string& s) -> std::string { return store->readable(s, lang); }, {}};
        if (params.value("binary", false)) ctx.lend = lend;  // (the page asks so; an assistant reads the answer itself)
        return method.starts_with("station.") ? handle_station(ctx, method, params) : handle_model(ctx, method, params);
    }
    auto of_project = [&](const x4::VirtualFile& f) {
        if (!project) return false;
        return (f.base && f.base->owner == project->id) || std::any_of(f.patches.begin(), f.patches.end(), [&](auto& p) { return p.owner == project->id; });
    };
    if (method == "files.list") {
        // the immediate children of a folder of the virtual tree; the sorted map lets a sub-folder be skipped whole
        std::string folder = x4::normalize_path(params.value("path", ""));
        std::string prefix = folder.empty() ? "" : folder + "/";
        const bool mine = params.value("mine", false);  // only what the open mod adds or changes
        json dirs = json::array(), files = json::array();
        auto& all = fs.files();
        for (auto it = all.lower_bound(prefix); it != all.end() && it->first.starts_with(prefix);) {
            std::string rest = it->first.substr(prefix.size());
            auto slash = rest.find('/');
            if (slash != std::string::npos) {
                std::string name = rest.substr(0, slash);
                const auto end = all.lower_bound(prefix + name + char('/' + 1));  // past everything under it
                if (mine && std::none_of(it, end, [&](auto& f) { return of_project(f.second); })) {
                    it = end;
                    continue;
                }
                dirs.push_back({{"name", name}, {"path", prefix + name}});
                it = end;
                continue;
            }
            auto& vf = it->second;
            if (mine && !of_project(vf)) {
                ++it;
                continue;
            }
            json patches = json::array();
            for (auto& p : vf.patches) patches.push_back(p.owner);
            files.push_back({{"name", rest},
                             {"path", vf.path},
                             {"size", vf.base ? vf.base->size : 0},
                             {"source", vf.base ? vf.base->origin() : ""},
                             {"owner", vf.base ? vf.base->owner : ""},
                             {"patches", patches}});
            ++it;
        }
        return {{"dirs", dirs}, {"files", files}};
    }
    if (method == "files.search") {
        // every virtual path containing the text (any spelling); the best `limit` (default 10000) and the total, as
        // CDKit's page-wide search: shorter paths and name hits first
        std::string q = x4::normalize_path(params.value("query", ""));
        std::size_t limit = std::min<std::size_t>(params.value("limit", 10000), 10000);
        if (q.empty()) return {{"total", 0}, {"results", json::array()}};
        const bool mine = params.value("mine", false);
        std::vector<const std::string*> hits;
        for (auto& [path, vf] : fs.files())
            if (vf.base && path.find(q) != std::string::npos && (!mine || of_project(vf))) hits.push_back(&path);
        auto score = [&](const std::string* p) {
            auto slash = p->rfind('/');
            bool in_name = p->find(q, slash == std::string::npos ? 0 : slash + 1) != std::string::npos;
            return std::pair(in_name ? 0 : 1, p->size());
        };
        std::size_t n = std::min(limit, hits.size());
        std::partial_sort(hits.begin(), hits.begin() + n, hits.end(), [&](auto a, auto b) { return score(a) < score(b); });
        json results = json::array();
        for (std::size_t i = 0; i < n; ++i) {
            auto& vf = fs.files().at(*hits[i]);
            json patches = json::array();
            for (auto& p : vf.patches) patches.push_back(p.owner);
            auto slash = vf.path.rfind('/');
            results.push_back({{"name", vf.path.substr(slash == std::string::npos ? 0 : slash + 1)},
                               {"path", vf.path},
                               {"size", vf.base->size},
                               {"source", vf.base->origin()},
                               {"owner", vf.base->owner},
                               {"patches", patches}});
        }
        return {{"total", hits.size()}, {"results", results}};
    }
    if (method == "text.languages") return x4::TextDb::languages(fs);
    if (method == "text.resolve") {
        // game-data values such as name="{20101,10101}" as the player reads them
        auto t = texts(v.game, params.value("lang", x4::kEnglish));
        x4::ResolveOptions opt;
        json out = json::array();
        for (auto& value : params.value("values", json::array())) {
            if (!value.is_string()) {
                out.push_back(nullptr);
                continue;
            }
            auto key = x4::parse_text_ref(value.get<std::string>());
            if (!key) {
                out.push_back(nullptr);
                continue;
            }
            auto it = std::lower_bound(t->resolved.begin(), t->resolved.end(), *key,
                                       [](auto& e, const x4::TextKey& k) { return e.first < k; });
            out.push_back(it != t->resolved.end() && it->first == *key ? json(it->second) : json(x4::missing_text(*key)));
        }
        return out;
    }
    if (method == "hover.info") {
        // what a word under the mouse in the code editor stands for: a text reference or a macro/component name
        std::string word = params.value("word", "");
        const int lang = params.value("lang", x4::kEnglish);
        if (word.empty() || word.size() > 200) return nullptr;
        if (auto key = x4::parse_text_ref(word)) {
            auto t = texts(v.game, lang);
            auto it = std::lower_bound(t->resolved.begin(), t->resolved.end(), *key,
                                       [](auto& e, const x4::TextKey& k) { return e.first < k; });
            return {{"kind", "text"}, {"ref", word},
                    {"text", it != t->resolved.end() && it->first == *key ? it->second : x4::missing_text(*key)}};
        }
        auto idx = asset_index(v.game);
        if (auto m = idx->macros.resolve(word); m && !m->entry->wildcard) {
            json r = {{"kind", "macro"}, {"name", word}, {"path", m->path}, {"exists", m->exists},
                      {"owner", m->entry->owner}};
            std::string err;
            if (auto rm = x4::find_macro(*v.game, *idx, word, &err)) {
                auto t = texts(v.game, lang);
                auto en = texts(v.game, x4::kEnglish);
                x4::ResolveOptions opt;
                opt.fallback = &en->db;
                r["class"] = rm->info.cls;
                r["component"] = rm->info.component;
                r["display"] = x4::macro_display_name(rm->info, t->db, opt);
            }
            return r;
        }
        if (auto m = idx->components.resolve(word); m && !m->entry->wildcard)
            return {{"kind", "component"}, {"name", word}, {"path", m->path}, {"exists", m->exists},
                    {"owner", m->entry->owner}};
        return nullptr;
    }
    if (method == "text.search") {
        // resolved texts containing the query (case-insensitive), or the exact {page,id}; best `limit` and the total
        auto t = texts(v.game, params.value("lang", x4::kEnglish));
        std::string raw_q = params.value("query", "");
        std::string q = x4::folded(raw_q);
        std::size_t limit = std::min<std::size_t>(params.value("limit", 10000), 10000);
        json results = json::array();
        std::size_t total = 0;
        auto key = x4::parse_text_ref(raw_q);
        for (auto& [k, text] : t->resolved) {
            bool hit = key ? k == *key : (!q.empty() && x4::folded(text).find(q) != std::string::npos);
            if (!hit) continue;
            if (results.size() < limit)
                results.push_back({{"page", k.page}, {"id", k.id}, {"text", text.size() > 400 ? text.substr(0, 400) : text}});
            ++total;
        }
        return {{"total", total}, {"results", results}};
    }
    if (method == "files.raw") {
        auto vf = fs.find(params.value("path", ""));
        if (!vf || !vf->base) throw x4::Error("no such file");
        if (vf->base->size > kMaxText) throw x4::Error("too large to show");
        auto bytes = fs.read(*vf->base);
        return {{"text", std::string(bytes.begin(), bytes.end())}, {"source", vf->base->origin()}};
    }
    if (method == "files.merged") {
        auto m = fs.merge_xml(params.value("path", ""), x4::NonDiffMode::Append, params.value("overlaps", true));
        json steps = json::array();
        for (auto& s : m.steps)
            steps.push_back({{"owner", s.file.owner},
                             {"origin", s.file.origin()},
                             {"kind", step_kind(s)},
                             {"applied", s.report.count(x4::OpStatus::Applied)},
                             {"skipped", s.report.count(x4::OpStatus::SkippedByIf)},
                             {"errors", s.report.errors()},
                             {"messages", report_messages(s.report)}});
        json overlaps = json::array();
        for (auto& o : m.overlaps) overlaps.push_back(overlap_json(o));
        // (the text can be edited: with the open mod's patch last. Steps and overlaps are the game's)
        return {{"text", x4::to_string(*fs.merge_for_edit(params.value("path", "")))}, {"steps", steps}, {"overlaps", overlaps}};
    }
    if (method == "patch.preview" || method == "project.author") {
        // against the game without the project: the project's patch for a path is the whole difference to the edit
        auto vpath = x4::normalize_path(params.value("path", ""));
        if (const auto there = v.base->find(vpath); !there || !there->base) {
            // new to the game: a file of the mod's own, as it is
            if (!project) throw x4::Error("no project is open");
            const auto file = new_file_place(*project, vpath);
            const auto text = params.value("text", std::string());
            if (file.extension() == ".xml") {
                const auto doc = x4::parse_xml(std::string_view(text), "the new file");
                if (const auto fault = x4::xml_fault(text); !fault.empty()) throw x4::Error("the new file:" + fault);
                if (std::string_view(doc->document_element().name()) == "diff") throw x4::Error("the game has no " + vpath + " to patch");
            }
            if (method == "patch.preview") return {{"ops", 1}, {"diff", text}, {"created", true}};
            x4::write_file(file, text);
            reload(false);
            return {{"ops", 1}, {"file", utf8(file)}, {"written", true}, {"created", true}};
        }
        const bool preview = method == "patch.preview";
        const auto text = params.value("text", std::string());
        const auto edited = x4::parse_xml(std::string_view(text), "edited");
        if (!project) {
            if (!preview) throw x4::Error("no project is open");
            auto d = x4::make_diff(*v.base->merge_xml(vpath).doc, *edited, x4::project_diff_options(vpath));
            return {{"ops", d.ops}, {"diff", x4::to_string(*d.diff)}};
        }
        // The mod's patch may be somebody's own work, and it can change under an open editor. A text made from another
        // state would take out what came since: the caller says what it was made from (`was`), and a patch file that came
        // or went since the game was read counts as changed too
        auto dest = x4::in_folder(project->folder, x4::safe_relative(vpath));
        if (!preview) {
            const auto seen = v.game->find(vpath);
            const bool known = seen && std::any_of(seen->patches.begin(), seen->patches.end(), [&](auto& p) { return p.owner == project->id && p.source == x4::Source::Loose && !x4::GameFs::any_language(p); });
            std::error_code ec;
            const bool moved = known != std::filesystem::exists(dest, ec);
            if (moved) reload(false);
            if (moved || (params.contains("was") && x4::to_string(*v.game->merge_for_edit(vpath)) != params["was"].get_ref<const std::string&>()))
                throw x4::MessageError({x4::L("%1 has changed since it was read. Nothing was written: look at it again."), {vpath}});
        }
        const auto p = x4::project_patch(*v.base, project->folder, vpath, *edited);
        if (preview) return {{"ops", p.ops}, {"diff", p.text}, {"taken", p.taken}};
        if (!p.file.empty()) dest = x4::in_folder(project->folder, x4::safe_relative(p.file));
        if (!p.taken.empty() && !params.contains("was")) {
            std::string which;
            for (auto& o : p.taken) which += "\n" + o;
            throw x4::Error("this takes out or rewrites operations of the mod's own patch " + vpath + "; nothing was written. Read the file and send the text you changed as `was`:" + which);
        }
        x4::FileSet set;
        const bool removed = p.text.empty() && std::filesystem::exists(dest);
        const bool written = p.added || p.whole || !p.taken.empty();
        if (removed) set.remove(dest);  // (nothing differs from the game any more)
        else if (written && !p.text.empty()) set.write(dest, p.text);
        set.commit();
        if (removed || written) reload(false);  // the project view shows the new patch; the base stays
        json out = {{"ops", p.ops}, {"file", utf8(dest)}, {"written", written && !removed}, {"taken", p.taken}};
        if (removed) out["removed"] = true;
        return out;
    }
    if (method == "project.check") {
        if (!project) throw x4::Error("no project is open");
        json files = json::array(), overlaps = json::array(), problems = json::array();
        std::size_t applied = 0, errors = 0, own = 0;
        for (auto& [path, vf] : fs.files()) {
            if (vf.base && vf.base->owner == project->id) ++own;
            bool mine = std::any_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project->id; });
            // (a t/0001.xml stands in for every language: told once)
            if (!mine || (path != "t/0001-l044.xml" && std::any_of(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return p.owner == project->id && x4::GameFs::any_language(p); }))) continue;
            if (!vf.base) {
                problems.push_back({{"path", path}, {"problem", "missingBase"}});
                continue;
            }
            // since 9.00 the game takes no resources from regions: such a mod loads without an error and does nothing
            if (path == "libraries/region_definitions.xml" && std::atoi(fs.game_version().c_str()) >= 900)
                for (auto& p : vf.patches) {
                    if (p.owner != project->id) continue;
                    auto bytes = fs.read(p);
                    std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                    if (text.find("<resource") != text.npos || text.find("/resource") != text.npos) {
                        problems.push_back({{"path", path}, {"problem", "oldResources"}});
                        break;
                    }
                }
            if (!path.ends_with(".xml")) {
                if (vf.base->owner == project->id) continue;  // (its subst catalog replaces it as well)
                problems.push_back({{"path", path}, {"problem", "notXml"}});
                continue;
            }
            auto m = fs.merge_xml(path, x4::NonDiffMode::Append, true);
            json others = json::array();
            for (auto& s : m.steps) {
                if (s.file.owner != project->id) {
                    if (!s.file.owner.empty()) others.push_back(s.file.owner);
                    continue;
                }
                applied += s.report.count(x4::OpStatus::Applied);
                errors += s.report.errors();
                files.push_back({{"path", path},
                                 {"kind", step_kind(s)},
                                 {"applied", s.report.count(x4::OpStatus::Applied)},
                                 {"errors", s.report.errors()},
                                 {"messages", report_messages(s.report)},
                                 {"others", others}});
            }
            for (auto& o : m.overlaps)
                if (o.earlier == project->id || o.later == project->id) overlaps.push_back(overlap_json(o));
        }
        for (auto& c : entities(v, project->id)->contradictions(params.value("lang", x4::kEnglish)))
            problems.push_back({{"problem", "contradiction"}, {"kind", c.kind}, {"id", c.id}, {"name", c.name}, {"field", c.field}, {"label", c.label},
                                {"message", {{"text", c.message.text}, {"args", c.message.args}}}});
        const auto store = entities(v, project->id);
        const int lang = params.value("lang", x4::kEnglish);
        const auto scripts = script_store(missions(v, project->id));
        const auto breaking = [&](const std::string& kind, const std::string& id) {
            // (what is removed has no macro left to be named by)
            const auto all = x4::scripts_of(*scripts, *store, kind, id, true, lang);
            return static_cast<std::size_t>(std::count_if(all->begin(), all->end(), [](auto& u) { return u.breaks; }));
        };
        auto& order = fs.load_order();
        auto pos = std::find_if(order.begin(), order.end(), [&](auto& e) { return e.id == project->id; });
        return {{"loadPosition", pos - order.begin() + 1}, {"loadCount", order.size()}, {"applied", applied},
                {"errors", errors}, {"ownFiles", own}, {"files", files}, {"overlaps", overlaps}, {"problems", problems},
                {"findings", findings_json(x4::find_gaps(*store, lang, breaking))}, {"clashes", clashes_json(x4::cluster_clashes(*store, lang), fs)}};
    }
    if (method == "project.shapes") {
        // collision shapes of the mod: whether a build has to say for which X4 it is, and whether this game can read them
        const int game = std::atoi(fs.game_version().c_str());
        std::size_t count = 0, other = 0;
        if (project)
            for (auto& [path, vf] : fs.files()) {
                if (!path.ends_with(".jcs")) continue;
                auto look = [&](const x4::FileRef& f) {
                    if (f.owner != project->id || !f.size) return;
                    ++count;
                    const int layout = x4::jcs_layout(fs.read(f));
                    other += layout && (layout >= 900) != (game >= 900);
                };
                if (vf.base) look(*vf.base);
                for (auto& p : vf.patches) look(p);
            }
        return {{"count", count}, {"other", other}, {"game", game}, {"packed", project && x4::is_packed_extension(project->folder)}};
    }
    if (method == "project.convertShapes") {
        if (!project) throw x4::Error("no project is open");
        const auto n = x4::convert_shapes(project->folder, std::atoi(fs.game_version().c_str()));
        if (n) reload(false);
        return {{"written", n}};
    }
    if (method == "project.install") {
        // pack into X4Kit's own build folder, then copy into the extensions folder the user picked (install only
        // replaces a folder X4Kit put there: x4::install_extension)
        if (!project) throw x4::Error("no project is open");
        auto built = x4::pack_project(project->folder, data_folder() / "builds", std::atoi(fs.game_version().c_str()));
        auto written = x4::install_extension(built.folder, x4::utf8_path(params.value("to", "")));
        return {{"folder", utf8(x4::utf8_path(params.value("to", "")) / x4::utf8_path(project->dir))},
                {"files", written.size()}};
    }
    if (method == "project.pack") {
        if (!project) throw x4::Error("no project is open");
        const int target = params.value("version", std::atoi(fs.game_version().c_str()));
        if (params.contains("version") && target != 800 && target != 900) throw x4::Error("version is 800 or 900");
        if (params.value("zip", false)) {
            auto z = x4::zip_project(project->folder, x4::utf8_path(params.value("out", "")), target);
            return {{"file", utf8(z.file)}, {"files", z.files}, {"bytes", z.bytes}};
        }
        auto r = x4::pack_project(project->folder, x4::utf8_path(params.value("out", "")), target);
        return {{"folder", utf8(r.folder)}, {"ext", r.ext}, {"subst", r.subst}, {"loose", r.loose}};
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
