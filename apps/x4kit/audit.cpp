// entity --audit: every form field against the game's own data and schemas. A field that refuses or misreads what the game itself writes is
// wrong, and so is one that offers what the game's schema does not know. Reads only.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <sstream>

#include "commands.h"
#include "x4/entity.h"
#include "x4/schema.h"

namespace {
using x4::EntityKind, x4::EntityStore, x4::EntityValue, x4::Field, x4::FieldType;

struct Finding {
    std::size_t count = 0;
    std::set<std::string> examples;
};
using Findings = std::map<std::pair<std::string, std::string>, Finding>;  // field, what is wrong

std::vector<std::string> names_of(std::string path) {  // "/wares/ware[@id]" -> wares, ware
    std::vector<std::string> out(1);
    int depth = 0;
    for (char c : path) {
        if (c == '[') ++depth;
        else if (c == ']') --depth;
        else if (depth) continue;
        else if (c == '/') out.emplace_back();
        else out.back() += c;
    }
    std::erase(out, "");
    return out;
}
std::string bytes_of(const pugi::xml_document& doc) {
    std::ostringstream out;
    doc.save(out, "", pugi::format_raw);
    return std::move(out).str();
}

struct Audit {
    const EntityStore& store;
    const x4::GameFs& game;
    const EntityKind& kind;
    bool all;  // --all: every example, whole
    Findings found;
    std::map<std::string, std::set<std::string>> ids;  // of the kinds referred to
    std::map<const Field*, std::vector<x4::FieldChoice>> choices;

