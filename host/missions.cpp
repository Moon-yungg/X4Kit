#include "missions.h"

#include <cmath>
#include <map>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"

namespace x4host {

using nlohmann::json;

namespace {

const char* type_name(x4::MissionValueType t) {
    switch (t) {
        case x4::MissionValueType::Text: return "text";
        case x4::MissionValueType::GameText: return "gametext";
        case x4::MissionValueType::String: return "string";
        case x4::MissionValueType::Number: return "number";
        case x4::MissionValueType::Integer: return "integer";
        case x4::MissionValueType::Bool: return "bool";
        case x4::MissionValueType::Choice: return "choice";
        case x4::MissionValueType::Ref: return "ref";
        default: return "expression";
    }
}

json value_json(const x4::MissionValue& v) {
    json j = {{"key", v.key}, {"label", v.label}, {"type", type_name(v.type)}, {"text", v.text}};
    if (!v.display.empty()) j["display"] = v.display;
    if (!v.unit.empty() && v.unit != "f" && v.unit != "L" && v.unit != "LF") j["unit"] = v.unit;  // (these mark a number's kind)
    if (!v.via.empty()) j["via"] = x4::readable_name(v.via);
    if (!v.ref.empty()) j["ref"] = v.ref;
    if (v.standing) j["standing"] = true;
    if (v.percent) j["percent"] = true;
    if (v.bar) j["bar"] = true;
    if (v.spoken) j["spoken"] = true;
    if (std::isfinite(v.min)) j["min"] = v.min;
    if (std::isfinite(v.max)) j["max"] = v.max;
    if (v.has_game) {
        j["game"] = {{"text", v.game_text}};
        if (!v.game_display.empty()) j["game"]["display"] = v.game_display;
    }
    return j;
}

json values_json(const std::vector<x4::MissionValue>& values) {
    json out = json::array();
    for (auto& v : values) out.push_back(value_json(v));
    return out;
}

// words to translate as {"key": ...}, the others as plain strings
json words_json(const std::vector<x4::MissionWord>& words) {
    json out = json::array();
    for (auto& w : words) out.push_back(w.key ? json{{"key", w.text}} : json(w.text));
    return out;
}

json field_json(const x4::Field& f) {
    static const std::map<x4::FieldType, const char*> types{{x4::FieldType::Name, "name"}, {x4::FieldType::Number, "number"}, {x4::FieldType::Integer, "integer"},
                                                           {x4::FieldType::Choice, "choice"}, {x4::FieldType::Ref, "ref"}};
    auto type = types.find(f.type);
    json j = {{"key", f.key}, {"label", f.label}, {"type", type == types.end() ? "text" : type->second}, {"path", f.key}};
    if (!f.unit.empty()) j["unit"] = f.unit;
    if (!f.ref.empty()) j["ref"] = f.ref;
    if (!f.help.empty()) j["help"] = f.help;
    if (f.optional) j["optional"] = true;
    if (f.standing) j["standing"] = true;
    if (f.percent) j["percent"] = true;
    if (f.bar) j["bar"] = true;
    if (std::isfinite(f.min)) j["min"] = f.min;
    if (std::isfinite(f.max)) j["max"] = f.max;
    for (auto& c : f.choices) j["choices"].push_back({{"value", c.value}, {"label", c.label}});
    return j;
}

std::map<std::string, std::string> strings_from(const json& j) {
    std::map<std::string, std::string> out;
    if (j.is_object())
        for (auto& [k, v] : j.items())
            if (v.is_string()) out[k] = v.get<std::string>();
    return out;
}

std::vector<x4::MissionChange> changes_from(const json& j) {
    std::vector<x4::MissionChange> out;
    if (!j.is_object()) return out;
    for (auto& [key, v] : j.items()) {
        if (key == "~ops" || !v.is_object()) continue;
        x4::MissionChange c{key, v.value("text", std::string()), {}};
        if (v.contains("was") && v["was"].is_string()) c.was = v["was"].get<std::string>();
        out.push_back(std::move(c));
    }
    return out;
}

// the page's draft: changes of steps in "~ops" (as text, so the draft stays a map of values), then the values
std::vector<x4::MissionOp> ops_from(const json& changes) {
    std::vector<x4::MissionOp> out;
    if (!changes.is_object()) return out;
    if (auto it = changes.find("~ops"); it != changes.end()) {
        auto list = json::parse(it->value("text", std::string("[]")), nullptr, false);
        if (!list.is_array()) throw x4::Error("bad operations");
        for (auto& o : list) {
            if (!o.is_object()) throw x4::Error("bad operation");
            x4::MissionOp op;
            op.kind = o.value("kind", std::string());
            op.at = o.value("at", std::string());
            op.block = o.value("block", std::string());
            op.by = o.value("by", 0);
            if (o.contains("changes")) op.changes = changes_from(o["changes"]);
            if (o.contains("values")) op.values = strings_from(o["values"]);
            out.push_back(std::move(op));
        }
    }
    if (auto values = changes_from(changes); !values.empty()) out.push_back({"values", std::move(values), {}, {}, {}, 0});
    return out;
}

json summary_json(const x4::MissionSummary& s) {
    json j = {{"id", s.id}, {"name", s.name}, {"script", s.script}, {"group", s.group}, {"missions", s.missions}};
    if (!s.source.empty()) j["source"] = s.source;
    if (s.name_key) j["nameKey"] = true;
    if (s.modified) j["modified"] = true;
    if (s.own) j["own"] = true;
    return j;
}

json cue_json(const x4::MissionCue& c) {
    json j = {{"name", c.name}, {"title", c.title}, {"depth", c.depth}};
    if (!c.note.empty()) j["note"] = c.note;
    if (!c.calls.empty()) j["calls"] = c.calls;
    if (c.library) j["library"] = true;
    if (c.technical) j["technical"] = true;
    if (!c.frame.empty()) j["frame"] = c.frame;
    if (!c.step.empty()) j["step"] = c.step;
    if (!c.can.empty()) j["can"] = c.can;
    j["triggers"] = json::array();
    for (auto& t : c.triggers) j["triggers"].push_back({{"label", t.label}, {"detail", t.detail}});
    j["conditions"] = json::array();
    for (auto& k : c.conditions)
        j["conditions"].push_back({{"kind", k.kind}, {"depth", k.depth}, {"words", words_json(k.words)}, {"values", values_json(k.values)}});
    j["steps"] = json::array();
    for (auto& s : c.steps) {
        json step = {{"kind", s.kind}, {"label", s.label}, {"values", values_json(s.values)}};
        if (!s.caption.empty()) step["caption"] = s.caption;
        if (!s.condition.empty()) step["condition"] = s.condition;
        if (!s.words.empty()) step["words"] = words_json(s.words);
        if (s.technical) step["technical"] = true;
        if (!s.place.empty()) step["place"] = s.place;
        if (!s.can.empty()) step["can"] = s.can;
        j["steps"].push_back(std::move(step));
    }
    return j;
}

}  // namespace

std::shared_ptr<const x4::MissionStore> Missions::store(const std::shared_ptr<const x4::GameFs>& game,
                                                        const std::shared_ptr<const x4::GameFs>& base, const std::string& project,
                                                        Texts texts) {
    std::lock_guard lock(mutex_);
    if (game_ != game || !store_) {
        store_ = std::make_shared<const x4::MissionStore>(game, base, project, std::move(texts), cache_);
        game_ = game;
    }
    return store_;
}

json handle_mission(const x4::MissionStore& store, const WriteFiles& write, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    if (method == "mission.list") {
        json out = json::array();
        for (auto& s : store.list(lang)) out.push_back(summary_json(s));
        return out;
    }
    if (method == "mission.blocks") {
        json blocks = json::array(), fields = json::array();
        for (auto& b : x4::mission_blocks()) {
            json j = {{"id", b.id}, {"label", b.label}, {"where", b.where}, {"fields", json::array()}};
            if (b.help) j["help"] = b.help;
            for (auto& f : b.fields) j["fields"].push_back(field_json(f));
            blocks.push_back(std::move(j));
        }
        for (auto& f : x4::new_mission_fields()) fields.push_back(field_json(f));
        return {{"blocks", std::move(blocks)}, {"mission", std::move(fields)}};
    }
    if (method == "mission.create") {
        x4::MissionStore::NewMission m;
        m.file = params.value("file", std::string());
        m.values = strings_from(params.value("values", json::object()));
        for (auto& s : params.value("steps", json::array())) m.steps.emplace_back(s.value("block", std::string()), strings_from(s.value("values", json::object())));
        auto files = store.create(m, lang);
        std::string path;
        for (auto& [p, doc] : files)
            if (!p.starts_with("t/")) path = p;
        write(files);
        return {{"id", path}};
    }
    const auto id = params.value("id", std::string());
    if (method == "mission.rewards") {
        auto r = store.rewards(lang);
        json values = json::array(), shares = json::array();
        for (auto& v : r.values) values.push_back({{"group", v.group}, {"level", v.level}, {"value", value_json(v.value)}});
        for (auto& s : r.shares) shares.push_back({{"mission", summary_json(s.mission)}, {"value", value_json(s.value)}, {"refunded", s.costs_refunded}});
        return {{"values", std::move(values)}, {"shares", std::move(shares)}};
    }
    const bool rewards = id == x4::MissionStore::kRewardScript;
    if (rewards && method == "mission.revert") {
        const auto key = params.value("key", std::string());
        if (key.empty()) return write(store.revert_rewards(lang));
        auto r = store.rewards(lang);
        const x4::MissionValue* v = nullptr;
        for (auto& x : r.values)
            if (x.value.key == key) v = &x.value;
        for (auto& x : r.shares)
            if (x.value.key == key) v = &x.value;
        if (!v || !v->has_game) throw x4::Error("the game has no value for " + key);
        return write(store.edit_rewards({{key, v->game_text, {}}}, lang));
    }
    if (method == "mission.remove") return write(store.remove(id));
    if (method == "mission.get") {
        auto d = store.read(id, lang, ops_from(params.value("changes", json::object())));
        if (!d) return nullptr;
        json variants = json::array(), cues = json::array();
        for (auto& v : d->variants) variants.push_back({{"name", v.name}, {"values", values_json(v.values)}});
        for (auto& c : d->cues) cues.push_back(cue_json(c));
        return {{"summary", summary_json(d->summary)}, {"variants", std::move(variants)}, {"cues", std::move(cues)}};
    }
    if (method == "mission.save" || method == "mission.preview") {
        const auto changes = params.value("changes", json::object());
        auto files = rewards ? store.edit_rewards(changes_from(changes), lang) : store.edit(id, ops_from(changes), lang);
        if (method == "mission.save") return write(files);
        json out = json::array();
        for (auto& [path, doc] : files) {
            if (path.starts_with("extensions/") && store.own(path)) {  // a file of the mod is written whole
                out.push_back({{"path", path}, {"shown", store.document(path) ? path : ""}, {"diff", x4::to_string(*doc)}});
                continue;
            }
            auto d = x4::make_diff(*store.document(path, false), *doc, x4::project_diff_options(path));
            if (d.ops) out.push_back({{"path", path}, {"shown", path}, {"diff", x4::to_string(*d.diff)}});
        }
        return out;
    }
    if (method == "mission.revert") {
        const auto key = params.value("key", std::string());
        if (key.empty()) return write(store.revert(id, lang));
        auto d = store.read(id, lang);
        if (!d) throw x4::Error(id + " does not exist");
        auto back = [&](const std::vector<x4::MissionValue>& values) -> const x4::MissionValue* {
            for (auto& v : values)
                if (v.key == key && v.has_game) return &v;
            return nullptr;
        };
        const x4::MissionValue* v = nullptr;
        for (auto& x : d->variants)
            if (!v) v = back(x.values);
        for (auto& c : d->cues) {
            for (auto& k : c.conditions)
                if (!v) v = back(k.values);
            for (auto& s : c.steps)
                if (!v) v = back(s.values);
        }
        if (!v) throw x4::Error("the game has no value for " + key);
        return write(store.edit(id, {{key, v->game_text, {}}}, lang));
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
