#include "x4/diplomacy_event.h"

#include <algorithm>
#include <array>
#include <set>
#include <vector>

#include "project_text.h"
#include "x4/entity.h"
#include "x4/entity_kind.h"
#include "x4/error.h"
#include "x4/message.h"

namespace x4 {

namespace {

constexpr const char *kLibrary = "libraries/diplomacy.xml", *kScript = "md/diplomacy.xml";

bool good_id(std::string_view id) {
    return !id.empty() && id.size() <= 60 && std::ranges::all_of(id, [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '_'); }) && !std::isdigit(static_cast<unsigned char>(id[0]));
}

// <do_any> draws one of its children: <set_value name="$EventAlly" exact="'ally_ethical_dilemma'"/>
std::vector<pugi::xml_node> draws(const pugi::xml_document& script) {
    std::vector<pugi::xml_node> out;
    for (auto& x : script.select_nodes("//do_any/set_value[starts-with(@name, '$Event')][@exact]"))
        if (const std::string_view v = x.node().attribute("exact").value(); v.size() > 2 && v.front() == '\'' && v.back() == '\'') out.push_back(x.node());
    return out;
}
std::string drawn(const pugi::xml_node& n) {
    const std::string v = n.attribute("exact").value();
    return v.substr(1, v.size() - 2);
}
pugi::xml_node event_of(const pugi::xml_document& doc, std::string_view id) {
    return doc.document_element().child("events").find_child([&](const pugi::xml_node& n) { return id == n.attribute("id").value(); });
}
void set(pugi::xml_node n, const char* name, const std::string& value) {
    (n.attribute(name) ? n.attribute(name) : n.append_attribute(name)).set_value(value.c_str());
}
pugi::xml_node child_of(pugi::xml_node n, const char* name) { return n.child(name) ? n.child(name) : n.append_child(name); }

// what the game's answers are called after their event, by their place in the menu
constexpr std::array<std::pair<int, const char*>, kMostAnswers> kPlaces{{{-1, "cooperation"}, {0, "statusquo"}, {1, "escalation"}}};
int place_of(const pugi::xml_node& option) { return std::clamp(option.attribute("menuposition").as_int(), -1, 1); }

}  // namespace

std::map<std::string, std::string> event_moods(const EntityStore& store) {
    std::map<std::string, std::string> out;
    if (!store.exists(kScript)) return out;
    const auto script = store.document(kScript);
    for (auto n : draws(*script)) {
        std::string mood = std::string(n.attribute("name").value()).substr(6);
        for (auto& c : mood)
            if (c >= 'A' && c <= 'Z') c += 32;
        out.emplace(drawn(n), mood);
    }
    return out;
}

EditedFiles add_event(const EntityStore& store, const NewEvent& what, int lang) {
    if (!good_id(what.id)) throw Error("bad id of an event: " + what.id.substr(0, 60));
    if (what.name.empty()) throw Error("an event needs a name");
    if (!store.exists(kLibrary) || !store.exists(kScript)) throw Error("this game has no diplomacy");
    EditedFiles files;
    const DocumentSource source = [&](const std::string& p, bool with) { return store.document(p, with); };
    auto& doc = editable_document(files, source, kLibrary);
    const auto from = event_of(doc, what.like);
    if (!from) throw Error("no such event: " + what.like);
    // (its answers are called after it, so theirs must be free, too)
    for (auto& x : doc.select_nodes("/diplomacy/events/event | /diplomacy/events/event/options/option"))
        if (const std::string id = x.node().attribute("id").value(); id == what.id || id.starts_with(what.id + "_")) throw Error(id + " is there already");
    auto& script = editable_document(files, source, kScript);
    const auto all = draws(script);
    const auto line = std::ranges::find_if(all, [&](auto& n) { return drawn(n) == what.like; });
    if (line == all.end()) throw MessageError({L("The game's script never draws %1, so nothing can be made after it."), {what.like}});

    const auto write = [&](const std::string& words) { return write_project_text(files, source, store.project(), "", escape_text(words), lang, &store.game()); };
    // (a text of its own for each: changed later, one must not take the others along)
    const auto& words = what.description.empty() ? what.name : what.description;
    auto event = from.parent().insert_copy_after(from, from.parent().last_child());
    set(event, "id", what.id), set(event, "name", write(what.name)), set(event, "description", write(words)), set(event, "shortdescription", write(words));
    std::set<int> taken;
    int more = kMostAnswers;
    for (auto o : event.child("options").children("option")) {
        const int at = place_of(o);
        set(o, "id", what.id + "_" + (taken.insert(at).second ? std::string(kPlaces[at + 1].second) : std::to_string(++more)));
    }
    auto draw = line->parent().insert_copy_after(*line, line->parent().last_child());
    set(draw, "exact", "'" + what.id + "'");
    return files;
}

