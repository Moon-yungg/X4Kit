#include "gametest.h"

#include <chrono>
#include <fstream>
#include <map>

#include "json_text.h"
#include "settings.h"
#include "x4/edited.h"
#include "x4/files.h"
#include "x4/gametest.h"
#include "x4/message.h"
#include "x4/project.h"
#include "x4/text.h"

namespace x4host {

using nlohmann::json;

namespace {

std::filesystem::path g_bench;
bool g_off = false;
constexpr std::size_t kLogLimit = 96u << 20;

std::string utf8(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}
long long now() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
// seconds since 1970; 0: no such file
long long written(const std::filesystem::path& p) {
    std::error_code ec;
    const auto t = std::filesystem::last_write_time(p, ec);
    if (ec) return 0;
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::clock_cast<std::chrono::system_clock>(t).time_since_epoch()).count();
}
std::string read(const std::filesystem::path& p, bool& cut) {
    std::ifstream in(p, std::ios::binary);
    std::error_code ec;
    const auto size = std::filesystem::file_size(p, ec);
    if (!in || ec) return {};
    cut = size > kLogLimit;
    std::string s(static_cast<std::size_t>(std::min<std::uintmax_t>(size, kLogLimit)), '\0');
    in.read(s.data(), static_cast<std::streamsize>(s.size()));
    s.resize(static_cast<std::size_t>(in.gcount()));
    return s;
}

std::filesystem::path runs_file() { return data_folder() / "gametest.json"; }
// when the mod was last started for a test, by its project folder; 0: never
long long last_run(const std::filesystem::path& project) {
    std::ifstream in(runs_file(), std::ios::binary);
    const auto all = json::parse(in, nullptr, false);
    if (!all.is_object()) return 0;
    const auto it = all.find(utf8(project));
    return it != all.end() && it->is_number_integer() ? it->get<long long>() : 0;
}
void keep_run(const std::filesystem::path& project, long long when) {
    std::ifstream in(runs_file(), std::ios::binary);
    auto all = json::parse(in, nullptr, false);
    in.close();
    if (!all.is_object() || all.size() > 200) all = json::object();
    all[utf8(project)] = when;
    x4::write_file(runs_file(), dump_json(all));
}

struct Place {
    std::filesystem::path extensions, user, installed;
    bool in_place = false;  // the project is worked on right where the game loads it
};
Place place_of(const GameTestContext& ctx) {
    Place p;
    p.extensions = g_bench.empty() ? ctx.game->game_folder() / "extensions" : g_bench / "extensions";
    p.user = g_bench.empty() ? ctx.user : g_bench / "user";
    p.installed = p.extensions / x4::utf8_path(ctx.project->dir);
    std::error_code ec;
    p.in_place = std::filesystem::equivalent(p.extensions, ctx.project->folder.parent_path(), ec) && !ec;
    if (p.in_place) p.installed = ctx.project->folder;
    return p;
}

}  // namespace

void set_test_bench(std::filesystem::path folder) { g_bench = std::move(folder); }
void keep_game_off() { g_off = true; }

json handle_game_test(const GameTestContext& ctx, const std::string& method, const json& params) {
    if (!ctx.project) throw x4::Error("no project is open");
    const auto& project = *ctx.project;
    const auto place = place_of(ctx);
    const auto started = last_run(project.folder);
    const bool running = g_bench.empty() && !g_off && x4::game_running();

    if (method == "test.status") {
        const auto player = x4::read_user_extension_state(place.user);
        const auto choice = player.find(project.id);
        std::error_code ec;
        return {{"running", running}, {"to", utf8(std::filesystem::path(place.extensions).make_preferred())}, {"inPlace", place.in_place}, {"started", started ? json(started) : json(nullptr)},
                {"installed", std::filesystem::exists(place.installed / "content.xml", ec)}, {"off", choice != player.end() && !choice->second}};
    }
    if (method == "test.start") {
        if (running) throw x4::MessageError({x4::L("X4 is running. Quit it first: it reads a mod only when it starts."), {}});
        if (g_off && g_bench.empty()) throw x4::Error("an automated X4Kit does not start the game (--test-bench)");
        const auto start = g_bench.empty() ? std::optional(x4::game_start(ctx.game->game_folder(), ctx.steam)) : std::nullopt;  // (nothing is copied when it cannot start)
        std::size_t files = 0;
        const int version = std::atoi(ctx.game->game_version().c_str());
        if (place.in_place) {
            if (!x4::is_packed_extension(project.folder)) x4::convert_shapes(project.folder, version);  // (the wrong ones crash the game)
        } else {
            const auto built = x4::pack_project(project.folder, data_folder() / "builds", version);
            std::filesystem::create_directories(place.extensions);
            files = x4::install_extension(built.folder, place.extensions).size();
        }
        keep_run(project.folder, now());
        if (start) x4::start_game(*start);
        return {{"files", files}, {"to", utf8(place.installed)}, {"steam", start && start->steam}};
    }
    if (method == "test.result") {
        // since the test, or since the mod was put there when the player started the game by hand
        const auto since = started ? started : written(place.installed / "content.xml");
        json out = {{"since", since ? json(since) : json(nullptr)}, {"running", running}, {"source", ""}, {"findings", json::array()}};
        if (!since) return out;
        x4::GameLog log;
        bool cut = false;
        for (auto name : {x4::kTestLog, "debuglog.txt"})
            if (const auto file = place.user / name; written(file) >= since) {
                log = x4::parse_game_log(read(file, cut));
                out["source"] = "log", out["file"] = utf8(file), out["written"] = written(file);
                break;
            }
        // no log (the game was started without one): its own list, which it writes when it ends
        if (out["source"] == "")
            if (const auto file = place.user / "uidata.xml"; written(file) >= since) {
                log = x4::parse_ui_log(read(file, cut), since);
                out["source"] = "list", out["file"] = utf8(file), out["written"] = written(file);
            }
        out["cut"] = cut;
        if (out["source"] == "") return out;

        auto traces = x4::mod_traces(project.folder, project.dir);
        std::map<std::string, json> things;  // id in lower case -> what the page links to
        for (auto& c : ctx.changes(params.value("lang", x4::kEnglish))) {
            const auto id = c.value("id", std::string());
            if (id.empty() || !c.contains("kind")) continue;
            auto low = x4::normalize_path(id);
            const json thing = {{"kind", c.value("kind", std::string())}, {"id", id}, {"name", c.value("name", id)}};
            for (auto& name : {low, low + "_macro"}) things.emplace(name, thing), traces.ids.insert(name);
        }
        std::size_t others = 0;
        // a file new to the game goes by its place under extensions/ in the editor
        const auto place_in_game = [&](const std::string& path) { return path.empty() || ctx.game->find(path) ? path : "extensions/" + x4::normalize_path(project.dir) + "/" + path; };
        for (auto& f : x4::log_findings(log, traces)) {
            if (!f.mine && ++others > 200) continue;
            json about = json::array();
            for (auto& id : f.ids)
                if (const auto& thing = things.at(id); std::find(about.begin(), about.end(), thing) == about.end()) about.push_back(thing);
            out["findings"].push_back({{"kind", x4::to_string(f.kind)}, {"mine", f.mine}, {"owner", f.owner}, {"text", f.text}, {"count", f.count}, {"path", f.mine ? place_in_game(f.path) : f.path},
                                       {"selector", f.selector}, {"script", f.script}, {"cue", f.cue}, {"scriptPath", place_in_game(f.script_path)}, {"line", f.script_line},
                                       {"model", f.model}, {"modelThere", f.model_there}, {"about", about}});
        }
        return out;
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
