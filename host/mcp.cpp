#include "mcp.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <set>
#include <thread>

#include "json_text.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/text.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr std::size_t kMaxAnswer = 80'000;  // characters: what a client's context holds without choking
constexpr std::size_t kMaxString = 4'000;   // a longer text without a space is data (base64), not to be read

constexpr const char* kInstructions =
    "X4Kit makes mods for the game X4: Foundations. The game's files are never changed: every edit goes into the open mod as a small XML patch, or as files of its own.\n"
    "Start with x4_status. It says whether you work in the X4Kit window the user has open (they see each change) or alone, and which mod is open; mod_open or mod_new opens one. Without an open mod everything can be read and nothing written.\n"
    "Think in entities, not XML: entity_kinds (what there is, and its fields) -> entity_list or find -> entity_get -> entity_save. Something new is a duplicate of something similar (entity_duplicate), then changed. Missions: mission_blocks -> mission_create. Own 3D models: model_templates -> model_fit -> model_import.\n"
    "Ids are the game's own (energycells, ship_arg_s_fighter_01_a); look them up, do not guess them. Values are plain strings; a list is always saved whole.\n"
    "Logic of one's own (react to an event, do something regularly) is a script: script_elements for what there is, script_create, then script_write.\n"
    "Only if no entity covers it: file_read and file_write on the merged XML. x4_methods lists every further request (map, NPCs, animations, voices, interface, sounds) for x4_query and x4_call.\n"
    "After changes run mod_check. X4Kit cannot tell how a change plays: say that it needs a test in the game. Never use project.install unless the user asked for it.";

json text(const char* what) { return {{"type", "string"}, {"description", what}}; }
json number(const char* what) { return {{"type", "integer"}, {"description", what}}; }
json flag(const char* what) { return {{"type", "boolean"}, {"description", what}}; }
json object(const char* what) { return {{"type", "object"}, {"description", what}}; }
json list(const char* what, json items) { return {{"type", "array"}, {"description", what}, {"items", std::move(items)}}; }

enum class Does { Read, Write, Destroy };

struct Tool {
    const char* name;
    const char* title;
    const char* what;
    json fields;
    std::vector<std::string> needed;
    Does does = Does::Read;
};

