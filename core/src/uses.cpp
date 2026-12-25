// What names an entity: the other direction of the forms' references. The rows of the library files and the macros are read
// once into (what is named) -> (rows that name it); docs/ENTITIES.md, "What hangs on an entity"
#include <algorithm>
#include <atomic>
#include <set>
#include <thread>
#include <unordered_map>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/map_edit.h"

namespace x4 {

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    return out;
}

// Ids are told apart by what they are ids of: "argon" is a faction and a race. All kinds of one file's rows share a space
std::string space_of(const EntityKind& kind) {
    if (kind.file == "libraries/wares.xml" || kind.id_attribute == "ware") return "ware";  // (paints, modifications: by their ware)
    if (kind.id_attribute == "macro" || kind.file == "index/macros.xml" || kind.id == "playercharacter") return "macro";
    for (auto& k : entity_kinds())
        if (k.file == kind.file && k.rows == kind.rows && k.id_attribute == kind.id_attribute) return k.id;
    return kind.id;
}

struct Rule {
    const char *space, *element, *attribute, *file;  // empty element or file: any
};
// what no form has a field for, measured over the game's files: nearly every value there is an id of that space
constexpr Rule kRules[] = {
    {"ware", "", "ware", ""},          {"ware", "", "teamware", ""},      {"ware", "", "paintmod", ""},
    {"ware", "", "clothingmod", ""},   {"ware", "", "scrapware", ""},     {"ware", "wares", "sells", ""},
    {"ware", "wares", "buys", ""},     {"ware", "software", "predecessor", ""}, {"ware", "ware", "ref", "libraries/stock.xml"},
    {"ware", "project", "research", ""}, {"ware", "group", "resource", ""}, {"ware", "nebula", "resources", ""},
    {"ware", "asteroid", "resources", ""}, {"ware", "modification", "paint", ""}, {"ware", "paintmod", "default", ""},
    {"ware", "production", "wares", ""}, {"ware", "maxoffset", "software", ""},
    {"faction", "", "faction", ""},    {"faction", "", "factions", ""},   {"faction", "", "policefaction", ""},
    {"faction", "", "stationfaction", ""}, {"faction", "", "otherfaction", ""}, {"faction", "", "enemy", ""},
    {"faction", "owner", "exact", ""}, {"faction", "owner", "list", ""},  {"faction", "", "owner", ""},
    {"faction", "ware", "illegal", ""}, {"faction", "faction", "ref", ""},
    {"race", "", "race", ""},          {"race", "", "factionrace", ""},   {"race", "", "primaryrace", ""},
    {"race", "race", "ref", ""},       {"race", "", "makerrace", ""},
    {"waregroup", "ware", "group", "libraries/wares.xml"}, {"waregroup", "", "waregroup", ""},
    {"basket", "", "basket", ""},      {"basket", "", "regionbasket", ""}, {"basket", "basket", "ref", ""},
    {"moduleset", "product", "type", "libraries/god.xml"},
    {"moduleplan", "production", "ref", "libraries/modules.xml"},
    {"job", "subordinate", "job", ""},
    {"trafficships", "masstraffic", "ref", ""},
    {"gamestart", "gamestart", "ref", "libraries/god.xml"},
    {"loadout", "loadout", "ref", ""},
    {"stationplan", "", "constructionplan", ""}, {"stationplan", "module", "base", "libraries/modules.xml"},
    {"stationplan", "construction", "ref", ""},
    {"lootbasket", "wares", "ref", "libraries/drops.xml"},
    {"droplist", "drop", "ref", ""},   {"droplist", "rule", "drop", ""},  {"droplist", "drop", "damage", ""},
    {"shipgroup", "ship", "group", ""},
    {"people", "", "people", ""},      {"people", "people", "ref", ""},
    {"role", "crew", "role", ""},      {"role", "person", "role", ""},
    {"roomgroup", "room", "group", "libraries/rooms.xml"},
    {"colour", "mapping", "ref", "libraries/colors.xml"},
};

struct Place {
    std::string space, element, file;
};
using Rules = std::multimap<std::string, Place, std::less<>>;  // by attribute

