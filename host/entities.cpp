#include "entities.h"

#include <cmath>
#include <set>

#include "json_text.h"
#include "map.h"
#include "models.h"
#include "x4/in_save.h"
#include "x4/base64.h"
#include "x4/effect.h"
#include "x4/entity.h"
#include "x4/voice.h"
#include "x4/faction.h"
#include "x4/diplomacy_event.h"
#include "x4/terraform_world.h"
#include "x4/error.h"
#include "x4/map_edit.h"
#include "x4/model.h"
#include "x4/report.h"
#include "x4/station.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"

namespace x4host {

using nlohmann::json;

namespace {

std::string cluster_file(const x4::EntityStore& store, const std::string& cluster) {
    const auto m = store.index().macros.resolve(cluster);
    return m && m->exists ? m->path : std::string();
}

const char* type_name(x4::FieldType t) {
    switch (t) {
        case x4::FieldType::Text: return "text";
        case x4::FieldType::Name: return "name";
        case x4::FieldType::Number: return "number";
        case x4::FieldType::Integer: return "integer";
        case x4::FieldType::Bool: return "bool";
        case x4::FieldType::Choice: return "choice";
        case x4::FieldType::Ref: return "ref";
        case x4::FieldType::Tags: return "tags";
        default: return "rows";
    }
}

json reach_json(const x4::SaveReach& r) { return {{"reach", x4::in_save_name(r.reach)}, {"why", r.why}}; }

json field_json(const x4::Field& f, int game, const x4::EntityStore& store, int lang) {
    json j = {{"key", f.key}, {"label", f.label}, {"type", type_name(f.type)}};
    if (!f.unit.empty()) j["unit"] = f.unit;
    if (!f.ref.empty()) j["ref"] = f.ref;
    if (!f.ref_by.empty()) j["refByMacro"] = true;
    if (!f.twins.empty()) j["twins"] = f.twins;
    if (!f.help.empty()) j["help"] = f.help;
    if (f.readonly) j["readonly"] = true;
    if (f.standing) j["standing"] = true;
    if (f.percent) j["percent"] = true;
    if (f.bar) j["bar"] = true;
    if (f.ungrouped) j["ungrouped"] = true;
    if (f.optional) j["optional"] = true;
    if (f.spoken) j["spoken"] = true;
    if (f.share) j["share"] = true;
    if (f.zero_no_limit) j["zeroNoLimit"] = true;
    if (f.if_there || (f.until && game > f.until)) j["ifThere"] = true;
    if (f.repeats) j["repeats"] = true;
    if (f.fixed_rows) j["fixedRows"] = true;
    if (!f.own_rows.empty()) j["ownRows"] = f.own_rows;
    if (f.quoted) j["quoted"] = true;
    if (!f.fallback.empty()) j["fallback"] = f.fallback;
    if (f.bracketed) j["bracketed"] = true;
    if (std::isfinite(f.min)) j["min"] = f.min;
    if (std::isfinite(f.max)) j["max"] = f.max;
    // where the value is, for the "game field" line of the tooltip
    j["path"] = f.path.substr(0, f.path.find('#'));
    for (auto& c : store.choices(f, lang)) {
        j["choices"].push_back({{"value", c.value}, {"label", c.label}});
        if (!c.group.empty()) j["choices"].back()["group"] = c.group;
    }
    for (auto& c : f.columns) j["columns"].push_back(field_json(c, game, store, lang));
    return j;
}

json kind_json(const x4::EntityKind& k, int game, const x4::EntityStore& store, int lang) {
    const auto whole = x4::in_save(k.id);
    json sections = json::array();
    for (auto& s : k.sections) {
        if (game && s.since > game) continue;
        json fields = json::array();
        for (auto& f : s.fields)
            if (!game || f.since <= game) {
                fields.push_back(field_json(f, game, store, lang));
                if (auto r = x4::in_save(k.id, f.key); r.reach != whole.reach || r.why != whole.why) fields.back()["inSave"] = reach_json(r);
            }
        sections.push_back({{"id", s.id}, {"label", s.label}, {"widget", s.widget}, {"fields", fields}});
    }
    json j = {{"id", k.id}, {"label", k.label}, {"plural", k.plural}, {"area", k.area}, {"glyph", k.glyph},
              {"macro", !k.macro_ref.empty()}, {"compare", k.compare}, {"sections", sections}, {"inSave", reach_json(whole)}};
    if (k.lookup) j["lookup"] = true;
    if (k.no_copy) j["noCopy"] = true;
    if (k.no_remove) j["noRemove"] = true;
    if (!k.only.empty()) j["only"] = k.only;
    if (!k.under.empty()) j["under"] = k.under;
    if (!k.blank.empty()) j["canCreate"] = true;
    return j;
}

json value_json(const x4::EntityValue& v) {
    json j = {{"present", v.present}, {"text", v.text}};
    if (!v.display.empty()) j["display"] = v.display;
    if (v.nowhere) j["nowhere"] = true;
    if (!v.source.empty()) j["source"] = v.source;
    if (!v.rows.empty()) {
        j["rows"] = json::array();
        for (auto& row : v.rows) {
            json r = json::object();
            for (auto& [k, c] : row) r[k] = value_json(c);
            j["rows"].push_back(r);
        }
    }
    return j;
}

// a table's cell: null, the text alone, or both where the player reads something else
json cell_json(const x4::EntityValue& v) {
    if (!v.present) return nullptr;
    if (v.display.empty()) return v.text;
    json j = {{"text", v.text}, {"display", v.display}};
    if (!v.source.empty()) j["source"] = v.source;
    return j;
}

x4::EntityValue value_from(const json& j, int depth = 0) {
    x4::EntityValue v;
    if (depth > 4 || !j.is_object()) throw x4::Error("bad value");
    v.text = j.value("text", std::string());
    v.display = j.value("display", std::string());
    v.from = j.value("from", std::string());
    if (auto rows = j.find("rows"); rows != j.end() && rows->is_array())
        for (auto& row : *rows) {
            std::map<std::string, x4::EntityValue> cells;
            for (auto& [k, c] : row.items()) cells[k] = value_from(c, depth + 1);
            v.rows.push_back(std::move(cells));
        }
    if (auto voice = j.find("voice"); voice != j.end() && voice->is_object())
        for (auto& [lang, sound] : voice->items()) {
            const int l = lang.empty() || lang.size() > 3 || lang.find_first_not_of("0123456789") != std::string::npos ? -1 : std::stoi(lang);
            if (l < 0 || !sound.is_string()) throw x4::Error("bad recording");
            v.voice[l] = x4::from_base64(sound.get_ref<const std::string&>());
        }
    v.present = !v.text.empty() || !v.rows.empty();
    return v;
}

bool has_places(const std::string& kind) { return kind == "sector" || kind == "cluster"; }
// a form's changes; `base`: the lists among them as they were when it began (EntityChange::base)
std::vector<x4::EntityChange> changes_from(const json& item) {
    std::vector<x4::EntityChange> out;
    const auto base = item.value("base", json::object());
    for (auto& [key, v] : item.value("changes", json::object()).items()) {
        if (key == "places" && has_places(item.value("kind", std::string()))) continue;  // (places_from)
        out.push_back({key, value_from(v), {}});
        if (base.is_object() && base.contains(key) && base[key].contains("rows")) out.back().base = value_from(base[key]);
    }
    return out;
}

json summary_json(const x4::EntitySummary& s) {
    json j = {{"id", s.id}, {"name", s.name}};
    if (!s.group.empty()) j["group"] = s.group;
    if (!s.group_name.empty()) j["groupName"] = s.group_name;
    if (!s.icon.empty()) j["icon"] = s.icon;
    if (s.modified) j["modified"] = true;
    if (s.added) j["added"] = true;
    if (!s.macro.empty()) j["macro"] = s.macro;
    if (!s.kind.empty()) j["kind"] = s.kind;
    if (!s.source.empty()) j["source"] = s.source;
    return j;
}

// a sector's page saves what it changed in the view from above along with the values: no field, as it stands in other files
// (a cluster's page its superhighways, a sector's what stands in it)
x4::EditedFiles arrange(const x4::EntityStore& store, std::string_view kind, const std::string& id, const json& changes, x4::EditedFiles start) {
    return kind == "cluster" ? arrange_cluster(store, id, changes, std::move(start)) : arrange_sector(store, id, changes, std::move(start));
}
json places_from(const json& item) {
    const auto changes = item.value("changes", json::object());
    if (!has_places(item.value("kind", std::string())) || !changes.contains("places")) return nullptr;
    const auto places = json::parse(changes["places"].value("text", std::string()), nullptr, false);
    return places.is_object() ? places : json(nullptr);
}

const x4::EntityKind& kind_of(const json& params) {
    auto id = params.value("kind", std::string());
    auto k = x4::find_entity_kind(id);
    if (!k) throw x4::Error("unknown kind " + id);
    return *k;
}

}  // namespace

json changes_json(const std::vector<x4::ProjectChange>& changes) {
    json out = json::array();
    for (auto& c : changes) {
        json j = {{"kind", c.kind}, {"id", c.id}, {"name", c.name}, {"path", c.path}, {"field", c.field},
                  {"label", c.label}, {"action", c.action}, {"before", c.before}, {"after", c.after}};
        if (!c.kind.empty()) j["inSave"] = reach_json(x4::in_save(c.kind, c.field, c.action));
        if (!c.where.empty()) j["where"] = c.where;
        if (c.kind == "highway") j["target"] = c.target;  // (its sector: the page that shows it)
        out.push_back(std::move(j));
    }
    return out;
}

json handle_entity(const x4::EntityStore& store, const WriteFiles& write, const std::string& method, const json& params) {
    const int lang = params.value("lang", x4::kEnglish);
    if (method == "pad.points" || method == "pad.save") {  // of a landing pad, for all ships that have it
        const auto pad = params.value("macro", std::string());
        // null: a tab may still show a pad of the mod that was open before
        if (method == "pad.points" && !store.has_pad(pad)) return nullptr;
        auto p = store.pad_points(pad);
        if (method == "pad.points") return {{"line", p.line}, {"leave", p.leave}, {"path", p.path}};
        const auto changes = params.value("changes", json::object());
        for (auto [key, to] : {std::pair("line", &p.line), std::pair("leave", &p.leave), std::pair("path", &p.path)})
            if (changes.contains(key)) *to = value_from(changes[key]).text;
        return write(store.edit_pad(pad, p));
    }
    if (method == "entity.factionTemplates") {
        json out = json::array();
        for (auto& f : x4::faction_templates(store, lang)) out.push_back({{"id", f.id}, {"name", f.name}, {"stations", f.stations}, {"factories", f.factories}, {"jobs", f.jobs}});
        return out;
    }
    if (method == "entity.addFaction") {
        x4::NewFaction what{params.value("newId", std::string()), params.value("name", std::string()), params.value("prefix", std::string()), params.value("description", std::string()),
                            params.value("like", std::string()), params.value("sectors", std::vector<std::string>())};
        if (const auto c = params.value("colour", std::vector<int>()); c.size() == 3) what.r = c[0], what.g = c[1], what.b = c[2];
        what.strength = params.value("strength", what.strength);
        if (const auto s = params.find("stations"); s != params.end()) {
            what.stations.emplace();
            for (auto& one : *s) what.stations->push_back({one.value("kind", std::string()), one.value("sector", std::string())});
        }
        const auto made = x4::add_faction(store, what, lang);
        return {{"files", write(made.files)}, {"ships", made.ships}, {"stations", made.stations}, {"factories", made.factories}, {"jobs", made.jobs}};
    }
    if (method == "entity.addJob") {
        x4::NewJob what{params.value("newId", std::string()), params.value("name", std::string()), params.value("faction", std::string()), params.value("task", std::string()),
                        params.value("size", std::string()), params.value("ship", std::string()), params.value("sector", std::string()), params.value("count", 5)};
        return write(x4::add_job(store, what, lang));
    }
    if (method == "entity.eventMoods") return x4::event_moods(store);
    if (method == "entity.addEvent")
        return write(x4::add_event(store, {params.value("newId", std::string()), params.value("name", std::string()), params.value("description", std::string()), params.value("like", std::string())}, lang));
    if (method == "entity.addAnswer") {
        std::string made;
        write(x4::add_answer(store, {params.value("event", std::string()), params.value("name", std::string()), params.value("description", std::string())}, lang, &made));
        return {{"id", made}};
    }
    if (method == "entity.worldPlaces") {
        json out = json::array();
        for (auto& c : x4::world_places(store, lang)) {
            json planets = json::array();
            for (auto& p : c.planets) planets.push_back({{"part", p.part}, {"name", p.name}, {"changes", p.changes}});
            out.push_back({{"cluster", c.cluster}, {"name", c.name}, {"planets", std::move(planets)}});
        }
        return out;
    }
    if (method == "entity.addWorld")
        return write(x4::add_world(store, {params.value("newId", std::string()), params.value("name", std::string()), params.value("description", std::string()), params.value("cluster", std::string()),
                                           params.value("part", std::string()), params.value("like", std::string()), params.value("goal", std::string()), params.value("people", std::int64_t{0}),
                                           params.value("reward", std::int64_t{0})}, lang));
    if (method == "entity.buildable") {
        json out = json::array();
        for (auto& c : x4::ship_buildable(store, params.value("id", std::string()), lang)) out.push_back({{"id", c.id}, {"state", c.state == x4::BuildCheck::Yes ? "yes" : c.state == x4::BuildCheck::No ? "no" : "look"}, {"message", message_json(c.message)}});
        return out;
    }
    if (method == "entity.kinds") {
        json out = json::array();
        // what this version of the game has; 0: unknown, everything
        const int game = std::atoi(store.game().game_version().c_str());
        for (auto& k : x4::entity_kinds())
            if (!game || (k.since <= game && (!k.until || game <= k.until))) out.push_back(kind_json(k, game, store, lang));
        return out;
    }
    if (method == "entity.jobShips") {
        // the ships a job's selection can spawn, with their pages: {faction, tags, size} as the form has them
        auto ships = store.document("libraries/ships.xml"), groups = store.document("libraries/shipgroups.xml");
        if (!ships || !groups) return json::array();
        std::map<std::string, const x4::EntitySummary*> by_macro;
        const auto list = store.list(*x4::find_entity_kind("ship"), lang);
        for (auto& s : list) by_macro.emplace(x4::normalize_path(s.macro), &s);
        std::map<std::string, json> out;  // by macro: one line however many groups name it
        for (auto& j : x4::job_ships(*ships, *groups, params.value("faction", std::string()), params.value("tags", std::string()),
                                     params.value("size", std::string()))) {
            auto key = x4::normalize_path(j.macro);
            auto [it, fresh] = out.try_emplace(key, json{{"macro", j.macro}, {"weight", 0}, {"groups", json::array()}});
            it->second["weight"] = it->second["weight"].get<int>() + j.weight;
            it->second["groups"].push_back(j.entry);
            if (auto s = by_macro.find(key); s != by_macro.end() && fresh) it->second["ship"] = summary_json(*s->second);
        }
        json result = json::array();
        for (auto& [k, v] : out) result.push_back(std::move(v));
        return result;
    }
    if (method == "entity.orders") {  // the tasks ships can have and their settings (aiscripts)
        json out = json::object();
        for (auto& o : *store.orders()) {
            json settings = json::array();
            for (auto& p : o.params) {
                json s = {{"name", p.name}, {"type", p.type}};
                if (!p.text.empty()) s["text"] = store.readable(p.text, lang);
                if (!p.comment.empty()) s["comment"] = p.comment;
                if (!p.fallback.empty()) s["fallback"] = p.fallback;
                if (p.min) s["min"] = *p.min;
                if (p.max) s["max"] = *p.max;
                settings.push_back(s);
            }
            out[o.id] = {{"name", store.readable(o.name, lang)}, {"settings", settings}};
        }
        return out;
    }
    if (method == "entity.saveMany") {
        std::vector<x4::EntityEdit> edits;
        std::vector<std::tuple<std::string, std::string, json>> places;
        for (auto& item : params.value("items", json::array())) {
            x4::EntityEdit e{&kind_of(item), item.value("id", std::string()), {}};
            e.changes = changes_from(item);
            if (auto p = places_from(item); !p.is_null()) places.emplace_back(e.kind->id, e.id, std::move(p));
            if (!e.changes.empty()) edits.push_back(std::move(e));
        }
        if (edits.empty() && places.empty()) return json::array();
        auto files = edits.empty() ? x4::EditedFiles{} : store.edit(edits, lang);
        for (auto& [k, place, p] : places) files = arrange(store, k, place, p, std::move(files));
        return write(files);
    }
    if (method == "entity.research") {
        // the research tree in one answer: what each needs, costs and opens (the wares whose blueprint asks for it)
        auto& research = *x4::find_entity_kind("research");
        std::map<std::string, json> unlocks;
        for (auto id : {"module", "ware"}) {
            auto& other = *x4::find_entity_kind(id);
            const auto doc = store.document(other.file);
            std::map<std::string_view, std::vector<std::string>> asks;
            for (auto n : doc->select_nodes("/wares/ware/research/research/ware"))
                asks[n.node().parent().parent().parent().attribute("id").value()].push_back(n.node().attribute("ware").value());
            for (auto& s : store.list(other, lang))
                if (auto it = asks.find(s.id); it != asks.end())
                    for (auto& need : it->second) unlocks[need].push_back({{"kind", id}, {"id", s.id}, {"name", s.name}});
        }
        json out = json::array();
        for (auto& s : store.list(research, lang)) {
            auto d = store.read(research, s.id, lang);
            if (!d) continue;
            auto text = [&](const char* key) { return d->values[key].text; };
            json cost = json::array();
            for (auto& row : d->values["cost"].rows) {
                auto& ware = row["ware"];
                cost.push_back({{"id", ware.text}, {"name", ware.display.empty() ? ware.text : ware.display}, {"amount", std::atoi(row["amount"].text.c_str())}});
            }
            const auto tags = " " + text("tags") + " ";
            out.push_back({{"summary", summary_json(s)}, {"time", std::atof(text("time").c_str())},
                           {"place", text("place").empty() ? json() : json(std::atoi(text("place").c_str()))},
                           {"mission", tags.find(" missiononly ") != tags.npos}, {"hidden", tags.find(" hidden ") != tags.npos},
                           {"needs", value_json(d->values["needs"])}, {"cost", cost},
                           {"unlocks", unlocks.contains(s.id) ? unlocks[s.id] : json::array()}});
        }
        return out;
    }
    auto& kind = kind_of(params);
    if (method == "entity.table") {
        const auto t = store.table(kind, params.value("fields", std::vector<std::string>()), lang);
        json fields = json::array(), rows = json::array();
        for (auto f : t.fields) fields.push_back(f->key);
        for (auto& r : t.rows) {
            json values = json::array(), game = json::object();  // game: what differs, by column; none at all for a new one
            for (std::size_t i = 0; i < r.values.size(); ++i) {
                values.push_back(cell_json(r.values[i]));
                if (!r.game.empty() && !(r.game[i] == r.values[i])) game[std::to_string(i)] = cell_json(r.game[i]);
            }
            json row = {{"summary", summary_json(r.summary)}, {"values", values}};
            if (!game.empty()) row["game"] = game;
            rows.push_back(std::move(row));
        }
        return {{"fields", fields}, {"rows", rows}};
    }
    const auto id = params.value("id", std::string());
    if (method == "entity.texts") {
        // one text field in every language the game has: what the player reads there (empty when it has no wording)
        auto d = store.read(kind, id, lang);
        if (!d) return nullptr;
        const auto key = params.value("key", std::string());
        auto v = d->values.find(key);
        const std::string raw = v == d->values.end() ? std::string() : v->second.text;
        json out = json::array();
        for (int l : x4::TextDb::languages(store.base())) {
            auto text = raw.empty() ? std::string() : store.readable(raw, l);
            if (text.starts_with("=ReadText")) text.clear();
            out.push_back({{"lang", l}, {"text", text}});
        }
        return out;
    }
    if (method == "entity.list") {
        json out = json::array();
        for (auto& s : store.list(kind, lang)) out.push_back(summary_json(s));
        return out;
    }
    if (method == "entity.removed") {
        json out = json::array();
        for (auto& s : store.removed(kind, lang)) out.push_back(summary_json(s));
        return out;
    }
    if (method == "entity.get") {
        auto d = store.read(kind, id, lang);
        if (!d) return nullptr;
        json values = json::object(), game = json::object();
        for (auto& [k, v] : d->values) values[k] = value_json(v);
        for (auto& [k, v] : d->game_values) game[k] = value_json(v);
        json same = json::array();
        for (auto& s : store.same_shot(kind, id, lang)) same.push_back({{"id", s.id}, {"name", s.name}});
        return {{"sameShot", same}, {"summary", summary_json(d->summary)}, {"description", d->description}, {"macro", d->macro},
                {"macroPath", d->macro_path}, {"path", kind.file}, {"values", values}, {"game", game}};
    }
    if (method == "entity.motions") {
        // how the ship's parts would go with these rows, before anything is saved
        const auto d = store.read(kind, id, lang);
        if (!d) throw x4::Error("no " + kind.id + " " + id);
        x4::ModelOptions opt;
        opt.moves = true, opt.meshes = false;
        if (auto tracks = store.motion_tracks(kind, id, value_from(params.at("motions")), lang)) opt.tracks.insert(std::move(*tracks));
        const auto m = x4::load_model(store.game(), store.index(), d->macro, opt);
        json parts = json::object(), slots = json::object();
        for (auto& p : m.parts)
            if (!p.moves.empty()) parts[p.name] = moves_json(p.moves);
        for (auto& [slot, moves] : m.slot_moves) slots[slot] = moves_json(moves);
        return {{"parts", std::move(parts)}, {"slots", std::move(slots)}};
    }
    if (method == "entity.effect") {
        // what an effect shows with these changes, before anything is saved
        const auto changes = changes_from(params);
        auto files = changes.empty() ? x4::EditedFiles{} : store.edit(kind, id, changes, lang);
        const auto edited = files.find(kind.file);
        const auto doc = edited != files.end() && edited->second ? nullptr : store.document(kind.file);
        json out = json::array();
        for (auto& l : x4::effect_layers((doc ? *doc : *edited->second).document_element(), id))
            out.push_back({{"macro", l.macro}, {"delay", l.delay}, {"duration", l.duration}, {"fadeout", l.fadeout}, {"scale", l.scale}, {"chance", l.chance}});
        return out;
    }
    if (method == "entity.save" || method == "entity.preview") {
        const auto changes = changes_from(params);
        auto files = changes.empty() ? x4::EditedFiles{} : store.edit(kind, id, changes, lang);
        if (auto p = places_from(params); !p.is_null()) files = arrange(store, kind.id, id, p, std::move(files));
        if (method == "entity.save") return write(files);
        // per file: what the mod already changes of this entity, and what this save adds or takes out
        json out = json::array();
        std::set<std::string> seen;
        for (auto& [path, doc] : files) {
            seen.insert(path);
            json f = {{"path", path}, {"shown", store.exists(path) ? path : ""}, {"mine", store.patch_lines(kind, id, path)}, {"added", ""}, {"taken", json::array()}};
            if (const auto line = x4::recorded_line(path)) f["path"] = "subst/" + x4::voice_path(*line);
            else if (!doc) f["added"] = "";
            else if (path.ends_with(".ani")) {  // no text: its rows that are not the game's say what changes
                const bool own = store.own_file(path);  // (a model of the mod's own changes in its place)
                if (!own) f["path"] = "subst/" + path;
                const auto game = store.document(path, own);
                for (auto m : doc->document_element().children()) {
                    const auto was = game->document_element().find_child_by_attribute("motion", "name", m.attribute("name").value());
                    if (was && x4::xml_equal(m, was)) continue;
                    pugi::xml_document one;
                    one.append_copy(m).remove_attribute("rest");
                    f["added"] = f["added"].get<std::string>() + x4::to_string(one);
                }
            }
            else if (store.own_file(path) || store.project_folder().empty()) f["added"] = x4::to_string(*doc);
            else {
                auto p = x4::project_patch(store.base(), store.project_folder(), path, *doc);
                if (!p.file.empty()) f["path"] = p.file;
                f["added"] = p.fresh;
                f["taken"] = p.taken;
            }
            out.push_back(f);
        }
        auto d = store.read(kind, id, lang);
        for (const std::string& path : {kind.file, d ? d->macro_path : std::string(), d ? d->component_path : std::string(), d ? d->shot_path : std::string(), kind.id == "cluster" ? cluster_file(store, id) : std::string()})
            if (!path.empty() && !seen.contains(path))
                if (auto lines = store.patch_lines(kind, id, path); !lines.empty())
                    out.push_back({{"path", path}, {"shown", path}, {"mine", lines}, {"added", ""}, {"taken", json::array()}});
        return out;
    }
    if (method == "entity.duplicate")
        return write(store.duplicate(kind, id, params.value("newId", std::string()), params.value("name", std::string()), lang,
                                     params.value("without", std::vector<std::string>())));
    if (method == "entity.importPlan") {
        const auto doc = x4::load_xml_file(x4::utf8_path(params.value("file", std::string())));
        const auto plan = x4::known_part_of_plan(*doc, params.value("plan", std::string()), [&](std::string_view m) { return store.index().macros.resolve(m).has_value(); });
        return write(store.create(*x4::find_entity_kind("stationplan"), params.value("newId", std::string()), params.value("name", std::string()), lang, plan->document_element()));
    }
    if (method == "entity.create") return write(store.create(kind, params.value("newId", std::string()), params.value("name", std::string()), lang));
    if (method == "entity.remove") return write(store.remove(kind, id));
    if (method == "entity.revert") {
        // back to the game's own: the row (and the macro) as they are without the project
        auto d = store.read(kind, id, lang);
        if (!d) return write(store.put_back(kind, id));  // the project took it out
        if (d->summary.added) return write(store.remove(kind, id));
        std::vector<x4::EntityChange> changes;
        const auto only = params.value("field", std::string());
        for (auto& [key, v] : d->game_values) {
            auto f = x4::find_field(kind, key);
            if (!f || f->readonly || (!only.empty() && !x4::reverts_with(*f, only)) || d->values[key] == v) continue;
            changes.push_back({key, v});
        }
        auto files = changes.empty() ? x4::EditedFiles{} : store.edit(kind, id, changes, lang);
        if (kind.id == "cluster" && (only.empty() || only == "sky") && x4::sky_changed(store, id)) files = x4::set_sky(store, id, id, std::move(files));
        if (kind.id == "cluster" && (only.empty() || only == "system") && x4::system_changed(store, id)) files = x4::reset_system(store, id, std::move(files));
        if (kind.id == "cluster" && (only.empty() || only == "ways") && !store.own_file(cluster_file(store, id))) files = x4::reset_ways(store, id, std::move(files));
        if (kind.id == "gate") files = x4::reset_gate(store, id, only);
        return files.empty() ? json::array() : write(files);
    }
    throw x4::Error("unknown method " + method);
}

}  // namespace x4host