const std::vector<Tool>& tools() {
    static const json lang = number("language of names and texts: 44 English (default), 49 German, 33 French, 7 Russian ...");
    static const json find = text("only rows holding this text");
    static const json from = number("first row to give, counted from 0"), limit = number("rows to give (default 100)");
    static const json kind = text("a kind's id from entity_kinds, e.g. ware, ship, job, faction"), id = text("the entity's id");
    static const json model_kind = {{"type", "string"}, {"enum", {"ship", "module", "weapon", "cockpit", "pad", "gatemodel"}}, {"description", "ship (default), module (station module, also docks and shipyards), weapon (also turrets) or cockpit (a large ship's bridge, a small ship's cockpit, a room of a station) or pad (a landing pad for ships) or gatemodel (the look of a jump gate or accelerator, or a sign, entrance or exit of highways, by its template; map.setLooks says where it stands)"}};
    static const json changes = object("field: value. A value is a string, number or boolean; null empties it; a list is an array of {column: value} and replaces the whole list (the game's places in a ship's mounts and pads stay unless their row says gone: \"1\"). Names and descriptions are plain words in `lang`");
    static const json options = object("{id, like (ware of the template), name, description, forward: \"+z\", up: \"+y\", fit: true, scale: 1, points?: {name: [x,y,z]}, pieces?: {object: part}, clips?: {animation of the file: {when, reverse?}} and poses?: {object: {when, turn: [x,y,z degrees], shift: [x,y,z metres], seconds}} (a ship's own moving parts; when: landing | always | travel | boost | script), bullet?, factions?, shell?: {template part: keep | solid | drop}, cockpit?: true (a small ship keeps the template's seat and cockpit), ships?: [macros that get a small ship's cockpit], bare?: true (a landing pad: without the game's platform, ships stand on the model; points con_dockpos_pivot, con_todock, con_launchpos), invisible?: true (a pad without a model, for an opening of the hull; path stays empty), size?: \"s\" | \"m\" (of such a pad: which ships land)}");
    static const std::vector<Tool> all = {
        {"x4_status", "Status", "Whether the game is read, its version, the extensions, the open mod, and whether you work in the user's X4Kit window or alone", {}, {}},
        {"x4_connect", "Connect", "Works in the X4Kit window the user has open (editor) or without it (alone). The first call of any tool picks the window if there is one",
         {{"to", {{"type", "string"}, {"enum", {"editor", "alone"}}}}}, {}, Does::Write},
        {"mod_open", "Open a mod", "Opens a mod's folder (with content.xml); in the X4Kit window it takes the place of the mod open there", {{"folder", text("the mod's folder")}}, {"folder"}, Does::Write},
        {"mod_new", "New mod", "Makes a mod in a new or empty folder and opens it", {{"folder", text("the folder to make")}, {"id", text("lower-case id, a-z 0-9 _")}, {"name", text("what players read")}, {"author", text("")}}, {"folder", "id", "name"}, Does::Write},
        {"mod_close", "Close the mod", "Closes the open mod; nothing is lost, every change is already in its folder", {}, {}, Does::Write},
        {"mod_changes", "What the mod changes", "Everything the open mod changes, in plain words", {{"lang", lang}, {"find", find}, {"from", from}, {"limit", limit}}, {}},
        {"mod_check", "Check the mod", "Applies the mod's patches to the game: errors, problems, overlaps with other mods", {}, {}},
        {"mod_pack", "Build the mod", "Builds the mod as the game loads it (catalogs) into a folder; not into the game", {{"out", text("the folder the build goes into")}, {"zip", flag("as one ZIP file to hand on or upload, instead of a folder")}, {"version", number("800 or 900: the X4 the build is for (default: the installed one). Only for a mod with models of its own, whose collision shapes differ")}}, {"out"}, Does::Write},

        {"find", "Find anything", "Entities of every kind and missions whose name or id holds the text", {{"text", text("e.g. \"Hull Parts\" or hullparts")}, {"lang", lang}}, {"text"}},
        {"entity_kinds", "Kinds of entities", "Without `kind`: every kind there is. With it: that kind's fields, their types, units and choices", {{"kind", kind}}, {}},
        {"entity_list", "List entities", "The entities of a kind: id, name, group; modified or added by the mod", {{"kind", kind}, {"find", find}, {"mine", flag("only what the mod changes or adds")}, {"from", from}, {"limit", limit}, {"lang", lang}}, {"kind"}},
        {"entity_get", "Read an entity", "One entity's values; `game` holds the game's own where the mod differs", {{"kind", kind}, {"id", id}, {"lang", lang}}, {"kind", "id"}},
        {"entity_table", "Compare entities", "Chosen fields of all entities of a kind, to compare or balance them", {{"kind", kind}, {"fields", list("field ids from entity_kinds", {{"type", "string"}})}, {"find", find}, {"sort", text("a field to sort by; -field for largest first")}, {"from", from}, {"limit", limit}, {"lang", lang}}, {"kind", "fields"}},
        {"entity_save", "Change an entity", "Changes values of an entity in the open mod. With `preview` only shows the patch", {{"kind", kind}, {"id", id}, {"changes", changes}, {"preview", flag("show, do not write")}, {"lang", lang}}, {"kind", "id", "changes"}, Does::Write},
        {"entity_save_many", "Change many entities", "Changes several entities in one go, all or none: much faster than one by one", {{"items", list("{kind, id, changes}", {{"type", "object"}, {"properties", {{"kind", kind}, {"id", id}, {"changes", changes}}}, {"required", {"kind", "id", "changes"}}})}, {"lang", lang}}, {"items"}, Does::Write},
        {"entity_duplicate", "New entity", "Makes a new entity from one there is (a new ship, ware, job, faction ...)", {{"kind", kind}, {"id", text("the one to start from")}, {"new_id", text("the new one's id")}, {"name", text("its name")}, {"lang", lang}}, {"kind", "id", "new_id", "name"}, Does::Write},
        {"entity_remove", "Remove an entity", "Takes an entity out: one of the mod's own is deleted, one of the game's is removed from the game while the mod is on. Ask entity.uses first: what names it can break", {{"kind", kind}, {"id", id}}, {"kind", "id"}, Does::Destroy},
        {"entity_revert", "Undo changes", "Gives an entity, or one field, the game's own values back", {{"kind", kind}, {"id", id}, {"field", text("only this field")}}, {"kind", "id"}, Does::Destroy},

        {"mission_list", "List missions", "The game's and the mod's missions", {{"find", find}, {"mine", flag("only what the mod changes or adds")}, {"from", from}, {"limit", limit}, {"lang", lang}}, {}},
        {"mission_get", "Read a mission", "A mission as steps with their texts, conditions, rewards and values", {{"id", text("from mission_list")}, {"lang", lang}}, {"id"}},
        {"mission_blocks", "Mission building blocks", "What missions are built from: `mission` is what a new one itself needs, a block with where = step is a step of mission_create, one with where = actions happens inside a step (mission_save adds it)", {}, {}},
        {"mission_create", "New mission", "Builds a mission from building blocks into the open mod", {{"file", text("the script's name, a-z 0-9 _")}, {"values", object("the mission's own fields (mission_blocks, `mission`): {field: value}")}, {"steps", list("{block, values: {field: value}} in order; blocks with where = step", {{"type", "object"}})}, {"lang", lang}}, {"file", "values", "steps"}, Does::Write},
        {"mission_save", "Change a mission", "Changes values of a mission by their `key` from mission_get", {{"id", text("from mission_list")}, {"changes", object("{key: value}")}, {"preview", flag("show, do not write")}, {"lang", lang}}, {"id", "changes"}, Does::Write},

        {"script_list", "List scripts", "The scripts of the game and the mod (Mission Director, and AI scripts: how ships and people carry out orders)", {{"find", find}, {"mine", flag("only the mod's own and changed ones")}, {"from", from}, {"limit", limit}, {"lang", lang}}, {}},
        {"script_read", "Read a script", "A script as the game sees it, with line numbers", {{"id", text("from script_list")}, {"find", text("only lines around this text")}, {"line", number("first line, counted from 1")}, {"lines", number("how many (default 400)")}}, {"id"}},
        {"script_elements", "What a script can hold", "The events, conditions and actions the game's schema allows inside an element, with their help; or the attributes of one", {{"path", list("the elements from the outside in, e.g. [\"mdscript\",\"cues\",\"cue\",\"actions\"]", {{"type", "string"}})}, {"find", text("only children holding this text")}, {"ai", flag("AI scripts instead of the Mission Director")}}, {"path"}},
        {"script_create", "New script", "A new script in the mod: of the Mission Director, or an AI script (an order for ships, or a part others call)", {{"file", text("its name, a-z 0-9 _")}, {"start", {{"type", "string"}, {"enum", {"empty", "start", "event", "repeat", "count", "order", "aiscript"}}, {"description", "empty, when the game starts, on an event, again and again, or a value that changes regularly; order: a new order for ships, aiscript: an AI script for run_script"}}}, {"event", text("with start = event: the event's element, e.g. event_player_research_unlocked")}, {"title", text("with start = order: its name for the player")}}, {"file", "start"}, Does::Write},
        {"script_write", "Change a script", "Replaces a passage of a script, or the whole text. Checked against the game's schema first: with new problems nothing is written and they are named", {{"id", text("from script_list")}, {"old", text("the passage, exactly as in the script; must occur once")}, {"new", text("what takes its place")}, {"text", text("the whole script instead of old and new")}, {"force", flag("write in spite of problems; broken XML is never written")}, {"preview", flag("show the patch and the problems, do not write")}}, {"id"}, Does::Write},
        {"used_in_scripts", "Used in scripts", "Which scripts name an entity (a ware, ship, faction, sector ...)", {{"kind", kind}, {"id", id}, {"lang", lang}}, {"kind", "id"}},

        {"model_templates", "Templates for own models", "The ships, station modules or weapons an own 3D model can be built like", {{"kind", model_kind}, {"find", find}, {"from", from}, {"limit", limit}, {"lang", lang}}, {}},
        {"model_fit", "Try a model on", "How an own model (.glb, .gltf, .fbx, .obj, or of X4: .xmf, the component's .xml) fits a template: points, checks, notes. Writes nothing", {{"kind", model_kind}, {"file", text("the model's file")}, {"options", options}}, {"file", "options"}},
        {"model_import", "Import a model", "An own 3D model into the open mod as a new ship, station module or weapon", {{"kind", model_kind}, {"file", text("the model's file")}, {"options", options}, {"again", flag("replace the import with the same id")}, {"lang", lang}}, {"file", "options"}, Does::Write},

        {"text_search", "Search the game's texts", "Texts of the game holding the words, with their {page,id}", {{"text", text("words, or a {page,id}")}, {"lang", lang}, {"limit", limit}}, {"text"}},
        {"file_search", "Search game files", "Paths of the game's files holding the text", {{"text", text("e.g. libraries/ or _macro.xml")}, {"limit", limit}}, {"text"}},
        {"file_read", "Read a game file", "An XML file as the game sees it, with every extension and the open mod applied", {{"path", text("e.g. libraries/wares.xml")}, {"find", text("only lines around this text")}, {"line", number("first line, counted from 1")}, {"lines", number("how many (default 400)")}, {"base", flag("the file without any extension")}}, {"path"}},
        {"file_write", "Change a game file", "For what no entity covers: replaces a passage of the merged file; X4Kit writes only the difference into the mod. `old` must occur exactly once. A file the game does not have is made in the mod from `text` alone (.xml, .lua, .txt, .md; never over one that is there)", {{"path", text("the file's path")}, {"old", text("the passage as file_read shows it")}, {"new", text("what takes its place")}, {"text", text("the whole file instead of old and new")}, {"preview", flag("show the patch, do not write")}}, {"path"}, Does::Write},
        {"game_picture", "See a picture", "A picture of the game (an entity's `icon`) to look at", {{"name", text("the picture's name")}}, {"name"}},

        {"x4_methods", "All requests", "Every request behind X4Kit's pages, with its parameters: map, NPCs, animations, voices, interface colours and menus, sounds ...", {{"find", text("e.g. map or character")}}, {}},
        {"x4_query", "Ask", "Runs a reading request from x4_methods", {{"method", text("e.g. map.get")}, {"params", object("its parameters")}, {"part", text("only this member of the answer, e.g. clusters of map.get; find, from and limit work on a list")}, {"find", find}, {"from", from}, {"limit", limit}}, {"method"}},
        {"x4_call", "Change", "Runs any request from x4_methods, also those that write into the mod; or saves an answer as a file", {{"method", text("e.g. map.addSector")}, {"params", object("its parameters")}, {"part", text("only this member of the answer")}, {"save_to", text("write the whole answer into this new .json file instead")}}, {"method"}, Does::Destroy},

        {"editor_open", "Show in X4Kit", "Opens a page in the user's X4Kit window, so that they see it", {{"kind", kind}, {"id", id}, {"page", text("instead of kind and id: mission:<id>, file:<path>, map, check, uicolours, script:<id>, table:<kind>, or area:<economy, ships, stations, jobs, factions, characters, missions, scripts, universe, gamestarts, basics, interface, mod, files>")}}, {}},
        {"editor_look", "Look at X4Kit", "A picture of the user's X4Kit window, and which pages are open or unsaved", {}, {}},
    };
    return all;
}

