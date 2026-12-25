// All scripts of a game view: the list, the index of what they name, texts of one's own, and edited texts back into the
// project's files. docs/SCRIPTS.md
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

#include "mission_script.h"
#include "project_text.h"
#include "script_parts.h"
#include "x4/error.h"
#include "x4/entity.h"
#include "x4/map_edit.h"
#include "x4/message.h"
#include "x4/md5.h"

namespace x4 {

using namespace md;

namespace {

bool is_md(std::string_view path) { return path.ends_with(".xml") && (path.starts_with("md/") || has(path, "/md/")); }
bool is_ai(std::string_view path) { return path.ends_with(".xml") && (path.starts_with("aiscripts/") || has(path, "/aiscripts/")); }

std::string stem_of(std::string_view path) {
    auto file = path.substr(path.rfind('/') + 1);
    return std::string(file.substr(0, file.rfind('.')));
}

// what a script that offers no mission is there for, by its name
const char* topic_of(std::string_view stem) {
    auto begins = [&](std::initializer_list<std::string_view> list) {
        return std::any_of(list.begin(), list.end(), [&](auto w) { return stem.starts_with(w); });
    };
    if (begins({"rml_", "lib_", "gm_", "gmc_"}) || stem.ends_with("_lib")) return L("Building blocks of the scripts");
    if (begins({"story_"})) return L("Stories");
    if (begins({"scenario_"})) return L("Timelines and scenarios");
    if (begins({"gs_", "setup"})) return L("Game starts");
    if (begins({"tutorial"})) return L("Tutorials");
    if (begins({"npc_", "conversations"})) return L("People and conversations");
    if (begins({"faction", "crisis", "khaak", "drain_", "encounters", "final", "fleet_", "init", "job_", "placed", "signal_", "trade", "yaki_", "cpu_"}))
        return L("Factions, economy and space");
    return L("Other");
}

void collect(const pugi::xml_node& root, ScriptScan& out) {
    // iterative: the depth of a mod's file is its own affair
    std::vector<std::string> cues;
    const bool ai = script::is_ai_root(root);
    if (ai) {
        const auto library = root.child("interrupts").child("library");
        for (auto x : library.children("handler")) out.handlers.insert(x.attribute("name").value());
        for (auto x : library.children("actions")) out.actions.insert(x.attribute("name").value());
        for (auto x : library.children("conditions")) out.conditions.insert(x.attribute("name").value());
        if (auto o = root.child("order")) out.orders.insert(o.attribute("id").value());
    }
    auto enter = [&](const pugi::xml_node& n) {
        if (n.type() != pugi::node_element) return;
        const std::string_view tag = n.name();
        if (!ai && is_cue(n)) cues.emplace_back(n.attribute("name").value());
        ++out.elements[std::string(tag)];
        for (auto a : n.attributes())
            for (auto& l : script::literals_of(tag, a.name(), a.value())) ++out.names[l.key][cues.empty() ? std::string() : cues.back()];
    };
    for (pugi::xml_node n = root; n;) {
        enter(n);
        if (auto c = n.first_child()) {
            n = c;
            continue;
        }
        while (n) {
            if (!ai && n.type() == pugi::node_element && is_cue(n) && !cues.empty()) cues.pop_back();
            if (n == root) return;
            if (auto next = n.next_sibling()) {
                n = next;
                break;
            }
            n = n.parent();
        }
    }
}

}  // namespace

struct ScriptStore::Index {
    std::map<std::string, std::shared_ptr<const ScriptScan>> scans;  // by path
    std::map<std::string, std::vector<const std::string*>> by_name;  // ScriptLiteral::key -> paths
    std::map<std::string, std::uint32_t> elements[2];                // of the MD scripts, of the AI scripts
    std::map<std::string, std::string> scripts, handlers, actions, conditions, orders;  // what AI scripts call by name -> the path
};

ScriptStore::ScriptStore(std::shared_ptr<const MissionStore> missions, std::shared_ptr<const GameFs> game, std::shared_ptr<const GameFs> base,
                         std::string project_id, std::function<std::shared_ptr<const TextDb>(int)> texts, ClassOf class_of, std::shared_ptr<ScriptScanCache> cache)
    : missions_(std::move(missions)), game_(std::move(game)), base_(std::move(base)), project_(std::move(project_id)), texts_(std::move(texts)),
      class_of_(std::move(class_of)), cache_(cache ? std::move(cache) : std::make_shared<ScriptScanCache>()) {
    std::lock_guard lock(cache_->mutex);
    if (cache_->base != base_) {
        cache_->scans.clear();
        cache_->base = base_;
    }
}

bool ScriptStore::touched(const std::string& path) const {
    if (project_.empty() || game_ == base_) return false;
    auto vf = game_->find(path);
    return vf && ((vf->base && vf->base->owner == project_) ||
                  std::any_of(vf->patches.begin(), vf->patches.end(), [&](auto& p) { return p.owner == project_; }));
}

bool ScriptStore::is_script(std::string_view id) const {
    const auto path = normalize_path(id);
    auto vf = game_->find(path);
    return vf && vf->base && (is_md(path) || is_ai(path));
}

// --- the list ---------------------------------------------------------------------------------------------------------

std::vector<ScriptSummary> ScriptStore::list(int lang) const {
    std::map<std::string, MissionSummary> missions;
    for (auto& m : missions_->list(lang)) missions.emplace(m.id, std::move(m));
    std::vector<ScriptSummary> out;
    for (auto& [path, vf] : game_->files()) {
        const bool ai = is_ai(path);
        if (!vf.base || !(ai || is_md(path))) continue;
        ScriptSummary s;
        s.id = path;
        s.ai = ai;
        s.file = stem_of(path);
        s.source = vf.base->owner;
        s.own = !project_.empty() && s.source == project_;
        s.modified = !s.own && touched(path);
        if (auto m = missions.find(path); m != missions.end()) {
            s.mission = true;
            s.name = m->second.name;
            s.name_key = m->second.name_key;
            s.group = m->second.group;
            s.missions = m->second.missions;
        } else {
            // (an AI script's file name is its name: "boarding.pod.return")
            auto name = ai ? s.file : missions_->script_name(path);
            if (ai) std::replace(name.begin(), name.end(), '.', '_');
            s.name = readable_name(name.empty() ? s.file : name);
            s.group = ai ? L("AI scripts: how ships and people act") : topic_of(s.file);
        }
        if (s.own) {
            s.group = L("Your own scripts");
            // (its name in the script carries the mod's, so that no other mod has the same)
            if (!s.mission) s.name = readable_name(s.file);
        }
        else if (!ai && !s.source.empty() && !s.source.starts_with("ego_dlc_")) {
            s.group = s.source;
            for (auto& e : game_->extensions())
                if (e.id == s.source && !e.name.empty()) s.group = e.name;
            s.group_key = false;
        }
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<ScriptSummary> ScriptStore::find(std::string_view id, int lang) const {
    const auto path = normalize_path(id);
    for (auto& s : list(lang))
        if (s.id == path) return s;
    return std::nullopt;
}

ScriptStore::Source ScriptStore::source(std::string_view id) const {
    const auto path = normalize_path(id);
    if (!is_script(path)) throw Error(std::string(id) + " is no script of the game or the mod");
    // (AI scripts are read anew each time and not kept: thirty megabytes of documents, few of them ever edited)
    Source s;
    s.text = is_ai(path) ? to_string(*game_->merge_xml(path).doc) : to_string(*missions_->document(path));
    s.version = md5_hex(std::span(reinterpret_cast<const std::uint8_t*>(s.text.data()), s.text.size()));
    return s;
}

// --- names ------------------------------------------------------------------------------------------------------------

namespace {
// ids in quotes, and what has no ware: kind -> its literal's prefix
constexpr std::pair<const char*, const char*> kPrefixes[] = {
    {"faction", "faction"}, {"race", "race"}, {"sector", "macro"}, {"cluster", "macro"}, {"job", "job"}, {"traffic", "job"},
    {"gamestart", "gamestart"}, {"stationplan", "stationplan"}, {"startstation", "startstation"},
    {"loadout", "loadout"}, {"people", "people"}, {"droplist", "droplist"}, {"role", "role"},
};
}  // namespace

std::optional<ScriptThing> ScriptStore::thing(const std::string& key, int lang) const {
    {
        std::lock_guard lock(mutex_);
        if (auto it = things_.find({key, lang}); it != things_.end()) return it->second;
    }
    auto library = [&](const std::string& file) { return game_->find(file) ? missions_->document(file) : nullptr; };
    const Reader reader{texts_(lang), texts_(kEnglish)};
    auto words = [&](std::string_view raw) {
        ResolveOptions opt;
        opt.fallback = reader.english.get();
        return raw.empty() ? std::string() : editable_text(plain_text(resolve_text(*reader.db, raw, 0, opt)));
    };
    auto look = [&]() -> std::optional<ScriptThing> {
        if (auto text = parse_text_ref(key)) {
            if (!reader.db->raw(*text) && !reader.english->raw(*text)) return std::nullopt;
            return ScriptThing{"text", key, reader.said(*text)};
        }
        const auto dot = key.find('.');
        if (dot == std::string::npos) return std::nullopt;
        const std::string prefix = key.substr(0, dot), id = key.substr(dot + 1);
        if (prefix == "md") {
            // by the script's own name, which is seldom its file's
            const auto cue = id.find('.');
            const auto script = id.substr(0, cue);
            for (auto& [path, vf] : game_->files())
                if (vf.base && is_md(path) && missions_->script_name(path) == script)
                    return ScriptThing{"script", path + (cue == std::string::npos ? "" : ":" + id.substr(cue + 1)),
                                       readable_name(script) + (cue == std::string::npos ? "" : " \xE2\x80\xBA " + readable_name(id.substr(cue + 1)))};
            return std::nullopt;
        }
        if (prefix.starts_with("ai")) {  // what AI scripts call by name: the script it stands in
            const auto all = index(true);
            const auto& names = prefix == "aiscript" ? all->scripts : prefix == "aiorder" ? all->orders : prefix == "aihandler" ? all->handlers
                                : prefix == "aiactions" ? all->actions : all->conditions;
            const auto it = names.find(id);
            if (it == names.end()) return std::nullopt;
            return ScriptThing{"script", it->second, id};
        }
        if (prefix == "ware" || prefix == "macro") {
            const auto wares = library("libraries/wares.xml"), places = library("libraries/mapdefaults.xml");
            pugi::xml_node row;
            if (wares) {
                if (prefix == "ware") row = wares->document_element().find_child_by_attribute("ware", "id", id.c_str());
                else
                    row = wares->document_element().find_child([&](const pugi::xml_node& w) {
                        return std::string_view(w.name()) == "ware" && lower(w.child("component").attribute("ref").value()) == id;
                    });
            }
            if (row) {
                for (auto& k : entity_kinds())
                    if (!k.lookup && k.file == "libraries/wares.xml" && k.accept && k.accept(row))
                        return ScriptThing{k.id, row.attribute("id").value(), words(row.attribute("name").value())};
                return ScriptThing{{}, id, words(row.attribute("name").value())};
            }
            if (prefix == "ware") return std::nullopt;
            if (places)
                for (auto& kind : {"sector", "cluster"})
                    if (auto k = find_entity_kind(kind))
                        for (auto d : places->document_element().children("dataset"))
                            if (lower(d.attribute("macro").value()) == id && (!k->accept || k->accept(d)))
                                return ScriptThing{kind, d.attribute("macro").value(), words(d.child("properties").child("identification").attribute("name").value())};
            if (auto people = library("libraries/character_macros.xml"))
                for (auto m : people->document_element().children("macro"))
                    if (lower(m.attribute("name").value()) == id) {
                        std::string name = id.starts_with("character_") ? id.substr(10) : id;
                        if (name.ends_with("_macro")) name.resize(name.size() - 6);
                        return ScriptThing{"character", m.attribute("name").value(), readable_name(name)};
                    }
            return std::nullopt;
        }
        for (auto& [kind, p] : kPrefixes) {
            if (prefix != p || prefix == "macro") continue;
            auto k = find_entity_kind(kind);
            auto doc = k ? library(k->file) : nullptr;
            if (!doc || (prefix == "faction" && id == "player")) continue;
            for (auto& x : doc->select_nodes(k->rows.c_str())) {
                const auto row = x.node();
                if (id != row.attribute(k->id_attribute.c_str()).value() || (k->accept && !k->accept(row))) continue;
                auto name = k->name.empty() ? std::string() : words(get_path(row, k->name).value_or(""));
                return ScriptThing{k->lookup ? std::string() : k->id, id, name.empty() ? readable_name(id) : name};
            }
        }
        return std::nullopt;
    };
    auto found = look();
    if (found && found->name.empty()) found->name = found->id;
    std::lock_guard lock(mutex_);
    return things_.emplace(std::pair(key, lang), std::move(found)).first->second;
}

std::vector<std::string> ScriptStore::keys_of(std::string_view kind, std::string_view id, std::string* macro) const {
    std::vector<std::string> keys;
    if (kind == "text") return {std::string(id)};
    if (kind == "character") return {"macro." + lower(id)};
    if (kind == "script") {
        const auto path = normalize_path(id);
        if (is_ai(path)) {
            if (!is_script(path)) return keys;
            const auto s = scan(path);
            keys.push_back("aiscript." + s->name);
            for (auto& [names, prefix] : {std::pair(&s->handlers, "aihandler."), {&s->actions, "aiactions."}, {&s->conditions, "aiconditions."}, {&s->orders, "aiorder."}})
                for (auto& name : *names) keys.push_back(prefix + name);
            return keys;
        }
        const auto name = missions_->script_name(path);
        return name.empty() ? keys : std::vector{"md." + name};
    }
    auto k = find_entity_kind(kind);
    if (!k) return keys;
    if (k->file == "libraries/wares.xml") {
        keys.push_back("ware." + std::string(id));
        for (const bool now : {true, false}) {  // (one the project has removed: as the game has it)
            if (!(now ? game_ : base_)->find(k->file)) continue;
            const auto wares = missions_->document(k->file, now);
            const auto row = wares->document_element().find_child_by_attribute("ware", "id", std::string(id).c_str());
            if (!row) continue;
            if (std::string ref = row.child("component").attribute("ref").value(); !ref.empty()) {
                keys.push_back("macro." + lower(ref));
                *macro = ref;
            }
            break;
        }
        return keys;
    }
    for (auto& [name, prefix] : kPrefixes)
        if (kind == name) keys.push_back(std::string(prefix) + "." + (std::string_view(prefix) == "macro" ? lower(id) : std::string(id)));
    return keys;
}

// --- the index --------------------------------------------------------------------------------------------------------

std::shared_ptr<const ScriptScan> ScriptStore::scan(const std::string& path) const {
    const bool mine = touched(path);
    if (!mine) {
        std::lock_guard lock(cache_->mutex);
        if (auto it = cache_->scans.find(path); it != cache_->scans.end()) return it->second;
    }
    auto s = std::make_shared<ScriptScan>();
    try {
        const auto doc = (mine ? *game_ : *base_).merge_xml(path).doc;
        const auto root = doc->document_element();
        s->name = root.attribute("name").value();
        collect(root, *s);
    } catch (const std::exception&) {
        // a script that cannot be read names nothing; `verify` reports it
    }
    if (mine) return s;
    std::lock_guard lock(cache_->mutex);
    return cache_->scans.emplace(path, std::move(s)).first->second;
}

std::shared_ptr<const ScriptStore::Index> ScriptStore::index(bool wait, double* seconds) const {
    {
        std::lock_guard lock(mutex_);
        if (index_) return index_;
    }
    std::unique_lock building(build_mutex_, std::defer_lock);
    if (wait) building.lock();
    else if (!building.try_lock()) return nullptr;
    {
        std::lock_guard lock(mutex_);
        if (index_) return index_;
    }
    const auto began = std::chrono::steady_clock::now();
    std::vector<const std::string*> paths;
    for (auto& [path, vf] : game_->files())
        if (vf.base && (is_md(path) || is_ai(path))) paths.push_back(&path);
    std::vector<std::shared_ptr<const ScriptScan>> scans(paths.size());
    // reading and merging is nearly all of it, and each script stands alone: a few threads for this second
    std::atomic<std::size_t> next = 0;
    auto work = [&] {
        for (std::size_t i; (i = next++) < paths.size();) scans[i] = scan(*paths[i]);
    };
    {
        std::vector<std::jthread> helpers;
        for (unsigned i = 1; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u); ++i) helpers.emplace_back(work);
        work();
    }
    auto out = std::make_shared<Index>();
    for (std::size_t i = 0; i < paths.size(); ++i) {
        auto& kept = *out->scans.emplace(*paths[i], scans[i]).first;
        for (auto& [name, cues] : kept.second->names) out->by_name[name].push_back(&kept.first);
        const bool ai = is_ai(kept.first);
        for (auto& [name, n] : kept.second->elements) out->elements[ai][name] += n;
        if (!ai) continue;
        if (!kept.second->name.empty()) out->scripts.emplace(kept.second->name, kept.first);
        for (auto& [from, to] : {std::pair(&kept.second->handlers, &out->handlers), {&kept.second->actions, &out->actions},
                                 {&kept.second->conditions, &out->conditions}, {&kept.second->orders, &out->orders}})
            for (auto& name : *from) to->emplace(name, kept.first);
    }
    if (seconds) *seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    std::lock_guard lock(mutex_);
    return index_ = std::move(out);
}

std::map<std::string, std::uint32_t> ScriptStore::element_counts(bool ai) const { return index(true)->elements[ai]; }

std::optional<ScriptUses> ScriptStore::uses(std::string_view kind, std::string_view id, int lang, bool wait) const {
    std::string macro;
    const auto keys = keys_of(kind, id, &macro);
    return uses_of(keys, macro, lang, wait);
}

std::optional<std::vector<EntityScriptUse>> scripts_of(const ScriptStore& scripts, const EntityStore& store, std::string_view kind, std::string_view id,
                                                        bool macro_stays, int lang, bool wait) {
    const bool place = kind == "cluster" || kind == "sector";
    std::vector<std::string> keys;
    if (place)
        for (auto& p : map_places(store, id)) keys.push_back("macro." + p);
    auto found = place ? scripts.naming(keys, lang, wait) : scripts.uses(kind, id, lang, wait);
    if (!found) return std::nullopt;
    std::vector<EntityScriptUse> out;
    for (auto& u : found->scripts) {
        if (kind == "script" && u.script.id == normalize_path(id)) continue;  // (its cues name each other)
        const bool lasts = macro_stays && std::all_of(u.keys.begin(), u.keys.end(), [](auto& k) { return k.starts_with("macro."); });
        out.push_back({std::move(u), !lasts});
    }
    return out;
}

std::optional<ScriptUses> ScriptStore::uses_of(const std::vector<std::string>& keys, const std::string& macro, int lang, bool wait) const {
    ScriptUses out;
    const auto all = index(wait, &out.seconds);
    if (!all) return std::nullopt;
    std::map<std::string, ScriptSummary> summaries;
    auto collect_uses = [&](const std::vector<std::string>& names) {
        std::map<std::string, ScriptUse> found;
        for (auto& key : names) {
            auto it = all->by_name.find(key);
            if (it == all->by_name.end()) continue;
            for (auto* path : it->second) {
                auto& use = found[*path];
                use.keys.push_back(key);
                std::map<std::string, std::uint32_t> cues(use.cues.begin(), use.cues.end());
                for (auto& [cue, n] : all->scans.at(*path)->names.at(key)) {
                    cues[cue] += n;
                    use.count += n;
                }
                use.cues.assign(cues.begin(), cues.end());
                use.name = all->scans.at(*path)->name;
            }
        }
        if (!found.empty() && summaries.empty())
            for (auto& s : list(lang)) summaries.emplace(s.id, std::move(s));
        std::vector<ScriptUse> list;
        for (auto& [path, use] : found) {
            use.script = summaries.at(path);
            list.push_back(std::move(use));
        }
        // one's own first, then where it is named most
        std::stable_sort(list.begin(), list.end(), [](auto& a, auto& b) {
            const auto rank = [](const ScriptUse& u) { return u.script.own ? 0 : u.script.modified ? 1 : 2; };
            return std::pair(rank(a), b.count) < std::pair(rank(b), a.count);
        });
        return list;
    };
    out.scripts = collect_uses(keys);
    if (!macro.empty() && class_of_)
        if (const auto cls = class_of_(macro); !cls.empty()) {
            out.class_key = "class." + cls;
            out.by_class = collect_uses({out.class_key});
        }
    return out;
}

// --- the check --------------------------------------------------------------------------------------------------------

std::shared_ptr<const Schema> ScriptStore::schema(bool ai) const {
    {
        std::lock_guard lock(mutex_);
        if (schemas_[ai]) return schemas_[ai];
    }
    auto s = Schema::load(*game_, ai ? "libraries/aiscripts.xsd" : "libraries/md.xsd");
    std::lock_guard lock(mutex_);
    return schemas_[ai] = std::move(s);
}

std::optional<SchemaElement> ScriptStore::describe(const std::vector<std::string>& path, bool ai) const {
    auto e = schema(ai)->describe(path);
    if (!e) return e;
    // names the schema cannot list: those the scripts of the game and the mods have
    auto offer = [&](const char* attribute, std::map<std::string, std::string> Index::*names, bool quoted) {
        for (auto& a : e->attributes) {
            if (a.name != attribute || !a.choices.empty()) continue;
            a.expression = true;
            for (auto& [name, from] : (*index(true)).*names)
                if (!name.empty()) a.choices.push_back({quoted ? "'" + name + "'" : name, {}});
        }
    };
    if (e->name == "run_script" || e->name == "run_interrupt_script") offer("name", &Index::scripts, true);
    else if (e->name == "create_order") offer("id", &Index::orders, true);
    else if (ai && e->name == "handler") offer("ref", &Index::handlers, false);
    else if (ai && e->name == "conditions") offer("ref", &Index::conditions, false);
    else if (ai && (e->name == "actions" || e->name == "include_interrupt_actions")) offer("ref", &Index::actions, false);
    return e;
}

// what the schema of the AI scripts cannot know: names of other scripts' parts, places to go on at
std::vector<std::pair<SchemaProblem, std::string>> ScriptStore::ai_problems(const pugi::xml_document& d) const {
    std::vector<std::pair<SchemaProblem, std::string>> out;
    const auto all = index(true);
    const auto root = d.document_element();
    ScriptScan mine;  // (its own parts count as they stand in the text, not as saved)
    collect(root, mine);
    mine.name = root.attribute("name").value();
    auto say = [&](const pugi::xml_node& n, const char* key, const std::string& what) {
        out.emplace_back(SchemaProblem{{}, std::string(key) + " " + what, key, {what}, n.offset_debug()}, n.name());
    };
    auto quoted = [](std::string_view v) {  // 'x' alone; anything else is computed
        v = trim(v);
        const bool plain = v.size() > 2 && v.front() == '\'' && v.back() == '\'' && v.find('\'', 1) == v.size() - 1;
        return plain ? std::string(v.substr(1, v.size() - 2)) : std::string();
    };
    if (auto reactions = root.child("interrupts").children("handler"); std::distance(reactions.begin(), reactions.end()) > 32)
        say(root.child("interrupts"), L("a script has at most %1 reactions, the game leaves out the others"), "32");
    std::set<std::string> labels, levels;
    for (auto& x : d.select_nodes("//label")) labels.insert(x.node().attribute("name").value());
    for (auto a : root.children("attention"))
        if (const std::string min = a.attribute("min").value(); !levels.insert(min).second) say(a, L("two parts are for the same attention \"%1\""), min);
    for (auto& x : root.select_nodes(".//*")) {
        const auto n = x.node();
        const std::string_view name = n.name();
        const std::string ref = n.attribute("ref").value();
        if (name == "handler" && ref.empty() && !n.child("conditions")) say(n, L("a reaction needs what sets it going (%1)"), "conditions");
        if (name == "label" && std::string_view(n.parent().name()) != "actions") say(n, L("the place \"%1\" lies inside a block: the game does not find it there"), n.attribute("name").value());
        if (name == "handler" && !ref.empty() && !all->handlers.contains(ref) && !mine.handlers.contains(ref)) say(n, L("no script has the reaction \"%1\""), ref);
        if (name == "conditions" && !ref.empty() && !all->conditions.contains(ref) && !mine.conditions.contains(ref)) say(n, L("no script has the conditions \"%1\""), ref);
        if ((name == "include_interrupt_actions" || name == "actions") && !ref.empty() && !all->actions.contains(ref) && !mine.actions.contains(ref))
            say(n, L("no script has the actions \"%1\""), ref);
        if (name == "run_script" || name == "run_interrupt_script")
            if (auto s = quoted(n.attribute("name").value()); !s.empty() && s != mine.name && !all->scripts.contains(s)) say(n, L("there is no AI script \"%1\""), s);
        if (name == "create_order")
            if (auto s = quoted(n.attribute("id").value()); !s.empty() && !all->orders.contains(s) && !mine.orders.contains(s)) say(n, L("there is no order \"%1\""), s);
        if (name == "resume")
            if (const std::string l = n.attribute("label").value(); !l.empty() && !labels.contains(l)) say(n, L("the script has no place \"%1\" to go on at"), l);
    }
    return out;
}

std::vector<ScriptProblem> ScriptStore::problems(const pugi::xml_document* before, const pugi::xml_document& after, std::string_view text, bool known) const {
    // the schema, cues that nobody has, names two cues share: `message` counts them, so a problem that only moved is known
    auto check = [&](const pugi::xml_document& d) {
        std::vector<std::pair<SchemaProblem, std::string>> out;
        const auto root = d.document_element();
        if (!root) return out;
        const bool ai = script::is_ai_root(root);
        for (auto& p : schema(ai)->validate(root)) out.emplace_back(std::move(p), std::string());
        if (ai) {
            for (auto& p : ai_problems(d)) out.push_back(std::move(p));
            return out;
        }
        for (auto& [name, node] : missing_cues(d))
            out.emplace_back(SchemaProblem{{}, "missing cue " + name, L("names the step \"%1\", which is not in this script"), {name}, node.offset_debug()}, node.name());
        std::set<std::string> seen;
        for (auto& x : d.select_nodes("//cue | //library")) {
            const std::string name = x.node().attribute("name").value();
            if (!name.empty() && !seen.insert(name).second)
                out.emplace_back(SchemaProblem{{}, "doubled cue " + name, L("two steps are called \"%1\""), {name}, x.node().offset_debug()}, x.node().name());
        }
        return out;
    };
    std::multiset<std::string> had;
    if (before)
        for (auto& [p, name] : check(*before)) had.insert(p.message);
    const script::Lines lines(text);
    std::vector<ScriptProblem> out;
    for (auto& [p, name] : check(after)) {
        ScriptProblem q;
        if (auto it = had.find(p.message); it != had.end()) {
            had.erase(it);
            q.known = true;
        }
        if (q.known && !known) continue;
        const auto at = p.offset < 0 ? 0 : static_cast<std::size_t>(p.offset);
        q.at = lines.at(at);
        std::size_t end = at;
        while (end < text.size() && (is_word(text[end]) || text[end] == '-' || text[end] == ':')) ++end;
        q.length = std::max<std::uint32_t>(1, lines.units(at, end));
        q.element = !name.empty() ? name : std::string(text.substr(std::min(at, text.size()), end - at));
        // (an element that does not fit is told of its parent)
        if (p.key.starts_with("<%1>")) q.element.clear();
        q.message = std::move(p.key);
        q.args = std::move(p.args);
        out.push_back(std::move(q));
    }
    return out;
}

// --- writing ----------------------------------------------------------------------------------------------------------

EditedFiles ScriptStore::edit(std::string_view id, std::string_view text, std::string_view version, bool force) const {
    const auto path = normalize_path(id);
    if (project_.empty()) throw Error("no project is open");
    const auto now = source(path);
    if (now.version != version) throw MessageError({L("This script has changed since you opened it. Nothing was written."), {}});
    ScriptProblem broken;
    auto doc = script::parse(text, broken);
    if (!doc) throw Error("line " + std::to_string(broken.at.line) + ": " + broken.message);
    const auto root = doc->document_element();
    const std::string wanted = is_ai(path) ? "aiscript" : "mdscript";
    if (root.name() != wanted) throw Error("this script begins with <" + wanted + ">");
    const auto before = missions_->document(path);
    if (std::string_view(before->document_element().attribute("name").value()) != root.attribute("name").value() && !own(path))
        throw Error("the game's script keeps its name: others find it by that");
    if (!force)
        if (auto list = problems(before.get(), *doc, text, false); !list.empty())
            throw Error("line " + std::to_string(list[0].at.line) + ": " + list[0].message);
    EditedFiles files;
    files[path] = std::move(doc);
    return files;
}

EditedFiles ScriptStore::remove(std::string_view id) const { return missions_->remove(id); }

EditedFiles ScriptStore::revert(std::string_view id) const {
    const auto path = normalize_path(id);
    if (!is_script(path)) throw Error(std::string(id) + " does not exist");
    if (own(path)) throw Error("this script is the mod's own file: the game has none to go back to");
    EditedFiles files;
    files[path] = clone(*missions_->document(path, false));
    return files;
}

// --- texts of one's own -----------------------------------------------------------------------------------------------

std::uint32_t ScriptStore::own_page() const {
    // the page write_project_text writes on: the first that only the project has
    if (project_.empty() || game_ == base_) return 0;
    std::set<std::uint32_t> pages;
    const auto file = TextDb::path_for(kEnglish);
    for (auto p : missions_->document(file)->document_element().children("page")) pages.insert(p.attribute("id").as_uint());
    for (auto p : missions_->document(file, false)->document_element().children("page")) pages.erase(p.attribute("id").as_uint());
    return pages.empty() ? 0 : *pages.begin();
}

std::vector<ScriptText> ScriptStore::texts() const {
    std::vector<ScriptText> out;
    const auto page = own_page();
    if (!page) return out;
    std::map<std::uint32_t, ScriptText> rows;
    for (int lang : TextDb::languages(*game_)) {
        const auto file = TextDb::path_for(lang);
        if (!touched(file)) continue;
        for (auto t : missions_->document(file)->document_element().find_child_by_attribute("page", "id", std::to_string(page).c_str()).children("t")) {
            TextDb one;  // (as written, references resolved: what editing it would show)
            const auto id = t.attribute("id").as_uint();
            auto& row = rows[id];
            row.key = {page, id};
            ResolveOptions opt;
            opt.gender_forms = false;
            row.wording[lang] = editable_text(resolve_text(*texts_(lang), direct_text(t), page, opt));
        }
    }
    const auto all = index(true);
    for (auto& [id, row] : rows) {
        const auto key = "{" + std::to_string(page) + "," + std::to_string(id) + "}";
        if (auto it = all->by_name.find(key); it != all->by_name.end())
            for (auto* path : it->second)
                for (auto& [cue, n] : all->scans.at(*path)->names.at(key)) row.used += n;
        out.push_back(std::move(row));
    }
    return out;
}

std::pair<TextKey, EditedFiles> ScriptStore::add_text(std::string_view text, int lang) const {
    if (trim(text).empty()) throw Error("the text is empty");
    DocumentSource source = [this](const std::string& p, bool with_project) { return missions_->document(p, with_project); };
    EditedFiles files;
    const auto ref = write_project_text(files, source, project_, {}, escape_text(text), lang);
    return {*parse_text_ref(ref), std::move(files)};
}

EditedFiles ScriptStore::set_text(TextKey key, std::string_view text, int lang) const {
    if (!key.page || key.page != own_page()) throw Error("this is no text of the mod");
    if (trim(text).empty()) throw Error("the text is empty");
    DocumentSource source = [this](const std::string& p, bool with_project) { return missions_->document(p, with_project); };
    EditedFiles files;
    write_project_text(files, source, project_, "{" + std::to_string(key.page) + "," + std::to_string(key.id) + "}", escape_text(text), lang);
    return files;
}

EditedFiles ScriptStore::remove_text(TextKey key) const {
    if (!key.page || key.page != own_page()) throw Error("this is no text of the mod");
    const auto ref = "{" + std::to_string(key.page) + "," + std::to_string(key.id) + "}";
    if (index(true)->by_name.contains(ref)) throw Error("a script still names this text");
    // (names of wares, sectors ... stand on the same page)
    for (auto& [path, vf] : game_->files())
        if (path.ends_with(".xml") && !path.starts_with("t/") && touched(path) && has(to_string(*missions_->document(path)), ref)) throw Error(path + " still names this text");
    EditedFiles files;
    for (int lang : TextDb::languages(*game_)) {
        const auto file = TextDb::path_for(lang);
        if (!touched(file)) continue;
        auto doc = clone(*missions_->document(file));
        auto page = doc->document_element().find_child_by_attribute("page", "id", std::to_string(key.page).c_str());
        if (auto t = page.find_child_by_attribute("t", "id", std::to_string(key.id).c_str())) {
            page.remove_child(t);
            if (!page.first_child()) doc->document_element().remove_child(page);
            files[file] = std::move(doc);
        }
    }
    return files;
}

}  // namespace x4
