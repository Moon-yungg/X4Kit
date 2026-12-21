// What a character of the game is made of, the parts that fit it by the evidence of the game's own characters, and
// exchanging them (x4/character.h, docs/CHARACTERS.md "Parts")
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

#include "x4/catalog.h"
#include "x4/character.h"
#include "x4/error.h"

namespace x4 {
namespace {

constexpr const char* kMacros = "libraries/character_macros.xml";

std::string lower(std::string_view v) {
    std::string s(v);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// the game's references differ in case and slashes
std::string key_of(std::string_view ref) { return lower(normalize_path(ref)); }

bool nothing(std::string_view ref) { return ref.empty() || lower(ref) == "none"; }

using Macros = std::map<std::string, pugi::xml_node>;
Macros by_name(const pugi::xml_document& macros) {
    Macros out;
    for (auto m : macros.document_element().children("macro")) out.emplace(lower(m.attribute("name").value()), m);
    return out;
}

// what a macro says itself or takes from the one it is based on, as read_character_macro does
struct Known {
    std::string cls, component, race;
    bool female = false;
    pugi::xml_node models;  // <models> with something in it
};
Known resolve(const Macros& macros, pugi::xml_node m) {
    Known k;
    for (int depth = 0; m && depth < 8; ++depth) {
        if (k.cls.empty()) k.cls = m.attribute("class").value();
        if (k.component.empty()) k.component = lower(m.child("component").attribute("ref").value());
        const auto p = m.child("properties");
        if (auto i = p.child("identification"); k.race.empty() && i.attribute("race")) k.race = i.attribute("race").value(), k.female = i.attribute("female").as_bool();
        if (!k.models && p.child("models").child("model")) k.models = p.child("models");
        const auto next = macros.find(lower(m.attribute("ref").value()));
        m = next == macros.end() ? pugi::xml_node() : next->second;
    }
    return k;
}

CharacterLook look_of(const pugi::xml_node& models) {
    CharacterLook out;
    for (auto m : models.children("model")) {
        CharacterSlot s;
        s.slot = m.attribute("type").value();
        if (auto r = m.attribute("ref")) s.parts.push_back({r.value(), 0});
        for (auto c : m.children())
            if (auto r = c.attribute("ref")) s.parts.push_back({r.value(), c.attribute("weight").as_double(0)});
        if (!s.slot.empty()) out.push_back(std::move(s));
    }
    return out;
}

bool same_parts(const CharacterSlot& a, const CharacterSlot& b) {
    return lower(a.slot) == lower(b.slot) &&
           std::equal(a.parts.begin(), a.parts.end(), b.parts.begin(), b.parts.end(),
                      [](auto& x, auto& y) { return key_of(x.ref) == key_of(y.ref) && x.weight == y.weight; });
}

void fill(pugi::xml_node node, const CharacterSlot& slot) {
    pugi::xml_document was;
    const auto old = was.append_copy(node);
    while (auto c = node.first_child()) node.remove_child(c);
    node.remove_attribute("ref");
    node.remove_attribute("selection");
    if (slot.parts.size() == 1 && slot.parts[0].weight == 0) {
        node.append_attribute("ref") = slot.parts[0].ref.c_str();
        return;
    }
    node.append_attribute("selection") = "random";
    int index = 0;  // (some lists are numbered)
    for (auto c : old.children()) index = std::max(index, c.attribute("index").as_int());
    const bool numbered = index > 0;
    for (auto& p : slot.parts) {
        pugi::xml_node from;
        for (auto c : old.children())
            if (!from && c.attribute("ref") && key_of(c.attribute("ref").value()) == key_of(p.ref)) from = c;
        pugi::xml_node to;
        if (from) {
            to = node.append_copy(from);
            from.remove_attribute("ref");  // (each stands for one part)
        } else {
            to = node.append_child("select");
            if (numbered) to.append_attribute("index") = ++index;
            to.append_attribute("ref") = p.ref.c_str();
        }
        if (p.weight != to.attribute("weight").as_double(0)) {
            if (!to.attribute("weight")) to.insert_attribute_before("weight", to.attribute("ref"));
            to.attribute("weight") = p.weight;
        }
    }
}

const char* kind_of(std::string_view slot, std::string_view ref) {
    const auto s = lower(slot);
    for (auto [start, kind] : {std::pair("head", "head"), std::pair("torso", "torso"), std::pair("hands", "hands"), std::pair("legs", "legs"), std::pair("tentacles", "tentacles")})
        if (s.starts_with(start)) return kind;
    const auto name = lower(ref.substr(std::min(ref.size(), ref.find_last_of("/\\") + 1)));
    auto has = [&](std::initializer_list<std::string_view> words) {
        return std::any_of(words.begin(), words.end(), [&](auto w) { return name.find(w) != name.npos; });
    };
    if (has({"beard"})) return "beard";
    if (has({"hair", "braid", "ponytail", "mohawk", "cornrows", "afro"})) return "hair";
    if (has({"glasses", "brille", "goggles"})) return "glasses";
    if (has({"helmet", "_hat_", "mask", "headset", "prop_head"})) return "headwear";
    return "gear";
}

}  // namespace

std::string part_kind(std::string_view slot, std::string_view ref) { return kind_of(slot, ref); }

CharacterLook character_look(const pugi::xml_document& macros, std::string_view name) {
    const auto all = by_name(macros);
    const auto m = all.find(lower(name));
    return m == all.end() ? CharacterLook{} : look_of(resolve(all, m->second).models);
}

bool same_look(const CharacterLook& a, const CharacterLook& b) { return std::equal(a.begin(), a.end(), b.begin(), b.end(), same_parts); }

void set_character_look(pugi::xml_node macro, const CharacterLook& look) {
    if (look.empty()) throw Error("a character needs a model");
    for (auto& s : look) {
        if (s.slot.empty() || s.parts.empty()) throw Error("a part of a character has no model");
        for (auto& p : s.parts)
            if (p.ref.empty() || !(p.weight >= 0 && p.weight <= 1e9)) throw Error("a part of a character has no model");
    }
    auto properties = macro.child("properties");
    if (!properties) properties = macro.append_child("properties");
    auto models = properties.child("models");
    if (!models.child("model")) {  // what it took from the macro it is based on it now says itself, all of it
        Macros all;
        for (auto m : macro.parent().children("macro")) all.emplace(lower(m.attribute("name").value()), m);
        const auto from = resolve(all, macro).models;
        properties.remove_child("models");
        models = from ? properties.append_copy(from) : properties.append_child("models");
    }
    std::vector<pugi::xml_node> nodes;
    for (auto m : models.children("model")) nodes.push_back(m);
    const auto before = look_of(models);
    std::vector<char> used(nodes.size(), 0);
    for (auto& s : look) {
        std::size_t i = 0;
        while (i < nodes.size() && (used[i] || lower(nodes[i].attribute("type").value()) != lower(s.slot))) ++i;
        if (i < nodes.size()) {
            used[i] = 1;
            if (i >= before.size() || !same_parts(before[i], s)) fill(nodes[i], s);
            continue;
        }
        auto fresh = models.append_child("model");
        fresh.append_attribute("type") = s.slot.c_str();
        fill(fresh, s);
    }
    for (std::size_t i = 0; i < nodes.size(); ++i)
        if (!used[i]) models.remove_child(nodes[i]);
}

EditedFiles edit_character_look(const CharacterDocuments& documents, std::string_view id, const CharacterLook* look) {
    EditedFiles files;
    auto doc = std::make_unique<pugi::xml_document>();
    doc->reset(*documents(kMacros, true));
    const auto game = documents(kMacros, false);
    auto find = [&](const pugi::xml_document& d) {
        for (auto m : d.document_element().children("macro"))
            if (lower(m.attribute("name").value()) == lower(id)) return m;
        return pugi::xml_node();
    };
    auto macro = find(*doc);
    const auto original = find(*game);
    if (!macro || !original) throw MessageError({L("There is no NPC %1."), {std::string(id)}});
    if (look && !same_look(*look, character_look(*game, id))) {
        set_character_look(macro, *look);
    } else {  // as the game has it
        auto properties = macro.child("properties");
        const auto from = original.child("properties");
        if (!from.child("models")) properties.remove_child("models");
        else if (auto now = properties.child("models")) {
            properties.insert_copy_before(from.child("models"), now);
            properties.remove_child(now);
        } else properties.append_copy(from.child("models"));
        if (!from) macro.remove_child(properties);
    }
    files[kMacros] = std::move(doc);
    return files;
}

std::vector<PartOffer> part_offers(const pugi::xml_document& game, const pugi::xml_document& macros, std::string_view name, const CharacterLook& look) {
    const auto mine = by_name(macros);
    const auto at = mine.find(lower(name));
    if (at == mine.end()) return {};
    const Known who = resolve(mine, at->second);
    // what decides whether a part has been seen on this very person: a head by its body, what is worn on a head by the
    // head, the rest by the body
    std::set<std::string> head, torso;
    for (auto& s : look)
        for (auto& p : s.parts)
            if (!nothing(p.ref)) {
                if (lower(s.slot) == "head") head.insert(key_of(p.ref));
                if (lower(s.slot) == "torso") torso.insert(key_of(p.ref));
            }
    auto by_body = [](std::string_view kind) { return kind != "torso" && kind != "hair" && kind != "beard" && kind != "glasses" && kind != "headwear"; };

    std::map<std::pair<std::string, std::string>, PartOffer> found;  // kind and model
    const auto all = by_name(game);
    for (auto m : game.document_element().children("macro")) {
        const Known k = resolve(all, m);
        if (k.component != who.component || !k.models || (k.cls != "npc" && k.cls != "player")) continue;
        const auto theirs = look_of(k.models);
        bool same_head = false, same_torso = false;
        for (auto& s : theirs)
            for (auto& p : s.parts) {
                same_head |= lower(s.slot) == "head" && head.contains(key_of(p.ref));
                same_torso |= lower(s.slot) == "torso" && torso.contains(key_of(p.ref));
            }
        const bool alike = k.race == who.race && k.female == who.female;
        for (auto& s : theirs)
            for (auto& p : s.parts) {
                if (nothing(p.ref)) continue;
                const std::string kind = kind_of(s.slot, p.ref);
                const bool together = by_body(kind) ? same_torso : same_head;
                auto [it, fresh] = found.try_emplace({kind, key_of(p.ref)});
                PartOffer& o = it->second;
                if (fresh) o.ref = p.ref, o.kind = kind, o.slot = s.slot, o.race = k.race;
                o.used += 1;
                const auto proof = together ? PartOffer::Proof::Together : alike ? PartOffer::Proof::Alike : PartOffer::Proof::Other;
                if (proof < o.proof) o.proof = proof, o.like = m.attribute("name").value(), o.race = k.race, o.slot = s.slot;
                if (o.like.empty()) o.like = m.attribute("name").value();
            }
    }
    std::vector<PartOffer> out;
    for (auto& [k, o] : found) out.push_back(std::move(o));
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.proof < b.proof; });
    return out;
}

}  // namespace x4