    void add(const std::string& field, const std::string& what, const std::string& example) {
        auto& f = found[{field, what}];
        ++f.count;
        if (all) f.examples.insert(example);
        else if (f.examples.size() < 6) f.examples.insert(example.substr(0, 70));
    }
    const std::set<std::string>& of(const std::string& ref) {
        auto [it, fresh] = ids.try_emplace(ref);
        if (fresh)
            if (auto* k = x4::find_entity_kind(ref))
                for (auto& e : store.list(*k, x4::kEnglish)) it->second.insert(x4::normalize_path(e.id)), it->second.insert(x4::normalize_path(e.macro));
        return it->second;
    }
    void value(const Field& f, const std::string& key, const EntityValue& v, const std::string& id) {
        if (f.type == FieldType::Rows) {
            for (auto& row : v.rows)
                for (auto& c : f.columns)
                    if (const auto at = row.find(c.key); at != row.end()) value(c, key + "/" + c.key, at->second, id);
            return;
        }
        if (v.text.empty()) return;
        const std::string at = id + ": " + v.text;
        if (f.type == FieldType::Number || f.type == FieldType::Integer) {
            char* end = nullptr;
            const double n = std::strtod(v.text.c_str(), &end);
            if (*end) return add(key, "no number", at);
            if (f.type == FieldType::Integer && std::floor(n) != n) add(key, "no whole number", at);
            if (n < f.min) add(key, "below the least", at);
            if (n > f.max) add(key, "above the most", at);
        } else if (f.type == FieldType::Bool) {
            if (v.text != "0" && v.text != "1" && v.text != "true" && v.text != "false") add(key, "neither yes nor no", at);
        } else if (f.type == FieldType::Choice) {
            auto [offered, fresh] = choices.try_emplace(&f);
            if (fresh) offered->second = store.choices(f, x4::kEnglish);
            if (std::none_of(offered->second.begin(), offered->second.end(), [&](auto& c) { return c.value == v.text; })) add(key, "not among the choices", at);
        } else if (f.type == FieldType::Ref && !v.display.empty()) {  // (what nobody sells still has a name)
        } else if (f.type == FieldType::Ref || (f.type == FieldType::Tags && !f.ref.empty())) {
            const auto* to = x4::find_entity_kind(f.ref);
            if (!to || (!f.ref_by.empty() && f.ref_by != to->macro_ref)) return;
            std::string text = v.text;
            for (char& c : text)
                if (c == '[' || c == ']' || c == ',' || c == '\'') c = ' ';
            std::istringstream words(text);
            for (std::string w; words >> w;) {
                if (f.ref == "faction" && w.starts_with("faction.")) w = w.substr(8);  // (jobs.xml has both)
                if (of(f.ref).contains(x4::normalize_path(w))) continue;
                if (to->alias && of(f.ref).contains(x4::normalize_path(to->alias(w)))) continue;
                add(key, "names no " + f.ref, id + ": " + w);
            }
        } else if (f.type == FieldType::Name && v.text.starts_with("{") && v.display.empty()) add(key, "has no text", at);
    }
    void schema(const x4::Schema& s, const std::vector<std::string>& element, const Field& f, const std::string& key) {
        auto path = names_of(f.path);
        if (f.path.find_first_of("(|#.:") != std::string::npos) return;
        std::string attribute;
        if (!path.empty() && path.back().starts_with("@")) attribute = path.back().substr(1), path.pop_back();
        auto at = element;
        at.insert(at.end(), path.begin(), path.end());
        const auto e = s.describe(at);
        if (!e) return add(key, "schema: no such element", f.path);
        if (f.type == FieldType::Rows) {
            for (auto& c : f.columns) schema(s, at, c, key + "/" + c.key);
            return;
        }
        if (attribute.empty()) return;
        const auto a = std::find_if(e->attributes.begin(), e->attributes.end(), [&](auto& x) { return x.name == attribute; });
        if (a == e->attributes.end()) return add(key, "schema: no such attribute", f.path);
        const bool number = f.type == FieldType::Number, whole = f.type == FieldType::Integer;
        if (number && a->type.find("nteger") != std::string::npos) add(key, "schema: whole numbers only", a->type);
        if (whole && (a->type.find("float") != std::string::npos || a->type.find("decimal") != std::string::npos || a->type.find("double") != std::string::npos)) add(key, "schema: takes fractions", a->type);
        if (a->choices.empty()) return;
        std::set<std::string> theirs;
        for (auto& c : a->choices) theirs.insert(c.value);
        if (f.type == FieldType::Choice) {
            for (auto& c : f.choices)
                if (!c.value.empty() && !theirs.contains(c.value)) add(key, "schema: does not know", c.value);
            for (auto& c : theirs)
                if (std::none_of(f.choices.begin(), f.choices.end(), [&](auto& x) { return x.value == c; })) add(key, "schema: not offered", c);
        } else if (f.type == FieldType::Text) add(key, "schema: a list of choices", *theirs.begin() + " ...");
    }
    // saving what is there: nothing may be refused, nothing may change
    void same(const std::string& id) {
        const auto e = store.read(kind, id, x4::kEnglish);
        if (!e) return add("-", "cannot be read", id);
        std::vector<x4::EntityChange> all;
        for (auto& s : kind.sections)
            for (auto& f : s.fields) {
                const auto v = e->values.find(f.key);
                if (v == e->values.end() || f.readonly) continue;
                value(f, f.key, v->second, id);
                if (!v->second.present && v->second.rows.empty()) continue;
                x4::EntityChange c{f.key, v->second};
                if (f.fixed_rows) c.base = v->second;
                try {
                    for (auto& [path, doc] : store.edit(kind, id, {c}, x4::kEnglish))
                        if (!doc) add(f.key, "saved unchanged: takes out a file", id + ": " + path);
                        else if (!store.exists(path)) add(f.key, "saved unchanged: makes a file", id + ": " + path);
                        else if (bytes_of(*doc) != bytes_of(*store.document(path))) add(f.key, "saved unchanged: differs", id + ": " + path);
                } catch (const std::exception& error) {
                    add(f.key, "saved unchanged: refused", id + ": " + error.what());
                }
            }
    }
};
}  // namespace

