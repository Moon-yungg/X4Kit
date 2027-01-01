// A duplicated game start joins the mission scripts of its original (md/*.xml): cues made for one start only
// (<cue module="x4ep1_gamestart_fight">) and conditions on it (player.module == '...'). docs/ENTITIES.md "Game starts"
// Likewise a copied diplomatic action: the script that carries out an action asks for its id (event.param.action.id == '...')
#include <optional>
#include <string>
#include <string_view>

#include "entities.h"

namespace x4 {

namespace {

constexpr std::string_view kModule = "player.module";

// "player.module == 'id'" at s[i], spaces as they come: whether it is ==, and the length; `left`: what is compared
struct Comparison {
    bool equal = true;
    std::size_t len = 0;
};

std::optional<Comparison> comparison_at(std::string_view s, std::size_t i, std::string_view id, std::string_view left) {
    if (s.substr(i, left.size()) != left) return std::nullopt;
    std::size_t at = i + left.size();
    auto spaces = [&] { while (at < s.size() && (s[at] == ' ' || s[at] == '\n' || s[at] == '\r' || s[at] == '\t')) ++at; };
    spaces();
    Comparison c;
    if (s.substr(at, 2) == "!=") c.equal = false;
    else if (s.substr(at, 2) != "==") return std::nullopt;
    at += 2;
    spaces();
    if (at >= s.size() || s[at] != '\'' || s.substr(at + 1, id.size()) != id || s.substr(at + 1 + id.size(), 1) != "'") return std::nullopt;
    c.len = at + id.size() + 2 - i;
    return c;
}

std::string added(bool equal, std::string_view id, std::string_view left) {
    return (equal ? " or " : " and ") + std::string(left) + (equal ? " == '" : " != '") + std::string(id) + "')";
}

// every comparison with `from` also takes `to`
bool join_expression(std::string& s, std::string_view from, std::string_view to, std::string_view left = kModule) {
    bool changed = false;
    for (std::size_t i = 0; (i = s.find(left, i)) != std::string::npos;) {
        auto c = comparison_at(s, i, from, left);
        if (!c) {
            ++i;
            continue;
        }
        const std::string both = "(" + s.substr(i, c->len) + added(c->equal, to, left);
        s.replace(i, c->len, both);
        i += both.size();
        changed = true;
    }
    return changed;
}

// takes back what join_expression wrote for `id`
bool leave_expression(std::string& s, std::string_view id, std::string_view left = kModule) {
    bool changed = false;
    for (bool equal : {true, false}) {
        const auto tail = added(equal, id, left);
        for (std::size_t at; (at = s.find(tail)) != std::string::npos;) {
            int depth = 1;  // the bracket it closes
            std::size_t open = at;
            while (open > 0 && depth > 0) {
                --open;
                if (s[open] == ')') ++depth;
                else if (s[open] == '(') --depth;
            }
            if (depth) break;  // written by hand
            s.erase(at, tail.size());
            s.erase(open, 1);
            changed = true;
        }
        // it was copied itself: "(id or its copy)", and the copy stays
        const std::string head = "(" + std::string(left) + " " + std::string(equal ? "==" : "!=") + " '" + std::string(id) + "'" + (equal ? " or " : " and ");
        for (std::size_t at; (at = s.find(head)) != std::string::npos;) {
            int depth = 1;
            std::size_t close = at + head.size();
            for (; close < s.size() && depth > 0; ++close) depth += s[close] == '(' ? 1 : s[close] == ')' ? -1 : 0;
            if (depth) break;
            s.erase(close - 1, 1);
            s.erase(at, head.size());
            changed = true;
        }
    }
    return changed;
}

template <typename Edit>
bool each_attribute(pugi::xml_node n, const Edit& edit) {
    bool changed = false;
    for (auto a : n.attributes()) {
        std::string v = a.value();
        if (edit(v)) {
            a.set_value(v.c_str());
            changed = true;
        }
    }
    for (auto c : n.children())
        if (c.type() == pugi::node_element) changed |= each_attribute(c, edit);
    return changed;
}

std::string is_module(std::string_view id) { return "player.module == '" + std::string(id) + "'"; }

// how the scripts name the action that runs
constexpr std::string_view kActions[] = {"event.param.action.id", "$Operation.action.id"};

}  // namespace

bool join_action_scripts(pugi::xml_document& script, std::string_view from, std::string_view to) {
    bool changed = false;
    for (auto left : kActions) changed |= each_attribute(script.document_element(), [&](std::string& v) { return join_expression(v, from, to, left); });
    return changed;
}

bool leave_action_scripts(pugi::xml_document& script, const pugi::xml_document&, std::string_view id) {
    bool changed = false;
    for (auto left : kActions) changed |= each_attribute(script.document_element(), [&](std::string& v) { return leave_expression(v, id, left); });
    return changed;
}

bool join_start_scripts(pugi::xml_document& script, std::string_view from, std::string_view to) {
    bool changed = false;
    // module= holds one start: the cue asks for it in its conditions instead, which can name several
    for (auto& found : script.select_nodes("//cue[@module]")) {
        auto cue = found.node();
        if (cue.attribute("module").value() != from) continue;
        auto conditions = cue.child("conditions");
        if (!conditions) conditions = cue.prepend_child("conditions");
        conditions.append_child("check_value").append_attribute("value").set_value(is_module(from).c_str());
        cue.remove_attribute("module");
        changed = true;
    }
    return each_attribute(script.document_element(), [&](std::string& v) { return join_expression(v, from, to); }) || changed;
}

bool leave_start_scripts(pugi::xml_document& script, const pugi::xml_document& game, std::string_view id) {
    if (!each_attribute(script.document_element(), [&](std::string& v) { return leave_expression(v, id); })) return false;
    // a cue nobody else joined is the game's own again
    for (auto& found : game.select_nodes("//cue[@module]")) {
        const auto before = found.node();
        auto cue = script.find_node([&](const pugi::xml_node& n) {
            return std::string_view(n.name()) == "cue" && std::string_view(n.attribute("name").value()) == before.attribute("name").value();
        });
        if (!cue || cue.attribute("module")) continue;
        auto check = cue.child("conditions").last_child();
        if (check.attribute("value").value() != is_module(before.attribute("module").value())) continue;
        cue.child("conditions").remove_child(check);
        if (!before.child("conditions")) cue.remove_child("conditions");
        cue.append_attribute("module").set_value(before.attribute("module").value());
    }
    return true;
}

}  // namespace x4