std::string dump(const json& j) { return dump_json(j); }

// base64 and the like, which nobody reads: left out, with its size
void leave_out_data(json& j) {
    if (j.is_string()) {
        const auto& s = j.get_ref<const std::string&>();
        if (s.size() > kMaxString && s.find(' ') == s.npos) j = "(" + std::to_string(s.size()) + " characters of data left out; x4_call with save_to writes them into a file)";
    } else if (j.is_structured()) {
        for (auto& v : j) leave_out_data(v);
    }
}

std::string filled(std::string text, const json& args) {
    for (std::size_t i = args.size(); i-- > 0;)  // (%10 before %1)
        if (const auto at = text.find("%" + std::to_string(i + 1)); at != text.npos)
            text.replace(at, std::to_string(i + 1).size() + 1, args[i].is_string() ? args[i].get<std::string>() : dump(args[i]));
    return text;
}

// {text: "... %1", args: [...]}, which the page says in its language, as the sentence itself
void fill_messages(json& j) {
    if (!j.is_structured()) return;
    const bool about = j.is_object() && j.contains("about") && j["about"].is_string();
    if (j.is_object() && j.size() == (about ? 3 : 2) && j.contains("text") && j["text"].is_string() && j.contains("args") && j["args"].is_array()) {
        j = (about ? j["about"].get<std::string>() + ": " : std::string()) + filled(j["text"], j["args"]);
        return;
    }
    for (auto& v : j) fill_messages(v);
}

