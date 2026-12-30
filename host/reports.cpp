#include "reports.h"

#include <algorithm>
#include <fstream>
#include <mutex>
#include <set>

#include "settings.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/map_edit.h"
#include "x4/project.h"

namespace x4host {

using nlohmann::json;

namespace {

const char* type_name(x4::ReportColumn::Type t) {
    switch (t) {
        case x4::ReportColumn::Type::Link: return "link";
        case x4::ReportColumn::Type::Number: return "number";
        case x4::ReportColumn::Type::Percent: return "percent";
        default: return "text";
    }
}

json report_json(const x4::Report& r) {
    json columns = json::array(), rows = json::array();
    for (auto& c : r.columns) {
        json j = {{"key", c.key}, {"label", c.label}, {"type", type_name(c.type)}};
        if (!c.unit.empty()) j["unit"] = c.unit;
        if (!c.help.empty()) j["help"] = c.help;
        if (c.compared) j["compared"] = true;
        columns.push_back(std::move(j));
    }
    for (auto& row : r.rows) {
        json cells = json::array();
        for (auto& c : row.cells) {
            json j = json::object();
            if (!c.text.empty()) j["text"] = c.text;
            if (c.number) j["number"] = *c.number;
            if (c.usual) j["usual"] = *c.usual;
            if (!c.kind.empty()) j["kind"] = c.kind, j["id"] = c.id;
            if (!c.labels.empty()) j["labels"] = c.labels;
            cells.push_back(std::move(j));
        }
        json j = {{"id", row.id}, {"cells", std::move(cells)}};
        if (row.mine) j["mine"] = true;
        if (!row.group.empty()) j["group"] = row.group;
        rows.push_back(std::move(j));
    }
    json galaxies = json::array();
    for (auto& g : r.galaxies) galaxies.push_back({{"macro", g.macro}, {"starts", g.starts}});
    return {{"id", r.id}, {"columns", columns}, {"rows", rows}, {"notes", r.notes}, {"galaxy", r.galaxy}, {"galaxies", galaxies}};
}

// --- versions: data folder/versions/<version>.txt

std::filesystem::path versions_folder() { return data_folder() / "versions"; }
bool is_version(const std::string& v) { return !v.empty() && v.size() <= 8 && v.find_first_not_of("0123456789") == v.npos; }

std::vector<std::string> kept_versions() {
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(versions_folder(), ec), end; !ec && it != end; it.increment(ec))
        if (const auto name = it->path().stem().string(); it->path().extension() == ".txt" && is_version(name)) out.push_back(name);
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return std::stoi(a) < std::stoi(b); });
    return out;
}

x4::Snapshot kept(const std::string& version) {
    if (!is_version(version)) throw x4::Error("not a version: " + version);
    std::ifstream in(versions_folder() / (version + ".txt"), std::ios::binary);
    if (!in) throw x4::Error("no values of version " + version + " are kept");
    return x4::read_snapshot(std::string(std::istreambuf_iterator<char>(in), {}));
}

// reads a game and keeps its values; a version that is there already stays as it was read first
std::string keep(const x4::GameFsOptions& options, const std::string& known) {
    static std::mutex one;  // (two at once would read the game twice)
    std::lock_guard lock(one);
    if (is_version(known) && std::filesystem::exists(versions_folder() / (known + ".txt"))) return known;
    const auto s = x4::snapshot_of_game(options);
    if (!is_version(s.version)) throw x4::Error("the game does not say its version");
    if (const auto file = versions_folder() / (s.version + ".txt"); !std::filesystem::exists(file)) x4::write_file(file, x4::write_snapshot(s));
    return s.version;
}

}  // namespace

json clashes_json(const std::vector<x4::ClusterClash>& clashes, const x4::GameFs& game) {
    auto side = [&](const x4::ClusterClash::Side& s) {
        std::string mod = s.owner;
        for (auto& e : game.load_order())
            if (e.id == s.owner && !e.name.empty()) mod = e.name;
        return json{{"connection", s.connection}, {"macro", s.macro}, {"name", s.name}, {"owner", s.owner}, {"mod", mod}, {"nth", s.nth}, {"removable", s.removable}};
    };
    json out = json::array();
    for (auto& c : clashes) out.push_back({{"a", side(c.a)}, {"b", side(c.b)}, {"same", c.same_macro}});
    return out;
}

json findings_json(const std::vector<x4::Finding>& findings) {
    json out = json::array();
    for (auto& f : findings)
        out.push_back({{"serious", f.serious}, {"kind", f.kind}, {"id", f.id}, {"name", f.name}, {"label", f.label}, {"uses", f.uses}, {"message", {{"text", f.message.text}, {"args", f.message.args}}}});
    return out;
}

json handle_report(const ReportContext& c, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    auto text = [&](const char* key) { return params.value(key, std::string()); };
    if (method == "report.list") return x4::report_ids();
    if (method == "report.get") return report_json(x4::make_report(c.store, text("id"), lang, text("galaxy")));
    if (method == "report.clashes") return clashes_json(x4::cluster_clashes(c.store, lang), c.store.game());
    if (method == "report.takeOut") {
        if (!c.project) throw x4::Error("no project is open");
        const auto connection = text("connection");
        const int nth = params.value("nth", 0);
        // only one of a pair that is there now, and never the game's
        std::string owner;
        for (auto& clash : x4::cluster_clashes(c.store, lang))
            for (auto* s : {&clash.a, &clash.b})
                if (s->connection == connection && s->nth == nth && s->removable) owner = s->owner;
        if (owner.empty()) throw x4::Error(connection + " is no cluster of a mod that lies on another");
        const auto edit = x4::take_out_cluster(c.store, connection, nth);
        // (first the order: a patch before the other mod's would find nothing)
        if (owner != c.project->id) x4::load_after(c.project->folder, owner);
        for (auto& other : edit.after)
            if (other != c.project->id) x4::load_after(c.project->folder, other);
        return c.write(edit.files);
    }
    if (method == "report.versions") {
        const auto now = c.store.game().game_version();
        if (params.value("remember", false)) keep(c.options, now);
        json known = kept_versions();
        return {{"now", now}, {"known", known}};
    }
    if (method == "report.addVersion") {
        auto o = c.options;
        o.game = x4::utf8_path(text("folder"));
        return {{"version", keep(o, "")}};
    }
    if (method == "report.compare") {
        const auto before = kept(text("before")), after = kept(text("after"));
        const auto changes = x4::compare_versions(before, after, c.project ? c.store.project_changes(lang) : std::vector<x4::ProjectChange>());
        // names as this game has them, in the language that is read
        std::map<std::string, std::map<std::string, std::string>> names;
        json out = json::array();
        for (auto& v : changes) {
            auto [of, fresh] = names.try_emplace(v.kind);
            if (fresh)
                if (auto kind = x4::find_entity_kind(v.kind)) try {
                    for (auto& e : c.store.list(*kind, lang)) of->second.emplace(e.id, e.name);
                } catch (const x4::Error&) {  // (then the names the snapshot has)
                }
            const auto name = of->second.find(v.id);
            json j = {{"kind", v.kind}, {"id", v.id}, {"name", name == of->second.end() ? v.name : name->second}, {"action", v.action}};
            if (name != of->second.end()) j["here"] = true;
            if (!v.field.empty()) j["label"] = v.label, j["before"] = v.before, j["after"] = v.after;
            if (v.mine) j["mine"] = true;
            if (v.same_field) j["sameField"] = true;
            out.push_back(std::move(j));
        }
        return out;
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