// the schema of a kind's file, where it says more than "libraries.xsd" (whose types are partly out of date); null: none
static std::shared_ptr<const x4::Schema> schema_of(const x4::GameFs& game, const EntityKind& k, bool any = false) {
    static const std::set<std::string> own = {"factions", "races", "colors", "gamestarts", "region_definitions", "regionyields"};
    static const std::map<std::string, std::string> others = {{"drops", "drops"}, {"people", "people"}, {"sound_library", "sound_library"}, {"unlocks", "unlocks"},
        {"voicesequences", "voicesequences"}, {"god", "libraries"}, {"jobs", "libraries"}, {"modules", "libraries"}, {"modulesets", "libraries"},
        {"rooms", "libraries"}, {"ships", "libraries"}, {"wares", "libraries"}, {"waregroups", "libraries"}, {"baskets", "libraries"}, {"loadouts", "libraries"},
        {"shipgroups", "libraries"}, {"constructionplans", "libraries"}, {"equipmentmods", "libraries"}, {"roles", "libraries"}, {"posts", "libraries"}};
    if (!k.file.starts_with("libraries/")) return nullptr;
    const std::string name = k.file.substr(10, k.file.size() - 14);
    std::string file = own.contains(name) ? name : "";
    if (const auto x = others.find(name); file.empty() && any && x != others.end()) file = x->second;
    return file.empty() ? nullptr : x4::Schema::load(game, "libraries/" + file + ".xsd");
}

int cmd_audit(const CommandLine& a, const EntityStore& store, const x4::GameFs& game) {
    const std::size_t sample = a.has("sample") ? static_cast<std::size_t>(number_of(a.get("sample"), "--sample", 1, 1e6)) : 12;
    std::size_t fields = 0, problems = 0;
    for (auto& k : x4::entity_kinds()) {
        if ((a.pos.size() > 1 && k.id != a.pos[1]) || (a.pos.size() < 2 && k.lookup)) continue;
        Audit audit{store, game, k, a.has("all"), {}, {}, {}};
        std::vector<std::string> ids;
        for (auto& e : store.list(k, x4::kEnglish)) ids.push_back(e.id);
        const auto step = std::max<std::size_t>(1, ids.size() / sample);
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (i % step == 0) audit.same(ids[i]);
            else if (const auto e = store.read(k, ids[i], x4::kEnglish))
                for (auto& s : k.sections)
                    for (auto& f : s.fields)
                        if (const auto v = e->values.find(f.key); v != e->values.end()) audit.value(f, f.key, v->second, ids[i]);
        }
        for (auto& s : k.sections) fields += s.fields.size();
        if (const auto s = schema_of(game, k)) {
            for (auto& section : k.sections)
                for (auto& f : section.fields)
                    if (!f.part) audit.schema(*s, names_of(k.rows), f, f.key);
        }
        for (auto& [what, f] : audit.found) {
            ++problems;
            std::cout << k.id << "." << what.first << "\t" << what.second << "\t" << f.count;
            for (auto& x : f.examples) std::cout << "\t" << x;
            std::cout << "\n";
        }
    }
    std::cout << fields << " fields checked, " << problems << " findings\n";
    return 0;
}