// rows holding `find`, then a part of them
json part(const json& rows, const json& args, std::size_t usual = 100) {
    const auto wanted = x4::folded(args.value("find", std::string()));
    const auto from = static_cast<std::size_t>(std::max(0, args.value("from", 0)));
    const auto limit = static_cast<std::size_t>(std::clamp(args.value("limit", static_cast<int>(usual)), 1, 2000));
    json out = json::array();
    std::size_t all = 0, size = 0;
    for (auto& r : rows) {
        const auto text = dump(r);
        if (!wanted.empty() && x4::folded(text).find(wanted) == std::string::npos) continue;
        // as many as fit whole: `next` goes on with the first left out (one alone that is too long is cut as text)
        if (all++ < from || out.size() >= limit || (size += text.size() + 1) > kMaxAnswer - 1000 && !out.empty()) continue;
        out.push_back(r);
    }
    json j = {{"total", all}, {"rows", std::move(out)}};
    if (from) j["from"] = from;
    if (from + j["rows"].size() < all) j["next"] = from + j["rows"].size();
    return j;
}

json plain_values(const json& values) {
    json out = json::object(), empty = json::array();
    for (auto& [k, v] : values.items()) {
        if (v.value("present", true)) out[k] = plain_value(v);
        else empty.push_back(k);
    }
    if (!empty.empty()) out["(not set)"] = empty;
    return out;
}

json entity_values(const json& plain) {
    if (!plain.is_object()) throw x4::Error("changes must be an object {field: value}");
    json out = json::object();
    for (auto& [k, v] : plain.items()) out[k] = entity_value(v);
    return out;
}

// a field as entity_kinds shows it: only what says something
json plain_field(const json& f) {
    json out = json::object();
    for (auto& [k, v] : f.items()) {
        if (v.is_null() || v == "" || v == false || (v.is_array() && v.empty()) || k == "path" || k == "part") continue;
        if (k == "columns") {
            for (auto& c : v) out["columns"].push_back(plain_field(c));
        } else if (k != "bar") {
            out[k] = v;
        }
    }
    if (out.contains("percent")) out["percent"] = "1 is 100 %: 0.125 for 12.5 %";  // (values go through as the file has them)
    return out;
}

const McpMethod& known_method(const std::string& name) {
    for (auto& m : mcp_methods())
        if (m.name == name) return m;
    throw x4::Error("no request " + name + " (x4_methods lists them)");
}

json answer_text(std::string s) {
    if (s.size() > kMaxAnswer) {
        auto cut = kMaxAnswer;
        while (cut && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // (not inside a character)
        s = s.substr(0, cut) + "\n... cut here: " + std::to_string(s.size()) + " characters in all. Ask for less: find, from, limit, fewer fields.";
    }
    return {{"content", {{{"type", "text"}, {"text", std::move(s)}}}}};
}

// a text with line numbers: around `find`, or from `line` on
json numbered_lines(const std::string& whole, const json& args) {
    std::vector<std::string_view> lines;
    for (std::size_t at = 0; at < whole.size();) {
        auto end = whole.find('\n', at);
        if (end == whole.npos) end = whole.size();
        lines.push_back(std::string_view(whole).substr(at, end - at));
        at = end + 1;
    }
    std::string out;
    if (const auto wanted = x4::folded(args.value("find", std::string())); !wanted.empty()) {
        std::size_t hits = 0, shown = 0;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (x4::folded(std::string(lines[i])).find(wanted) == std::string::npos || ++hits > 40) continue;
            const std::size_t a = std::max(shown, i >= 3 ? i - 3 : 0), b = std::min(lines.size(), i + 12);
            if (a > shown && !out.empty()) out += "...\n";
            for (std::size_t k = a; k < b; ++k) out += std::to_string(k + 1) + "\t" + std::string(lines[k]) + "\n";
            shown = std::max(shown, b);
        }
        return answer_text(std::to_string(hits) + " lines hold it" + (hits > 40 ? ", the first 40:\n" : ":\n") + out);
    }
    const auto a = static_cast<std::size_t>(std::max(1, args.value("line", 1))) - 1;
    const auto b = std::min(lines.size(), a + static_cast<std::size_t>(std::clamp(args.value("lines", 400), 1, 5000)));
    out = std::to_string(lines.size()) + " lines in all\n";
    for (std::size_t k = a; k < b; ++k) out += std::to_string(k + 1) + "\t" + std::string(lines[k]) + "\n";
    return answer_text(out);
}