void from_fields(Rules& rules, const EntityKind& kind, const std::vector<Field>& fields, const std::string& element) {
    for (auto& f : fields) {
        if (f.part) continue;  // (a macro's own values: kRules has those that name something)
        // "production/ware[1]/@ware#2": the last element and the attribute
        std::string last = element, attribute;
        for (std::size_t p = 0; p < f.path.size();) {
            const auto end = std::min(f.path.find('/', p), f.path.size());
            auto step = f.path.substr(p, end - p);
            step = step.substr(0, step.find_first_of("[#"));
            if (step.starts_with('@')) attribute = step.substr(1);
            else if (!step.empty() && step.find_first_of("()*.:") == step.npos) last = step;
            p = end + 1;
        }
        if (f.type == FieldType::Rows) from_fields(rules, kind, f.columns, last);
        const auto to = f.ref.empty() || !f.ref_by.empty() ? nullptr : find_entity_kind(f.ref);
        if (!to || attribute.empty()) continue;
        const auto space = space_of(*to);
        if (space == "macro") continue;  // any attribute that holds a macro's name counts
        rules.emplace(attribute, Place{space, last, kind.file});
    }
}

const Rules& rules() {
    static const Rules all = [] {
        Rules r;
        for (auto& x : kRules) r.emplace(x.attribute, Place{x.space, x.element, x.file});
        for (auto& k : entity_kinds()) {
            const auto row = k.rows.substr(k.rows.rfind('/') + 1);
            for (auto& s : k.sections) from_fields(r, k, s.fields, row == "*" ? "" : row);
        }
        return r;
    }();
    return all;
}

// the libraries that name things without a thing of their own hanging on it: lists for old savegames, pictures, sounds
bool quiet(std::string_view file) {
    static constexpr std::string_view names[] = {"icons", "patchactions", "classcatalog", "scriptproperties", "effects", "material_library", "sound_library",
                                                 "sound_env_library", "particle_effects", "macrohints", "envmapprobes", "stats", "editor", "component", "macro"};
    const auto name = file.substr(file.rfind('/') + 1);
    return std::any_of(std::begin(names), std::end(names), [&](auto n) { return name.substr(0, name.size() - 4) == n; }) || name.starts_with("inputmap") ||
           name.starts_with("config") || name.starts_with("controlschemes") || name.starts_with("fonts") || name.starts_with("material_library");
}

// what is worth a line in the list, and no warning: the game leaves such an entry out and nobody notices
bool minor(std::string_view path) {
    static constexpr std::string_view names[] = {"adsigns", "themes", "missiongroups", "loadoutrules", "objectspawnrules", "objectspawnpoints", "parameters", "diplomacy",
                                                 "chapters", "startmenu", "defaults", "props", "propgroups", "characters", "character_macros", "charactergroups", "rooms",
                                                 "roomgroups", "behaviours", "bodypartgroups", "influenceconfigurations"};
    const auto name = path.substr(path.rfind('/') + 1);
    return path.starts_with("assets/characters/") || std::any_of(std::begin(names), std::end(names), [&](auto n) { return name.substr(0, name.size() - 4) == n; });
}

bool is_macro_file(std::string_view path) { return path.find("/macros/") != path.npos && path.ends_with(".xml"); }

}  // namespace

struct EntityStore::FileUses {
    struct Row {
        const EntityKind* kind = nullptr;  // none: no kind describes it, `id` is what the file calls it
        std::string id;
    };
    std::vector<Row> rows;
    std::unordered_map<std::string, std::vector<std::uint32_t>> named;  // "ware:energycells" -> rows, ascending
};

namespace {

template <class F>
void read_names(const pugi::xml_document& doc, const std::string& path, F&& found) {
    const bool macro_file = is_macro_file(path);
    // "libraries/x.xml" also for a mod's own file that no game file has the name of
    auto walk = [&](auto&& self, pugi::xml_node e) -> void {
        for (auto a : e.attributes()) {
            const std::string_view name = a.name(), value = a.value();
            if (value.empty() || name == "id" || name == "name" || name == "comment") continue;
            const auto [first, last] = rules().equal_range(name);
            const bool by_macro = !macro_file && (name == "macro" || name == "macros" || lower(value).find("_macro") != std::string::npos);
            if (first == last && !by_macro) continue;
            for (std::size_t p = 0; p < value.size();) {  // "[argon, teladi]", "a b", "'ter_defence'"
                const auto end = std::min(value.find_first_of(" ,;[]'\"{}()\t\r\n", p), value.size());
                if (const auto word = value.substr(p, end - p); !word.empty()) {
                    if (by_macro) found(e, "macro:" + lower(word));
                    std::string_view told;
                    for (auto it = first; it != last; ++it) {
                        auto& r = it->second;
                        if ((!r.element.empty() && r.element != e.name()) || (!r.file.empty() && r.file != path) || told == r.space) continue;
                        if (macro_file && r.space == "race" && name == "makerrace") continue;  // (who built it is told by the ware's sellers)
                        found(e, r.space + ":" + std::string(word));
                        told = r.space;
                    }
                }
                p = end + 1;
            }
        }
        for (auto c : e.children())
            if (c.type() == pugi::node_element) self(self, c);
    };
    walk(walk, doc.document_element());
}

}  // namespace