// What no form field reaches: attributes the game's own rows (and their macros) have, and those only its schema knows. The second sort
// is what the game can do but uses nowhere, as the pilot of a further ship in a start.
int cmd_coverage(const CommandLine& a, const EntityStore& store, const x4::GameFs& game) {
    struct Reached {
        std::set<std::string> paths, patterns;
        std::vector<std::string> whole;  // rows without columns: everything below them
        void add(const std::string& path) {
            std::string out, inner;  // "crew[@role='x']/@exact" reaches crew/@exact and crew/@role
            for (std::size_t i = 0, depth = 0; i < path.size(); ++i) {
                const char c = path[i];
                if (c == '[') { ++depth; continue; }
                if (c == ']') { --depth; continue; }
                if (!depth) { out += c; continue; }
                if (c != '@') continue;
                inner.clear();
                while (i + 1 < path.size() && (std::isalnum(static_cast<unsigned char>(path[i + 1])) || path[i + 1] == '_')) inner += path[++i];
                paths.insert(out + "/@" + inner);
            }
            if (const auto part = out.find('#'); part != std::string::npos) out.resize(part);
            (out.find('*') == std::string::npos ? paths : patterns).insert(out);
        }
        // "bonus/*/@min": any one element for the star
        static bool fits(std::string_view pattern, std::string_view path) {
            for (;;) {
                const auto a = pattern.substr(0, pattern.find('/')), b = path.substr(0, path.find('/'));
                if (a != b && !(a == "*" && !b.starts_with('@'))) return false;
                if (a.size() == pattern.size() || b.size() == path.size()) return a.size() == pattern.size() && b.size() == path.size();
                pattern.remove_prefix(a.size() + 1), path.remove_prefix(b.size() + 1);
            }
        }
        void add(const Field& f, const std::string& at) {
            const std::string path = at.empty() ? f.path : f.path.empty() || f.path == "." ? at : at + "/" + f.path;
            add(path);
            if (f.type != FieldType::Rows) return;
            for (auto& c : f.columns) add(c, path);
            if (f.columns.empty()) whole.push_back(path);
        }
        bool has(const std::string& path) const {
            return paths.contains(path) || std::any_of(whole.begin(), whole.end(), [&](auto& w) { return path.starts_with(w + "/"); }) ||
                   std::any_of(patterns.begin(), patterns.end(), [&](auto& p) { return fits(p, path); });
        }
    };
    struct Missing { int rows = 0; std::string note; };
    const std::string only = a.pos.size() > 1 ? a.pos[1] : "";
    for (auto& k : x4::entity_kinds()) {
        if (only.empty() ? k.lookup : k.id != only) continue;
        const auto doc = store.document(k.file);
        if (!doc) continue;
        std::map<int, Reached> reached;
        for (auto& p : {"@" + k.id_attribute, k.name, k.description, k.group, k.macro_ref}) if (!p.empty()) reached[0].add(p);
        if (!k.icon.empty()) reached[k.icon_part].add(k.icon);
        for (auto& s : k.sections)
            for (auto& f : s.fields) reached[f.part].add(f, "");
        std::map<std::string, Missing> missing[2];
        std::size_t rows = 0;
        const std::function<void(const pugi::xml_node&, const std::string&, std::set<std::string>&)> walk = [&](auto& n, auto& at, auto& here) {
            for (auto attr : n.attributes()) here.insert((at.empty() ? "" : at + "/") + "@" + attr.name());
            for (auto c : n.children())
                if (c.type() == pugi::node_element) walk(c, (at.empty() ? "" : at + "/") + c.name(), here);
        };
        auto count = [&](const pugi::xml_node& n, int part) {
            std::set<std::string> here;
            walk(n, "", here);
            for (auto& path : here)
                if (!reached[part].has(path) && !(part && (path == "@name" || path == "@class" || path.starts_with("component/")))) ++missing[part][path].rows;
        };
        for (auto x : doc->select_nodes(k.rows.c_str())) {
            const auto row = x.node();
            if (k.accept && !k.accept(row)) continue;
            ++rows;
            count(row, 0);
            if (k.macro_ref.empty()) continue;
            const auto e = store.read(k, row.attribute(k.id_attribute.c_str()).value(), x4::kEnglish);
            if (!e || e->macro_path.empty()) continue;
            if (const auto macro = store.document(e->macro_path)) count(macro->select_node("/macros/macro").node(), 1);
        }
        if (const auto schema = schema_of(game, k, true)) {
            const std::function<void(std::vector<std::string>, const std::string&)> look = [&](auto element, auto& at) {
                const auto e = schema->describe(element);
                if (!e || element.size() > 9) return;
                for (auto& x : e->attributes) {
                    const std::string path = (at.empty() ? "" : at + "/") + "@" + x.name;
                    if (x.name != "comment" && !reached[0].has(path)) missing[0][path].note = "\t" + x.type + "\t" + x.help;
                }
                for (auto& c : e->children) {
                    if (std::find(element.begin(), element.end(), c.name) != element.end()) continue;  // (elements that hold themselves)
                    auto next = element;
                    next.push_back(c.name);
                    look(std::move(next), (at.empty() ? "" : at + "/") + c.name);
                }
            };
            look(names_of(k.rows), "");
        }
        std::cout << k.id << "\t" << rows << " rows\t" << missing[0].size() + missing[1].size() << " without a field\n";
        for (int part : {0, 1}) {
            std::vector<std::pair<std::string, Missing>> list(missing[part].begin(), missing[part].end());
            std::stable_sort(list.begin(), list.end(), [](auto& x, auto& y) { return x.second.rows > y.second.rows; });
            if (!a.has("all") && list.size() > 12) list.resize(12);
            for (auto& [path, m] : list) std::cout << "    " << m.rows << "\t" << (part ? "macro: " : "") << path << m.note << "\n";
        }
    }
    return 0;
}