// `text`, or what `read` gives with the passage `old` (there once) as `new`
std::string edited_text(const json& args, const std::function<std::string()>& read) {
    const bool passage = args.contains("old") || args.contains("new");
    if (args.contains("text") == passage) throw x4::Error("give text, or old and new");
    if (!passage) return args.at("text").get<std::string>();
    const auto old = args.value("old", std::string());
    if (old.empty() || !args.contains("new")) throw x4::Error("give both old and new");
    auto whole = read();
    const auto at = whole.find(old);
    if (at == whole.npos) throw x4::Error("the file does not hold this passage; read it again");
    if (whole.find(old, at + 1) != whole.npos) throw x4::Error("the passage occurs more than once: take more of what stands around it");
    return whole.replace(at, old.size(), args.at("new").get<std::string>());
}

json rpc_error(const json& id, int code, const std::string& message) { return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}}; }

}  // namespace

json plain_value(const json& v) {
    if (auto rows = v.find("rows"); rows != v.end()) {
        json out = json::array();
        for (auto& row : *rows) {
            json r = json::object();
            for (auto& [k, c] : row.items())
                if (c.value("present", true)) r[k] = plain_value(c);
            out.push_back(std::move(r));
        }
        return out;
    }
    const auto shown = v.value("display", std::string());
    if (shown.empty() || shown == v.value("text", std::string())) return v.value("text", std::string());
    return {{"text", v.at("text")}, {"display", shown}};
}

json entity_value(const json& v, int depth) {
    if (depth > 4) throw x4::Error("a value is nested too deeply");
    if (v.is_null()) return {{"text", ""}};
    if (v.is_string()) return {{"text", v}};
    if (v.is_boolean()) return {{"text", v.get<bool>() ? "true" : "false"}};
    if (v.is_number()) return {{"text", v.dump()}};
    if (v.is_object() && (v.contains("text") || v.contains("rows"))) return v.contains("rows") ? entity_value(v.at("rows"), depth) : v;
    if (!v.is_array()) throw x4::Error("a value is a string, a number, true or false, null, or a list of rows");
    json rows = json::array();
    for (auto& row : v) {
        if (!row.is_object()) throw x4::Error("a list's rows are objects {column: value}");
        json r = json::object();
        for (auto& [k, c] : row.items()) r[k] = entity_value(c, depth + 1);
        rows.push_back(std::move(r));
    }
    return {{"rows", std::move(rows)}};
}

json mcp_tools() {
    json out = json::array();
    for (auto& t : tools()) {
        json schema = {{"type", "object"}, {"properties", t.fields.is_null() ? json::object() : t.fields}, {"additionalProperties", false}};
        if (!t.needed.empty()) schema["required"] = t.needed;
        json notes = {{"title", t.title}, {"readOnlyHint", t.does == Does::Read}, {"openWorldHint", false}};
        if (t.does != Does::Read) notes["destructiveHint"] = t.does == Does::Destroy;
        out.push_back({{"name", t.name}, {"title", t.title}, {"description", t.what}, {"inputSchema", schema}, {"annotations", notes}});
    }
    return out;
}

McpLink& McpServer::link() {
    if (!link_) link_ = connect_("");
    return *link_;
}