std::shared_ptr<const EntityStore::FileUses> EntityStore::read_uses(const std::string& path) const {
    auto out = std::make_shared<FileUses>();
    std::map<pugi::xml_node, std::uint32_t> row_of;
    // (a file no form shows is read for this alone and not kept: the macros are thousands)
    const bool kept = std::any_of(entity_kinds().begin(), entity_kinds().end(), [&](auto& k) { return k.file == path; });
    const auto doc = !kept ? std::shared_ptr<const pugi::xml_document>(game_->merge_xml(path).doc) : document(path);
    if (is_macro_file(path)) {
        for (auto m : doc->document_element().children("macro")) {
            row_of.emplace(m, static_cast<std::uint32_t>(out->rows.size()));
            out->rows.push_back({nullptr, m.attribute("name").value()});
        }
    } else {
        for (const bool lookup : {false, true})  // a row has its page's kind, if there is one
            for (auto& k : entity_kinds()) {
                if (k.lookup != lookup || k.file != path || k.id == "blueprint") continue;  // (nearly any ware is one)
                for (auto& n : doc->select_nodes(k.rows.c_str())) {
                    const std::string id = n.node().attribute(k.id_attribute.c_str()).value();
                    if (id.empty() || row_of.contains(n.node()) || (k.accept && !k.accept(n.node()))) continue;
                    row_of.emplace(n.node(), static_cast<std::uint32_t>(out->rows.size()));
                    out->rows.push_back({&k, id});
                }
            }
    }
    // the elements that come and go with an entity do not hang on it
    std::map<pugi::xml_node, std::string> companions;
    for (auto& k : entity_kinds())
        for (auto& c : k.companions)
            if (c.file == path)
                for (auto& n : doc->select_nodes(c.elements.c_str())) companions.emplace(n.node(), space_of(k) + ":" + n.node().attribute(c.attribute.c_str()).value());
    read_names(*doc, path, [&](pugi::xml_node e, const std::string& key) {
        if (auto c = companions.find(e); c != companions.end() && c->second == key) return;
        auto n = e;
        pugi::xml_node top = e;
        while (n && !row_of.contains(n)) {
            if (n.parent() && n.parent() != doc->document_element() && n.parent().type() == pugi::node_element) top = n.parent();
            n = n.parent();
        }
        if (!n) {  // no kind has it: the outermost element with a name
            for (n = e; n.parent() && n.parent() != doc->document_element(); n = n.parent())
                if (*n.attribute("id").value() || *n.attribute("name").value()) top = n;
            n = top;
            const auto* id = n.attribute("id").value();
            const auto* name = n.attribute("name").value();
            row_of.emplace(n, static_cast<std::uint32_t>(out->rows.size()));
            out->rows.push_back({nullptr, *id ? id : *name && *name != '{' ? name : n.name()});
        }
        auto& list = out->named[key];
        if (const auto row = row_of.at(n); list.empty() || list.back() != row) list.push_back(row);
    });
    if (out->named.empty()) out->rows.clear();
    return out;
}

std::shared_ptr<const EntityStore::UsesIndex> EntityStore::uses_index() const {
    std::lock_guard building(uses_mutex_);  // (one reads them, the others wait for it)
    if (uses_) return uses_;
    std::vector<std::string> paths;
    for (auto& [path, file] : game_->files())
        if ((path.starts_with("libraries/") && path.ends_with(".xml") && !quiet(path)) || is_macro_file(path)) paths.push_back(path);
    auto index = std::make_shared<UsesIndex>();
    index->files = std::move(known_uses_);
    known_uses_.clear();
    std::vector<std::shared_ptr<const FileUses>> read(paths.size());
    std::atomic<std::size_t> next = 0;
    auto work = [&] {
        for (std::size_t i; (i = next++) < paths.size();) {
            if (index->files.contains(paths[i])) continue;
            try {
                read[i] = read_uses(paths[i]);
            } catch (const Error&) {  // (a file that cannot be read is told by the mod check)
                read[i] = std::make_shared<FileUses>();
            }
        }
    };
    {
        std::vector<std::jthread> helpers;
        for (unsigned i = 1; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); ++i) helpers.emplace_back(work);
        work();
    }
    for (std::size_t i = 0; i < paths.size(); ++i)
        if (read[i]) index->files.emplace(paths[i], std::move(read[i]));
    // whose macro it is
    if (game_->find("libraries/wares.xml"))
        for (const bool lookup : {false, true})
            for (auto& k : entity_kinds())
                if (k.lookup == lookup && k.file == "libraries/wares.xml" && k.id != "blueprint")
                    for (auto row : document(k.file)->document_element().children("ware"))
                        if (const auto ref = row.child("component").attribute("ref"); ref && (!k.accept || k.accept(row)))
                            index->by_macro.emplace(lower(ref.value()), std::pair(&k, std::string(row.attribute("id").value())));
    return uses_ = index;
}

