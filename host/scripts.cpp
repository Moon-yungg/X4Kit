#include "scripts.h"

#include "x4/error.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"

namespace x4host {

using nlohmann::json;

namespace {

json summary_json(const x4::ScriptSummary& s) {
    json j = {{"id", s.id}, {"name", s.name}, {"file", s.file}, {"group", s.group}};
    if (s.name_key) j["nameKey"] = true;
    if (!s.group_key) j["groupName"] = true;
    if (!s.source.empty()) j["source"] = s.source;
    if (!s.missions.empty()) j["missions"] = s.missions;
    if (s.ai) j["ai"] = true;
    if (s.mission) j["mission"] = true;
    if (s.modified) j["modified"] = true;
    if (s.own) j["own"] = true;
    return j;
}

json problem_json(const x4::ScriptProblem& p) {
    return {{"line", p.at.line}, {"column", p.at.column}, {"length", p.length}, {"element", p.element}, {"message", p.message}, {"args", p.args}, {"known", p.known}, {"warning", p.warning}};
}

json use_json(const x4::ScriptUse& u) {
    json cues = json::array();
    for (auto& [name, n] : u.cues) cues.push_back({name, n});
    return {{"script", summary_json(u.script)}, {"cues", std::move(cues)}, {"keys", u.keys}, {"count", u.count}};
}

json node_json(const x4::ScriptNode& n) {
    json j = {{"depth", n.depth}, {"line", n.line}};
    if (n.name.empty()) {
        j["comment"] = n.comment;
        return j;
    }
    j["at"] = n.at;
    j["name"] = n.name;
    if (!n.label.empty()) j["label"] = n.label;
    if (!n.comment.empty()) j["text"] = n.comment;
    j["attributes"] = json::array();
    for (auto& a : n.attributes) {
        json x = {{"name", a.name}, {"value", a.value}};
        for (auto& p : a.pieces) x["pieces"].push_back(p.kind.empty() ? json(p.text) : json{{"text", p.text}, {"kind", p.kind}, {"id", p.id}});
        j["attributes"].push_back(std::move(x));
    }
    for (auto& w : n.words) j["words"].push_back(w.key ? json{{"key", w.text}} : json(w.text));
    return j;
}

x4::ScriptOp op_from(const json& j) {
    x4::ScriptOp op;
    op.kind = j.value("kind", std::string());
    op.at = j.value("at", std::string());
    op.into = j.value("into", std::string());
    op.index = j.value("index", -1);
    op.name = j.value("name", std::string());
    op.by = j.value("by", 0);
    if (auto v = j.find("values"); v != j.end() && v->is_object())
        for (auto& [name, value] : v->items())
            if (value.is_string() || value.is_null()) op.values[name] = value.is_null() ? std::nullopt : std::optional(value.get<std::string>());
    return op;
}

x4::TextKey text_key(const json& params) {
    const auto key = x4::parse_text_ref(params.value("key", std::string()));
    if (!key) throw x4::Error("bad text key");
    return *key;
}

}  // namespace

std::shared_ptr<const x4::ScriptStore> Scripts::store(const std::shared_ptr<const x4::MissionStore>& missions, const std::shared_ptr<const x4::GameFs>& game,
                                                      const std::shared_ptr<const x4::GameFs>& base, const std::string& project, Texts texts,
                                                      std::function<std::shared_ptr<const x4::AssetIndex>()> assets) {
    std::lock_guard lock(mutex_);
    if (game_ != game || !store_) {
        store_ = std::make_shared<const x4::ScriptStore>(missions, game, base, project, std::move(texts), [game, assets = std::move(assets)](const std::string& macro) {
            auto m = x4::find_macro(*game, *assets(), macro);
            return m ? m->info.cls : std::string();
        }, cache_);
        game_ = game;
    }
    return store_;
}

json handle_script(const x4::ScriptStore& store, const x4::MissionStore& missions, const WriteFiles& write, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    const auto id = params.value("id", std::string());
    if (method == "script.list") {
        json out = json::array();
        for (auto& s : store.list(lang)) out.push_back(summary_json(s));
        return out;
    }
    if (method == "script.get") {
        auto s = store.is_script(id) ? store.find(id, lang) : std::nullopt;
        if (!s) return nullptr;
        auto source = store.source(id);
        return {{"summary", summary_json(*s)}, {"text", std::move(source.text)}, {"version", source.version}};
    }
    const auto text = params.value("text", std::string());
    if (method == "script.analyze") {
        const auto a = store.analyze(id, text, lang);
        json problems = json::array(), marks = json::array(), things = json::object();
        for (auto& p : a.problems) problems.push_back(problem_json(p));
        for (auto& m : a.marks) marks.push_back({m.at.line, m.at.column, m.length, m.key, m.cue});  // (thousands: no names)
        for (auto& [key, t] : a.things) things[key] = {{"kind", t.kind}, {"id", t.id}, {"name", t.name}};
        return {{"readable", a.readable}, {"problems", std::move(problems)}, {"marks", std::move(marks)}, {"things", std::move(things)}};
    }
    if (method == "script.outline") {
        json out = json::array();
        for (auto& n : store.outline(text, lang)) out.push_back(node_json(n));
        return out;
    }
    if (method == "script.apply") {
        auto r = store.apply(text, op_from(params.value("op", json::object())), id);
        json j = {{"text", std::move(r.text)}, {"at", r.at}};
        if (r.refused) j["refused"] = problem_json(*r.refused);
        return j;
    }
    if (method == "script.describe") {
        const auto e = store.describe(params.value("path", std::vector<std::string>()), params.value("ai", false));
        if (!e) return nullptr;
        json attributes = json::array(), children = json::array();
        for (auto& a : e->attributes) {
            json x = {{"name", a.name}, {"type", a.type}};
            if (!a.help.empty()) x["help"] = a.help;
            if (a.required) x["required"] = true;
            if (a.expression) x["expression"] = true;
            if (a.several) x["several"] = true;
            for (auto& c : a.choices) x["choices"].push_back({{"value", c.value}, {"help", c.help}});
            attributes.push_back(std::move(x));
        }
        for (auto& c : e->children) children.push_back({{"name", c.name}, {"help", c.help}, {"label", x4::script_element_label(c.name)}});
        return {{"name", e->name}, {"help", e->help}, {"attributes", std::move(attributes)}, {"children", std::move(children)}};
    }
    if (method == "script.counts") return store.element_counts(params.value("ai", false));
    if (method == "script.uses") {
        // the page asks again while another worker reads the scripts, so that not both of them wait for that
        const auto u = store.uses(params.value("kind", std::string()), id, lang, false);
        if (!u) return {{"pending", true}};
        json scripts = json::array(), by_class = json::array();
        for (auto& x : u->scripts) scripts.push_back(use_json(x));
        for (auto& x : u->by_class) by_class.push_back(use_json(x));
        return {{"scripts", std::move(scripts)}, {"class", u->class_key}, {"byClass", std::move(by_class)}, {"seconds", u->seconds}};
    }
    if (method == "script.save" || method == "script.preview") {
        // the page's draft: the whole text under "source", with the version it was made from
        const auto draft = params.value("changes", json::object()).value("source", json::object());
        const auto edited = draft.value("text", std::string()), version = draft.value("was", std::string());
        // (a preview of a text that has problems still shows what would be written)
        auto files = store.edit(id, edited, version, params.value("force", false) || method == "script.preview");
        if (method == "script.save") return write(files);
        json out = json::array();
        for (auto& [path, doc] : files) {
            if (store.own(path)) out.push_back({{"path", path}, {"diff", x4::to_string(*doc)}});  // a file of the mod is written whole
            else if (auto d = x4::make_diff(*missions.document(path, false), *doc, x4::project_diff_options(path)); d.ops) out.push_back({{"path", path}, {"diff", x4::to_string(*d.diff)}});
        }
        return out;
    }
    if (method == "script.create") {
        x4::NewScript s{params.value("file", std::string()), params.value("start", std::string()), params.value("event", std::string()), {}, params.value("title", std::string())};
        for (auto& [k, v] : params.value("values", json::object()).items())
            if (v.is_string()) s.values[k] = v.get<std::string>();
        const auto made = store.create(s, lang);
        write(made.files);
        return {{"id", made.id}};
    }
    if (method == "script.remove") return write(store.remove(id));
    if (method == "script.revert") return write(store.revert(id));
    if (method == "script.texts") {
        json out = json::array();
        for (auto& t : store.texts()) {
            json wording = json::object();
            for (auto& [l, words] : t.wording) wording[std::to_string(l)] = words;
            out.push_back({{"key", "{" + std::to_string(t.key.page) + "," + std::to_string(t.key.id) + "}"}, {"wording", std::move(wording)}, {"used", t.used}});
        }
        return out;
    }
    if (method == "script.addText") {
        const auto [key, files] = store.add_text(text, lang);
        write(files);
        return {{"key", "{" + std::to_string(key.page) + "," + std::to_string(key.id) + "}"}};
    }
    if (method == "script.setText") return write(store.set_text(text_key(params), text, lang));
    if (method == "script.removeText") return write(store.remove_text(text_key(params)));
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
