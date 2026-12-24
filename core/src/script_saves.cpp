// What a changed AI script does to saved games. A save keeps, for every script that runs, the script's version and how many
// blocking actions (those that take time) lie before the one it is at; it does not know which one that was. The game counts
// again when it loads and leaves out what sinceversion= calls newer. docs/SCRIPTS.md, "Saved games"
#include <algorithm>
#include <map>
#include <set>

#include "script_parts.h"
#include "x4/entity.h"

namespace x4::script {

namespace {

unsigned version_of(const pugi::xml_node& n, const char* attribute = "version") { return n.attribute(attribute).as_uint(); }

template <typename Do>
void each_element(const pugi::xml_node& root, Do&& act) {  // (iterative; as the text has them)
    for (pugi::xml_node n = root; n;) {
        if (n.type() == pugi::node_element) act(n);
        if (auto c = n.first_child()) {
            n = c;
            continue;
        }
        while (n && n != root && !n.next_sibling()) n = n.parent();
        if (!n || n == root) return;
        n = n.next_sibling();
    }
}

// the blocking actions by attention, in the game's order; `counted`: only what a save of this version knows
std::map<std::string, std::vector<pugi::xml_node>> steps_of(const pugi::xml_node& root, unsigned counted) {
    std::map<std::string, std::vector<pugi::xml_node>> out;
    auto add = [&](const std::string& level, const pugi::xml_node& actions) {
        auto& list = out[level];
        if (actions)
            each_element(actions, [&](const pugi::xml_node& n) {
                if (is_blocking(n.name()) && version_of(n, "sinceversion") <= counted) list.push_back(n);
            });
    };
    if (auto a = root.child("actions")) add("unknown", a);
    for (auto a : root.children("attention")) add(a.attribute("min").value(), a.child("actions"));
    return out;
}

bool same(const pugi::xml_node& a, const pugi::xml_node& b) { return std::string_view(a.name()) == b.name(); }

}  // namespace

bool is_blocking(std::string_view n) {
    static constexpr std::string_view names[] = {"wait", "wait_for_prev_script", "run_script", "run_order_script", "move_to", "move_strafe", "move_gate", "move_docking",
        "move_undocking", "move_waypoints", "move_navmesh", "move_approach_path", "move_target_points", "execute_trade", "execute_custom_trade",
        "execute_recyclable_trade", "detach_from_masstraffic", "dock_masstraffic_drone"};
    return std::find(std::begin(names), std::end(names), n) != std::end(names);
}

void keep_saves(pugi::xml_node added, const pugi::xml_document& saved) {
    auto root = added.root().child("aiscript");
    bool runs = false;
    for (auto n = added; n; n = n.parent())
        runs |= std::string_view(n.name()) == "actions" && (n.parent() == root || std::string_view(n.parent().name()) == "attention");
    const unsigned next = std::max(version_of(root), version_of(saved.document_element()) + 1);
    auto set = [](pugi::xml_node n, const char* name, unsigned v) { (n.attribute(name) ? n.attribute(name) : n.append_attribute(name)).set_value(v); };
    bool any = false;
    if (runs)
        each_element(added, [&](pugi::xml_node n) {
            if (is_blocking(n.name())) set(n, "sinceversion", next), any = true;
        });
    const bool param = std::string_view(added.name()) == "param" && std::string_view(added.parent().parent().name()) == "order";
    if (param && added.attribute("default") && !added.child("patch")) {
        auto patch = added.append_child("patch");
        patch.append_attribute("value").set_value(added.attribute("default").value());
        set(patch, "sinceversion", next);
        any = true;
    }
    if (any) set(root, "version", next);
}

std::vector<ScriptProblem> save_warnings(const pugi::xml_document& before, const pugi::xml_document& after, std::string_view text) {
    std::vector<ScriptProblem> out;
    const Lines lines(text);
    auto say = [&](const pugi::xml_node& n, const char* message, std::vector<std::string> args) {
        ScriptProblem p;
        p.at = lines.at(n.offset_debug() < 0 ? 0 : static_cast<std::size_t>(n.offset_debug()));
        p.length = static_cast<std::uint32_t>(std::string_view(n.name()).size());
        p.element = n.name();
        p.message = message;
        p.args = std::move(args);
        p.warning = true;
        out.push_back(std::move(p));
    };
    const auto was = before.document_element(), now = after.document_element();
    const unsigned old = version_of(was), next = std::max(version_of(now), old + 1);
    if (std::string_view(was.attribute("name").value()) != now.attribute("name").value())
        say(now, L("the script has another name: ships that carry it out in a saved game break it off"), {});
    if (std::string_view(was.child("order").attribute("id").value()) != now.child("order").attribute("id").value() && was.child("order"))
        say(now.child("order") ? now.child("order") : now, L("the order has another id: ships in a saved game lose it"), {});

    const auto then = steps_of(was, old), here = steps_of(now, old);
    for (auto& [level, a] : then) {
        const auto it = here.find(level);
        if (it == here.end()) {
            if (!a.empty()) say(now, L("the part for the attention \"%1\" is gone: ships that are in it in a saved game go on at the wrong place"), {level});
            continue;
        }
        const auto& b = it->second;
        std::size_t i = 0;
        while (i < a.size() && i < b.size() && same(a[i], b[i])) ++i;
        if (i == a.size() && i == b.size()) continue;
        if (b.size() > a.size()) say(b[i], L("a saved game counts the actions that take time: this new one needs sinceversion=\"%1\", and the script version=\"%1\""), {std::to_string(next)});
        else {
            const auto near = i < b.size() ? b[i] : b.empty() ? now : b.back();
            say(near, L("before or here an action that takes time was removed, moved or exchanged: ships that carry out this script in a saved game may go on at the wrong place"), {});
        }
    }
    std::set<std::string> params;
    for (auto p : was.child("order").child("params").children("param")) params.insert(p.attribute("name").value());
    if (was.child("order"))
        for (auto p : now.child("order").child("params").children("param"))
            if (const std::string name = p.attribute("name").value(); !params.contains(name) && !p.child("patch"))
                say(p, L("orders in a saved game do not have the new parameter \"%1\": it needs <patch value=\"...\" sinceversion=\"%2\"/>, and the script version=\"%2\""), {name, std::to_string(next)});
    // (the game's own scripts have one or two of these; only new ones are told of)
    auto ahead = [](const pugi::xml_node& root) {
        std::vector<pugi::xml_node> list;
        each_element(root, [&](const pugi::xml_node& n) {
            if (version_of(n, "sinceversion") > version_of(root)) list.push_back(n);
        });
        return list;
    };
    if (auto list = ahead(now); list.size() > ahead(was).size()) say(list.back(), L("sinceversion=\"%1\" is higher than the version of the script"), {list.back().attribute("sinceversion").value()});
    return out;
}

}  // namespace x4::script