EntityUses EntityStore::uses(std::string_view kind_id, std::string_view id, int lang) const {
    EntityUses out;
    const auto kind = find_entity_kind(kind_id);
    const std::string space = kind ? space_of(*kind) : kind_id == "character" ? "macro" : "";
    if (space.empty()) return out;
    std::vector<std::string> keys = {space + ":" + (space == "macro" ? lower(id) : std::string(id))}, macro_keys;
    std::set<std::string> own_macros;
    if (kind && (kind->id == "cluster" || kind->id == "sector")) {
        for (auto& p : map_places(*this, id)) {
            own_macros.insert(p);
            if ("macro:" + p != keys[0]) keys.push_back("macro:" + p);
        }
    }
    if (kind && space == "ware" && game_->find("libraries/wares.xml")) {
        // (gone already: as the game has it)
        auto wares = document("libraries/wares.xml");
        auto row = wares->document_element().find_child_by_attribute("ware", "id", std::string(id).c_str());
        if (!row && base_->find("libraries/wares.xml")) {
            wares = document("libraries/wares.xml", false);
            row = wares->document_element().find_child_by_attribute("ware", "id", std::string(id).c_str());
        }
        if (const std::string macro = row.child("component").attribute("ref").value(); !macro.empty()) {
            macro_keys.push_back("macro:" + lower(macro));
            own_macros.insert(lower(macro));
            const auto m = index_->macros.resolve(macro);
            // the project's own macro goes with its ware; the game's stays, and so does what names it
            out.macro_stays = m && !own_file(m->path);
        }
    }
    const auto index = uses_index();
    std::map<std::pair<std::string, std::string>, std::size_t> seen;
    auto collect = [&](const std::string& key, bool by_macro) {
        for (auto& [path, file] : index->files) {
            const auto it = file->named.find(key);
            if (it == file->named.end()) continue;
            for (const auto n : it->second) {
                auto k = file->rows[n].kind;
                auto who = file->rows[n].id;
                if (is_macro_file(path)) {
                    if (own_macros.contains(lower(who))) continue;
                    if (auto of = index->by_macro.find(lower(who)); of != index->by_macro.end()) k = of->second.first, who = of->second.second;
                }
                // itself: the row, or the ware that a paint or a modification is
                if (k && who == id && space_of(*k) == space) continue;
                if (space == "macro" && k && own_macros.contains(lower(who))) continue;
                const auto [at, fresh] = seen.try_emplace({k ? k->id : path, who}, out.uses.size());
                if (!fresh) {
                    if (!by_macro) out.uses[at->second].by_macro = false;
                    continue;
                }
                out.uses.push_back({k ? k->id : "", who, who, path, by_macro, k && !k->lookup, !(k && !k->lookup) && minor(path)});
            }
        }
    };
    for (auto& key : keys) collect(key, false);
    for (auto& key : macro_keys) collect(key, true);
    for (auto& u : out.uses)
        if (auto k = u.kind.empty() ? nullptr : find_entity_kind(u.kind))
            if (auto row = find_row(*document(k->file), *k, u.id)) u.name = name_of(*k, row, lang);
    // by kind as the navigator has them, what no kind describes last
    std::map<std::string, std::size_t> rank;
    for (auto& k : entity_kinds()) rank.emplace(k.id, rank.size());
    rank.emplace("", rank.size());
    std::stable_sort(out.uses.begin(), out.uses.end(), [&](auto& a, auto& b) {
        const auto ra = rank.at(a.kind), rb = rank.at(b.kind);
        return ra != rb ? ra < rb : a.name < b.name;
    });
    return out;
}

}  // namespace x4
