// entity --audit: every form field against the game's own data and schemas. A field that refuses or misreads what the game itself writes is
// wrong, and so is one that offers what the game's schema does not know. Reads only.
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <sstream>

#include "commands.h"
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

int cmd_audit(const CommandLine& a, const EntityStore& store, const x4::GameFs& game) {
    const std::size_t sample = a.has("sample") ? static_cast<std::size_t>(number_of(a.get("sample"), "--sample", 1, 1e6)) : 12;
    const std::map<std::string, std::string> schemas = {{"libraries/factions.xml", "factions"}, {"libraries/races.xml", "races"}, {"libraries/colors.xml", "colors"},
        {"libraries/gamestarts.xml", "gamestarts"}, {"libraries/region_definitions.xml", "region_definitions"}, {"libraries/regionyields.xml", "regionyields"}};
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
        if (const auto x = schemas.find(k.file); x != schemas.end()) {
            const auto s = x4::Schema::load(game, "libraries/" + x->second + ".xsd");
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
