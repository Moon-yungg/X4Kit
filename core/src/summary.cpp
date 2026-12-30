#include "x4/summary.h"
#include "x4/entity.h"
#include "x4/ui.h"

#include <algorithm>
#include <map>
#include <set>

#include "x4/catalog.h"
#include "x4/character.h"
#include "x4/ship.h"
#include "x4/sky.h"
#include "x4/mission.h"
#include "x4/xml.h"

namespace x4 {
namespace {

constexpr const char* kMacros = "libraries/character_macros.xml";
constexpr const char* kGroups = "libraries/charactergroups.xml";
constexpr const char* kMaterials = "libraries/material_library.xml";

template <class List>
std::string joined(const List& list) {
    std::string out;
    for (auto& s : list) out += (out.empty() ? "" : ",") + s;
    return out;
}

std::set<std::string> shown_groups(const std::set<std::string>& all) {  // (the rest are the game's tests)
    std::set<std::string> out;
    for (auto& g : all)
        if (g.find('.') != g.npos) out.insert(g);
    return out;
}

}  // namespace

std::vector<ProjectChange> with_mission_changes(const MissionStore& store, std::vector<ProjectChange> changes, int lang) {
    std::set<std::string> edited;  // (a script the entity store does not name was only joined by a duplicated game start)
    std::erase_if(changes, [&](auto& c) { return c.kind.empty() && (store.is_mission(c.path) || c.path == MissionStore::kRewardScript) && (edited.insert(c.path), true); });
    for (auto& c : store.project_changes(lang)) {
        if (!edited.contains(c.id) && !c.key.starts_with("text:") && !c.key.starts_with("share:")) continue;
        ProjectChange p;
        p.kind = "mission";
        p.id = p.path = c.id;
        p.name = c.name;
        p.field = c.key;
        p.label = c.label;
        p.action = store.own(c.id) ? "added" : "changed";
        p.before = c.before;
        p.after = c.after;
        p.where = c.where;
        changes.push_back(std::move(p));
    }
    // the other scripts: one line each, their own page shows the rest
    for (auto& c : changes) {
        const bool script = c.kind.empty() && c.path.ends_with(".xml") && (c.path.starts_with("md/") || c.path.find("/md/") != std::string::npos || c.path.starts_with("aiscripts/") || c.path.find("/aiscripts/") != std::string::npos);
        if (!script) continue;
        const bool own = store.own(c.path);
        const auto file = c.path.substr(c.path.rfind('/') + 1), name = own ? std::string() : store.script_name(c.path);
        c.kind = "script";
        c.id = c.path;
        c.name = readable_name(name.empty() ? file.substr(0, file.rfind('.')) : name);
        c.action = own ? "added" : "changed";
    }
    return changes;
}

std::vector<ProjectChange> with_character_changes(const EntityStore& store, const std::filesystem::path& project, const std::string& mod,
                                                  std::vector<ProjectChange> changes) {
    const auto mine = project_characters(project);
    const CharacterDocuments docs = [&](const std::string& path, bool with) { return store.document(path, with); };
    std::set<std::string> covered, own_macros;
    std::vector<std::string> folders;
    EditedFiles rest;  // the documents without the project's own NPCs
    for (auto& c : mine) {
        folders.push_back(normalize_path("extensions/" + mod + "/assets/characters/" + c.place.id) + "/");
        own_macros.insert(character_macro(c.place.id));
        // each on what the one before left
        auto left = remove_character([&](const std::string& path, bool with) -> std::shared_ptr<const pugi::xml_document> {
            if (auto it = rest.find(path); with && it != rest.end()) return {it->second.get(), [](auto*) {}};
            return docs(path, with);
        }, mod, c.place.id);
        for (auto& [path, doc] : left) rest[path] = std::move(doc);
    }

    std::vector<ProjectChange> told;
    auto tell = [&](const std::string& macro, const char* path, const char* field, const char* label, std::string before, std::string after) {
        ProjectChange p;
        p.kind = "character";
        p.id = p.name = macro;
        p.path = path;
        p.field = field;
        p.label = label;
        p.action = "changed";
        p.before = std::move(before);
        p.after = std::move(after);
        told.push_back(std::move(p));
    };

    // ---- parts of the game's NPCs ----
    const auto macros_before = docs(kMacros, false);
    const bool touched = std::any_of(changes.begin(), changes.end(), [](auto& c) { return c.path == kMacros; });
    if (touched && !rest.contains(kMacros)) {
        rest[kMacros] = std::make_unique<pugi::xml_document>();
        rest[kMacros]->reset(*docs(kMacros, true));
    }
    if (touched) {
        std::map<std::string, pugi::xml_node> game;
        for (auto m : macros_before->document_element().children("macro")) game.emplace(m.attribute("name").value(), m);
        std::vector<std::string> swapped;
        for (auto m : rest[kMacros]->document_element().children("macro")) {
            const auto was = game.find(m.attribute("name").value());
            if (was == game.end()) continue;
            const auto now = m.child("properties").child("models"), before = was->second.child("properties").child("models");
            if (static_cast<bool>(now) != static_cast<bool>(before) || (now && !xml_equal(now, before))) swapped.push_back(was->first);
        }
        for (auto& id : swapped) {
            const auto now = character_look(*rest[kMacros], id), before = character_look(*macros_before, id);
            std::vector<std::string> out, in;
            auto refs = [](const CharacterLook& look, const std::string& slot) {
                std::vector<std::string> r;
                for (auto& s : look)
                    if (s.slot == slot)
                        for (auto& p : s.parts) r.push_back(p.ref);
                return r;
            };
            std::vector<std::string> slots;
            for (auto* look : {&before, &now})
                for (auto& s : *look)
                    if (std::find(slots.begin(), slots.end(), s.slot) == slots.end()) slots.push_back(s.slot);
            for (auto& slot : slots) {
                auto a = refs(before, slot), b = refs(now, slot);
                for (auto& r : a)
                    if (auto it = std::find(b.begin(), b.end(), r); it != b.end()) b.erase(it);
                    else out.push_back(r);
                in.insert(in.end(), b.begin(), b.end());
            }
            tell(id, kMacros, "look", L("Parts"), joined(out), joined(in));
            // (taken back here, so that anything beyond the parts is still shown as before)
            const CharacterDocuments left = [&](const std::string& path, bool with) -> std::shared_ptr<const pugi::xml_document> {
                if (with && path == kMacros) return {rest[kMacros].get(), [](auto*) {}};
                return docs(path, with);
            };
            auto back = edit_character_look(left, id, nullptr);
            rest[kMacros] = std::move(back[kMacros]);
        }
    }
    for (auto path : {kMacros, kMaterials})
        if (auto it = rest.find(path); it != rest.end() && xml_equal(it->second->document_element(), docs(path, false)->document_element()))
            covered.insert(path);

    // ---- who joined or left a group ----
    const auto groups_now = docs(kGroups, true), groups_before = docs(kGroups, false);
    std::map<std::string, std::pair<std::set<std::string>, std::set<std::string>>> member;  // macro -> groups before, now
    auto collect = [&](const pugi::xml_document& d, bool now) {
        for (auto g : d.document_element().children("character"))
            for (auto s : g.children("select"))
                if (const std::string m = s.attribute("macro").value(); !m.empty() && !own_macros.contains(m))
                    (now ? member[m].second : member[m].first).insert(g.attribute("name").value());
    };
    collect(*groups_before, false);
    collect(*groups_now, true);
    pugi::xml_document as_told;  // the game's groups with these changes: anything beyond them is shown as before
    as_told.reset(*groups_before);
    for (auto& [macro, g] : member) {
        if (g.first == g.second) continue;
        tell(macro, kGroups, "groups", L("Groups"), joined(shown_groups(g.first)), joined(shown_groups(g.second)));
        for (auto e : as_told.document_element().children("character")) {
            const std::string name = e.attribute("name").value();
            if (g.second.contains(name) && !g.first.contains(name)) e.append_child("select").append_attribute("macro") = macro.c_str();
            if (g.first.contains(name) && !g.second.contains(name))
                while (auto s = e.find_child_by_attribute("select", "macro", macro.c_str())) e.remove_child(s);
        }
    }
    {
        // in any order: the mod appends in the order it was edited
        auto shape = [&](const pugi::xml_document& d) {
            std::multiset<std::string> out;
            for (auto e : d.document_element().children("character"))
                for (auto s : e.children("select"))
                    if (!own_macros.contains(s.attribute("macro").value())) out.insert(std::string(e.attribute("name").value()) + "|" + to_string(s));
            return out;
        };
        if (shape(*groups_now) == shape(as_told)) covered.insert(kGroups);
    }

    std::erase_if(changes, [&](auto& c) {
        return c.kind.empty() && (covered.contains(c.path) || std::any_of(folders.begin(), folders.end(), [&](auto& f) { return c.path.starts_with(f); }));
    });
    for (auto& c : mine) {
        ProjectChange row;
        row.kind = "mycharacter";
        row.id = c.place.id;
        row.name = c.place.title;
        row.action = "added";
        changes.push_back(row);
        for (auto& [field, label, list] : {std::tuple("replace", L("Replaces"), &c.place.replace), std::tuple("groups", L("Groups"), &c.place.groups)}) {
            if (list->empty()) continue;
            row.field = field;
            row.label = label;
            row.after = joined(*list);
            changes.push_back(row);
        }
    }
    for (auto& t : told) changes.push_back(std::move(t));
    return changes;
}

std::vector<ProjectChange> project_summary(const EntityStore& store, const MissionStore& missions, const std::filesystem::path& project,
                                           const std::string& mod, int lang) {
    return with_ui_changes(store, project, with_sky_changes(store, project, mod, with_ship_changes(project, mod, with_character_changes(store, project, mod, with_mission_changes(missions, store.project_changes(lang), lang))), lang), lang);
}

}  // namespace x4