json McpServer::call_tool(const std::string& name, const json& args) {
    auto tool = std::find_if(tools().begin(), tools().end(), [&](auto& t) { return name == t.name; });
    if (tool == tools().end()) throw x4::Error("no tool " + name);
    for (auto& [k, v] : args.items())
        if (!tool->fields.contains(k)) throw x4::Error(name + " has no argument " + k);
    for (auto& k : tool->needed)
        if (!args.contains(k)) throw x4::Error(name + " needs " + k);
    const int lang = args.value("lang", 44);
    auto str = [&](const char* k) { return args.value(k, std::string()); };
    auto ask = [&](const std::string& method, json params = json::object()) {
        if (!params.contains("lang")) params["lang"] = lang;
        auto r = link().call(method, params);
        fill_messages(r);
        if (r.is_object() && r.size() == 1 && r.contains("error") && r["error"].is_string()) throw x4::Error(r["error"].get<std::string>());
        return r;
    };
    auto say = [](const json& j) { return answer_text(dump(j)); };
    auto rows = [&](json all) {  // without the pictures' names of rows nobody asked for
        return say(part(all, args));
    };
    auto status = [&] {
        json state;
        for (int i = 0; i < 240; ++i) {  // the game is read when the server starts: a few seconds
            state = ask("game.state");
            if (state.value("state", std::string()) != "loading") break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        json out = {{"working", link().in_editor() ? "in the X4Kit window the user has open" : "alone, without the X4Kit window"}};
        for (auto k : {"state", "error", "folder", "version", "project", "warnings"})
            if (state.contains(k) && state[k] != "" && !(state[k].is_array() && state[k].empty())) out[k] = state[k];
        out["mod"] = out.contains("project") ? out["project"] : json();
        out.erase("project");
        for (auto& e : state.value("extensions", json::array())) out["extensions"].push_back(e.value("id", std::string()));
        return out;
    };
    // after a write: what was written, so that the answer is not a bare "ok"
    auto written = [&](const json& files) { return say({{"written", files}}); };

    if (name == "x4_status") return say(status());
    if (name == "x4_connect") {
        auto next = connect_(str("to"));
        link_ = std::move(next);
        return say(status());
    }
    // another mod in the user's window while they have unsaved changes would throw those away
    const auto method = str("method");
    if (name == "mod_open" || name == "mod_new" || name == "mod_close" || (name == "x4_call" && method.starts_with("project.") && known_method(method).writes))
        if (link().in_editor() && method != "project.author")
            if (const auto unsaved = ask("editor.state").value("unsaved", json::array()); !unsaved.empty())
                throw x4::Error("The user has changes in X4Kit that are not saved: " + dump(unsaved) + ". Ask them to save or discard them first.");
    if (name == "mod_open") {
        ask("project.open", {{"path", str("folder")}});
        return say(status());
    }
    if (name == "mod_new") {
        ask("project.new", {{"path", str("folder")}, {"id", str("id")}, {"name", str("name")}, {"author", str("author")}});
        return say(status());
    }
    if (name == "mod_close") {
        ask("project.close");
        return say(status());
    }
    if (name == "mod_changes") return rows(ask("project.changes"));
    if (name == "mod_check") return say(ask("project.check"));
    if (name == "mod_pack") {
        json p = {{"out", str("out")}, {"zip", args.value("zip", false)}};
        if (args.contains("version")) p["version"] = args["version"];
        return say(ask("project.pack", p));
    }

    if (name == "find") {
        const auto wanted = x4::folded(str("text"));
        if (wanted.empty()) throw x4::Error("find needs a text");
        json out = json::array();
        std::size_t all = 0;
        auto take = [&](const std::string& kind, const json& row) {
            if (x4::folded(row.value("name", std::string())).find(wanted) == std::string::npos && x4::folded(row.value("id", std::string())).find(wanted) == std::string::npos) return;
            if (++all <= 100) out.push_back({{"kind", kind}, {"id", row.at("id")}, {"name", row.value("name", std::string())}});
        };
        for (auto& k : ask("entity.kinds"))
            if (!k.value("lookup", false))
                for (auto& r : ask("entity.list", {{"kind", k.at("id")}})) take(k.at("id"), r);
        for (auto& r : ask("mission.list")) take("mission", r);
        for (auto& r : ask("script.list"))
            if (!r.value("mission", false)) take("script", r);
        return say({{"total", all}, {"rows", out}});
    }
    if (name == "entity_kinds") {
        const auto wanted = str("kind");
        json out = json::array();
        for (auto& k : ask("entity.kinds")) {
            if (wanted.empty()) {
                json row = {{"kind", k.at("id")}, {"is", k.at("plural")}};
                if (k.value("lookup", false)) row["only_to_refer_to"] = true;
                out.push_back(row);
            } else if (k.at("id") == wanted) {
                json sections = json::array();
                for (auto& s : k.at("sections")) {
                    json fields = json::array();
                    for (auto& f : s.at("fields")) fields.push_back(plain_field(f));
                    sections.push_back({{"section", s.at("label")}, {"fields", fields}});
                }
                return say({{"kind", wanted}, {"is", k.at("label")}, {"sections", sections}});
            }
        }
        if (!wanted.empty()) throw x4::Error("no kind " + wanted + " (entity_kinds without a kind lists them)");
        return say(out);
    }
    if (name == "entity_list" || name == "mission_list" || name == "script_list") {
        json all = name == "mission_list" ? ask("mission.list") : name == "script_list" ? ask("script.list") : ask("entity.list", {{"kind", str("kind")}}), out = json::array();
        for (auto& r : all)
            if (!args.value("mine", false) || r.value("modified", false) || r.value("added", false) || r.value("own", false)) out.push_back(r);
        return rows(std::move(out));
    }
    if (name == "entity_get") {
        auto e = ask("entity.get", {{"kind", str("kind")}, {"id", str("id")}});
        if (e.is_null()) throw x4::Error("no " + str("kind") + " " + str("id") + " (entity_list lists them)");
        json out = e.at("summary");
        for (auto k : {"description", "macro", "path", "macroPath"})
            if (const auto s = e.value(k, std::string()); !s.empty()) out[k] = s;
        out["values"] = plain_values(e.at("values"));
        json game = json::object();
        for (auto& [k, v] : e.at("game").items())
            if (!e.at("values").contains(k) || plain_value(e.at("values").at(k)) != plain_value(v)) game[k] = plain_value(v);
        if (!game.empty()) out["game"] = game;
        return say(out);
    }
    if (name == "entity_table") {
        auto t = ask("entity.table", {{"kind", str("kind")}, {"fields", args.at("fields")}});
        json all = json::array();
        for (auto& r : t.at("rows")) {
            json row = {{"id", r.at("summary").at("id")}, {"name", r.at("summary").at("name")}};
            for (std::size_t i = 0; i < t.at("fields").size(); ++i) row[t["fields"][i].get<std::string>()] = r.at("values")[i];
            all.push_back(std::move(row));
        }
        if (auto by = str("sort"); !by.empty()) {
            const bool down = by.starts_with('-');
            if (down) by.erase(0, 1);
            if (std::find(t.at("fields").begin(), t.at("fields").end(), by) == t.at("fields").end()) throw x4::Error("sort by one of the fields");
            auto value = [&](const json& r) {  // numbers by size before texts, nothing last
                const auto& c = r.at(by);
                const auto s = c.is_string() ? c.get<std::string>() : c.is_object() ? c.value("display", std::string()) : std::string();
                char* end = nullptr;
                const double n = std::strtod(s.c_str(), &end);
                const bool is_number = !s.empty() && end && !*end;
                return std::tuple(c.is_null() ? 2 : is_number ? 0 : 1, is_number ? (down ? -n : n) : 0.0, s);
            };
            std::stable_sort(all.begin(), all.end(), [&](const json& a, const json& b) { return value(a) < value(b); });
        }
        return rows(std::move(all));
    }
    if (name == "entity_save") {
        const json p = {{"kind", str("kind")}, {"id", str("id")}, {"changes", entity_values(args.at("changes"))}};
        return args.value("preview", false) ? say(ask("entity.preview", p)) : written(ask("entity.save", p));
    }
    if (name == "entity_save_many") {
        json items = json::array();
        for (auto& i : args.at("items")) items.push_back({{"kind", i.at("kind")}, {"id", i.at("id")}, {"changes", entity_values(i.at("changes"))}});
        return written(ask("entity.saveMany", {{"items", items}}));
    }
    if (name == "entity_duplicate") return written(ask("entity.duplicate", {{"kind", str("kind")}, {"id", str("id")}, {"newId", str("new_id")}, {"name", str("name")}}));
    if (name == "entity_remove") return written(ask("entity.remove", {{"kind", str("kind")}, {"id", str("id")}}));
    if (name == "entity_revert") {
        json p = {{"kind", str("kind")}, {"id", str("id")}};
        if (args.contains("field")) p["field"] = str("field");
        return written(ask("entity.revert", p));
    }

    if (name == "mission_get") {
        auto m = ask("mission.get", {{"id", str("id")}});
        if (m.is_null()) throw x4::Error("no mission " + str("id") + " (mission_list lists them)");
        return say(m);
    }
    if (name == "mission_blocks") return say(ask("mission.blocks"));
    if (name == "mission_create") {
        // values as texts: {field: "text"}, as the page sends them
        auto texts = [](const json& values) {
            json out = json::object();
            for (auto& [k, v] : values.items()) out[k] = entity_value(v).value("text", std::string());
            return out;
        };
        json steps = json::array();
        for (auto& s : args.at("steps")) steps.push_back({{"block", s.at("block")}, {"values", texts(s.value("values", json::object()))}});
        return say(ask("mission.create", {{"file", str("file")}, {"values", texts(args.at("values"))}, {"steps", steps}}));
    }
    if (name == "mission_save") {
        const json p = {{"id", str("id")}, {"changes", entity_values(args.at("changes"))}};
        return args.value("preview", false) ? say(ask("mission.preview", p)) : written(ask("mission.save", p));
    }

    if (name == "model_templates") return rows(ask("ship.templates", {{"kind", args.value("kind", "ship")}}));
    if (name == "model_fit") {
        auto r = ask("ship.preview", {{"kind", args.value("kind", "ship")}, {"path", str("file")}, {"options", args.at("options")}});
        leave_out_data(r);
        return say(r);
    }
    if (name == "model_import")
        return say(ask("ship.import", {{"kind", args.value("kind", "ship")}, {"path", str("file")}, {"options", args.at("options")}, {"again", args.value("again", false)}}));

    if (name == "text_search") return say(ask("text.search", {{"query", str("text")}, {"limit", args.value("limit", 100)}}));
    if (name == "file_search") return say(ask("files.search", {{"query", str("text")}, {"limit", args.value("limit", 100)}}));
    if (name == "file_read") {
        const auto r = ask(args.value("base", false) ? "files.raw" : "files.merged", {{"path", str("path")}});
        return numbered_lines(r.at("text").get_ref<const std::string&>(), args);
    }
    if (name == "file_write") {
        json p = {{"path", str("path")}};
        p["text"] = edited_text(args, [&] {
            p["was"] = ask("files.merged", {{"path", str("path")}}).at("text");  // (a passage named exactly is one that was read)
            return p["was"].get<std::string>();
        });
        return say(ask(args.value("preview", false) ? "patch.preview" : "project.author", p));
    }
    if (name == "script_read" || name == "script_write") {
        const auto s = ask("script.get", {{"id", str("id")}});
        if (s.is_null()) throw x4::Error("no script " + str("id") + " (script_list lists them)");
        const auto& now = s.at("text").get_ref<const std::string&>();
        if (name == "script_read") return numbered_lines(now, args);
        const auto whole = edited_text(args, [&] { return now; });
        json problems = json::array(), warnings = json::array();  // (warnings: what upsets saved games)
        for (auto& p : ask("script.analyze", {{"id", str("id")}, {"text", whole}}).at("problems"))
            if (!p.value("known", false)) {
                (p.value("warning", false) ? warnings : problems).push_back({{"line", p.at("line")}, {"problem", filled(p.value("message", std::string()), p.value("args", json::array()))}});
            }
        const json draft = {{"id", str("id")}, {"changes", {{"source", {{"text", whole}, {"was", s.at("version")}}}}}, {"force", args.value("force", false)}};
        if (args.value("preview", false)) return say({{"problems", problems}, {"saved_games", warnings}, {"patch", ask("script.preview", draft)}});
        if (!problems.empty() && !args.value("force", false)) throw x4::Error("Not written. New problems: " + dump(problems));
        return say({{"written", ask("script.save", draft)}, {"problems", problems}, {"saved_games", warnings}});
    }
    if (name == "script_elements") {
        auto e = ask("script.describe", {{"path", args.at("path")}, {"ai", args.value("ai", false)}});
        if (e.is_null()) throw x4::Error("the schema has no such element there");
        json out = {{"element", e.at("name")}, {"help", e.at("help")}, {"attributes", e.at("attributes")}, {"children", json::array()}};
        const auto wanted = x4::folded(str("find"));
        for (auto& c : e.at("children"))
            if (wanted.empty() || x4::folded(dump(c)).find(wanted) != std::string::npos) out["children"].push_back({{"name", c.at("name")}, {"help", c.at("help")}});
        return say(out);
    }
    if (name == "script_create") return say(ask("script.create", {{"file", str("file")}, {"start", str("start")}, {"event", str("event")}, {"title", str("title")}}));
    if (name == "used_in_scripts") {
        json u;
        do {
            u = ask("script.uses", {{"kind", str("kind")}, {"id", str("id")}});
            if (u.contains("pending")) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        } while (u.contains("pending"));
        return say(u);
    }
    if (name == "game_picture") {
        auto r = ask("icon.get", {{"name", str("name")}});
        // the PNG alone, or inside {png}
        auto png = r.is_object() ? r.value("png", r.value("data", std::string())) : r.is_string() ? r.get<std::string>() : std::string();
        if (png.empty()) throw x4::Error("the game has no picture " + str("name"));
        return {{"content", {{{"type", "image"}, {"data", png}, {"mimeType", "image/png"}}}}};
    }

    if (name == "x4_methods") {
        json out = json::array();
        const auto wanted = x4::folded(str("find"));
        for (auto& m : mcp_methods())
            if (wanted.empty() || x4::folded(std::string(m.name) + " " + m.what).find(wanted) != std::string::npos)
                out.push_back({{"method", m.name}, {"params", m.params}, {"what", m.what}, {"writes", m.writes}});
        return say(out);
    }
    if (name == "x4_query" || name == "x4_call") {
        const auto& m = known_method(str("method"));
        if (m.writes && name == "x4_query") throw x4::Error(std::string(m.name) + " writes: use x4_call");
        auto r = ask(m.name, args.value("params", json::object()));
        if (args.contains("part")) {
            if (!r.is_object() || !r.contains(str("part"))) {
                std::string has;
                if (r.is_object())
                    for (auto& [k, v] : r.items()) has += (has.empty() ? "" : ", ") + k;
                throw x4::Error("the answer has no part " + str("part") + (has.empty() ? "" : "; it has " + has));
            }
            json one = std::move(r[str("part")]);
            r = std::move(one);
        }
        if (args.contains("save_to")) {
            const auto file = x4::utf8_path(str("save_to"));
            std::error_code ec;
            if (file.extension() != ".json" || std::filesystem::exists(file, ec)) throw x4::Error("save_to must name a new .json file");
            const auto s = dump(r);
            x4::write_file(file, s);
            return say({{"file", str("save_to")}, {"characters", s.size()}});
        }
        leave_out_data(r);
        return r.is_array() && name == "x4_query" ? rows(std::move(r)) : say(r);
    }

    if (name == "editor_open" || name == "editor_look") {
        if (!link().in_editor()) throw x4::Error("You work alone. If X4Kit is open, call x4_connect with to = editor");
        if (name == "editor_open") {
            const auto page = args.contains("page") ? str("page") : args.contains("kind") && args.contains("id") ? "entity:" + str("kind") + ":" + str("id") : std::string();
            if (page.empty()) throw x4::Error("editor_open needs kind and id, or page");
            return say(ask("editor.open", {{"page", page}}));
        }
        const auto state = ask("editor.state");
        const auto shot = ask("editor.screenshot");
        json out = answer_text(dump(state));
        out["content"].push_back({{"type", "image"}, {"data", shot.at("png")}, {"mimeType", "image/png"}});
        return out;
    }
    throw x4::Error("no tool " + name);
}

std::optional<json> McpServer::handle(const json& m) {
    if (!m.is_object()) return rpc_error(nullptr, -32600, "a request is an object");
    const auto id = m.value("id", json());
    const bool wants_answer = m.contains("id");
    const auto method = m.contains("method") && m["method"].is_string() ? m["method"].get<std::string>() : std::string();
    if (method.empty()) return wants_answer && !m.contains("result") && !m.contains("error") ? std::optional(rpc_error(id, -32600, "no method")) : std::nullopt;
    if (!wants_answer) return std::nullopt;  // notifications/initialized, cancelled: nothing to do
    const auto params = m.contains("params") && m["params"].is_object() ? m["params"] : json::object();
    auto result = [&](json r) { return std::optional(json{{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(r)}}); };
    if (method == "initialize") {
        static const std::set<std::string> versions = {"2024-11-05", "2025-03-26", "2025-06-18", "2025-11-25"};
        const auto asked = params.contains("protocolVersion") && params["protocolVersion"].is_string() ? params["protocolVersion"].get<std::string>() : std::string();
        return result({{"protocolVersion", versions.contains(asked) ? asked : *versions.rbegin()}, {"capabilities", {{"tools", json::object()}}},
                       {"serverInfo", {{"name", "x4kit"}, {"title", "X4Kit"}, {"version", X4KIT_VERSION}}}, {"instructions", kInstructions}});
    }
    if (method == "ping") return result(json::object());
    if (method == "tools/list") return result({{"tools", mcp_tools()}});
    if (method == "tools/call") {
        // what goes wrong in a tool is an answer the model reads and can mend, not a protocol error
        try {
            const auto args = params.contains("arguments") && params["arguments"].is_object() ? params["arguments"] : json::object();
            return result(call_tool(params.at("name").get<std::string>(), args));
        } catch (const std::exception& e) {
            return result({{"content", {{{"type", "text"}, {"text", e.what()}}}}, {"isError", true}});
        }
    }
    return rpc_error(id, -32601, "unknown method " + method);
}

std::string McpServer::handle_line(std::string_view line) {
    const auto m = json::parse(line, nullptr, false);
    const auto r = m.is_discarded() ? std::optional(rpc_error(nullptr, -32700, "not JSON")) : handle(m);
    return r ? dump(*r) : std::string();
}

}  // namespace x4host