EditedFiles add_answer(const EntityStore& store, const NewAnswer& what, int lang, std::string* id) {
    if (what.name.empty()) throw Error("an answer needs a name");
    if (!store.exists(kLibrary)) throw Error("this game has no diplomacy");
    EditedFiles files;
    const DocumentSource source = [&](const std::string& p, bool with) { return store.document(p, with); };
    auto& doc = editable_document(files, source, kLibrary);
    auto event = event_of(doc, what.event);
    if (!event) throw Error("no such event: " + what.event);
    std::set<int> taken;
    std::set<std::string> ids;
    pugi::xml_node like;
    for (auto o : event.child("options").children("option")) {
        taken.insert(place_of(o));
        ids.insert(o.attribute("id").value());
        if (!like || place_of(o) == 0) like = o;
    }
    const auto place = std::ranges::find_if(kPlaces, [&](auto& p) { return !taken.contains(p.first); });
    if (place == kPlaces.end() || ids.size() >= kMostAnswers) throw MessageError({L("An event has at most three answers: the game's menu has no place for more."), {}});
    std::string own = what.event + "_" + place->second;
    for (int n = 2; ids.contains(own); ++n) own = what.event + "_" + place->second + std::to_string(n);

    const auto write = [&](const std::string& words) { return write_project_text(files, source, store.project(), "", escape_text(words), lang, &store.game()); };
    const auto& words = what.description.empty() ? what.name : what.description;
    // costs and relation begin like the neighbour's; what it says is its own, for the neighbour's would tell of another outcome
    auto options = child_of(event, "options");
    auto o = like ? options.append_copy(like) : options.append_child("option");
    set(o, "id", own), set(o, "name", write(what.name)), set(o, "description", write(words)), set(o, "menuposition", std::to_string(place->first));
    for (const char* text : {"conclusion", "result"}) set(child_of(o, text), "text", write(words));
    if (!o.child("relation")) set(child_of(o, "relation"), "value", "0");
    set(child_of(o, "success"), "weight", "20"), set(child_of(o, "success"), "selectionweightbonus", "80");
    if (id) *id = own;
    return files;
}

bool leave_event_draw(pugi::xml_document& script, const pugi::xml_document&, std::string_view id) {
    bool out = false;
    for (auto n : draws(script)) {
        if (drawn(n) != id) continue;
        auto list = n.parent();
        list.remove_child(n);
        if (!list.child("set_value")) throw MessageError({L("The last one cannot go: the game always draws one."), {}});
        out = true;
    }
    return out;
}

bool rejoin_event_draw(pugi::xml_document& script, const pugi::xml_document& game, std::string_view id) {
    const auto now = draws(script);
    if (std::ranges::any_of(now, [&](auto& n) { return drawn(n) == id; })) return false;
    for (auto n : draws(game)) {
        if (drawn(n) != id) continue;
        for (auto& other : now) {
            if (std::string_view(other.attribute("name").value()) != n.attribute("name").value()) continue;
            // back to its place among those still there, so that nothing is left of the change
            auto list = other.parent();
            const auto there = [&](const pugi::xml_node& neighbour) {
                for (auto c : list.children("set_value"))
                    if (drawn(c) == drawn(neighbour)) return c;
                return pugi::xml_node();
            };
            for (auto p = n.previous_sibling("set_value"); p; p = p.previous_sibling("set_value"))
                if (auto c = there(p)) return list.insert_copy_after(n, c), true;
            for (auto p = n.next_sibling("set_value"); p; p = p.next_sibling("set_value"))
                if (auto c = there(p)) return list.insert_copy_before(n, c), true;
            return list.append_copy(n), true;
        }
    }
    return false;
}

}  // namespace x4
