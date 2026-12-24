// One change to the elements of a script, and new scripts. docs/SCRIPTS.md
#include <algorithm>

#include "mission_script.h"
#include "script_parts.h"
#include "x4/error.h"

namespace x4 {

using namespace md;

namespace {

pugi::xml_node next_element(pugi::xml_node n) {
    do n = n.next_sibling();
    while (n && n.type() != pugi::node_element);
    return n;
}
pugi::xml_node previous_element(pugi::xml_node n) {
    do n = n.previous_sibling();
    while (n && n.type() != pugi::node_element);
    return n;
}
pugi::xml_node nth_element(const pugi::xml_node& parent, int k) {
    for (auto c : parent.children())
        if (c.type() == pugi::node_element && k-- == 0) return c;
    return {};
}
bool called(const pugi::xml_node& n, std::initializer_list<std::string_view> names) {
    return std::find(names.begin(), names.end(), std::string_view(n.name())) != names.end();
}

// else and else-if belong to the if before them: moving, removing or copying the if takes them along
pugi::xml_node last_of_chain(pugi::xml_node n) {
    if (!called(n, {"do_if", "do_elseif"})) return n;
    for (auto next = next_element(n); next && called(next, {"do_elseif", "do_else"}); next = next_element(next)) n = next;
    return n;
}
pugi::xml_node first_of_chain(pugi::xml_node n) {
    while (n && called(n, {"do_elseif", "do_else"})) n = previous_element(n);
    return n;
}
bool is_block(const pugi::xml_node& n) {
    return called(n, {"do_if", "do_elseif", "do_else", "do_all", "do_while", "do_for_each", "check_any", "check_all"});
}

// a part of a cue in the order the schema has them
constexpr std::string_view kCueParts[] = {"documentation", "params", "param", "conditions", "delay", "actions", "force", "patch", "patches", "cues"};
pugi::xml_node cue_part(pugi::xml_node cue, const std::string& name) {
    if (auto there = cue.child(name.c_str())) return there;
    const auto rank = [](std::string_view s) { return std::find(std::begin(kCueParts), std::end(kCueParts), s) - std::begin(kCueParts); };
    for (auto c : cue.children())
        if (c.type() == pugi::node_element && rank(c.name()) > rank(name)) return cue.insert_child_before(name.c_str(), c);
    return cue.append_child(name.c_str());
}

std::string place_of_element(pugi::xml_node n) {
    std::string at;
    for (; n.parent() && n.parent().type() == pugi::node_element; n = n.parent()) {
        int k = 0;
        for (auto p = previous_element(n); p; p = previous_element(p)) ++k;
        at = std::to_string(k) + (at.empty() ? "" : "/") + at;
    }
    return at;
}

std::set<std::string> names_of_cues(const pugi::xml_document& doc) {
    std::set<std::string> out;
    for (auto& x : doc.select_nodes("//cue | //library")) out.insert(x.node().attribute("name").value());
    return out;
}

std::string free_name(const std::set<std::string>& taken, std::string base) {
    while (!base.empty() && is_digit(base.back())) base.pop_back();
    if (base.empty()) base = "Step";
    if (is_lower(base[0])) base[0] -= 32;  // (the schema wants a capital; one mod's names do not have it)
    for (int i = 2;; ++i)
        if (auto name = base + std::to_string(i); !taken.contains(name)) return name;
}

// `from` where an expression means the cue: not in quotes, not a property (".Start") or variable ("$Start") of that name;
// behind this script's own name ("md.Script.Start") it is the cue again
std::string renamed(std::string_view e, std::string_view from, std::string_view to, std::string_view script) {
    std::string out;
    const auto own = "md." + std::string(script) + ".";
    bool quoted = false;
    for (std::size_t i = 0; i < e.size();) {
        if (e[i] == '\\' && quoted && i + 1 < e.size()) {
            out += e.substr(i, 2);
            i += 2;
            continue;
        }
        if (e[i] == '\'') quoted = !quoted;
        if (quoted || !is_word(e[i])) {
            out += e[i++];
            continue;
        }
        std::size_t n = i;
        while (n < e.size() && is_word(e[n])) ++n;
        const auto word = e.substr(i, n - i);
        const bool free = i == 0 || (e[i - 1] != '.' && e[i - 1] != '$') || (e.substr(0, i).ends_with(own) && (i == own.size() || !is_word(e[i - own.size() - 1])));
        out += word == from && free ? to : word;
        i = n;
    }
    return out;
}

void rename_cue(const pugi::xml_node& root, const std::string& from, const std::string& to, const std::string& script) {
    for (auto& x : root.select_nodes(".//@*")) {
        const std::string_view attribute = x.attribute().name();
        std::string value = x.attribute().value();
        if (attribute == "comment" || (attribute == "name" && value.find('.') == std::string::npos)) continue;  // (a cue's or a parameter's own name)
        if (value.find(from) == std::string::npos) continue;
        if (auto now = renamed(value, from, to, script); now != value) x.attribute().set_value(now.c_str());
    }
}

void set_values(pugi::xml_node n, const std::map<std::string, std::optional<std::string>>& values) {
    for (auto& [name, value] : values) {
        const bool valid = !name.empty() && !is_digit(name[0]) && std::all_of(name.begin(), name.end(), [](char c) { return is_word(c) || c == ':' || c == '-'; });
        if (!valid) throw Error("\"" + name + "\" is no name of an attribute");
        if (value && std::any_of(value->begin(), value->end(), [](unsigned char c) { return c < 0x20 && c != '\t' && c != '\n' && c != '\r'; }))
            throw Error(name + " holds a character that cannot stand in a script");
        auto a = n.attribute(name.c_str());
        if (!value) n.remove_attribute(a);
        else (a ? a : n.append_attribute(name.c_str())).set_value(value->c_str());
    }
}

// Of two action lists in a row without a wait between them the game reads only the first, and of two waits as well
// (X4.exe 9.00, 1115eb0: "Duplicate actions node without preceding delay"): the lists become one, the later wait goes
void join_neighbours(pugi::xml_node cue) {
    for (auto c = cue.first_child(); c;) {
        const auto next = next_element(c);
        const std::string_view name = c.type() == pugi::node_element ? c.name() : "";
        if (!next || name != next.name() || (name != "actions" && name != "delay")) {
            c = c.next_sibling();
            continue;
        }
        if (name == "actions")
            while (auto k = next.first_child()) c.append_move(k);
        cue.remove_child(next);
    }
}

}  // namespace

ScriptStore::Applied ScriptStore::apply(std::string_view text, const ScriptOp& op) const {
    ScriptProblem broken;
    const auto before = script::parse(text, broken);
    if (!before) throw Error("this is no XML that can be read: " + broken.message);
    const auto doc = clone(*before);
    const std::string script = doc->document_element().attribute("name").value();
    auto n = script::element_at(*doc, op.at);
    if (!n) throw Error("this place is not in the script any more");
    const bool root = n == doc->document_element();
    if (root && op.kind != "insert" && op.kind != "set") throw Error("the script itself stays");
    auto selected = n;

    if (op.kind == "set") {
        if (is_cue(n) && op.values.contains("name")) throw Error("a step is renamed, not set: what names it goes along");
        set_values(n, op.values);
    } else if (op.kind == "insert") {
        const bool valid = !op.name.empty() && !is_digit(op.name[0]) && std::all_of(op.name.begin(), op.name.end(), is_word);
        if (!valid) throw Error("\"" + op.name + "\" is no name of an element");
        if (!op.into.empty()) {
            if (op.into == "cues" && root) n = n.child("cues") ? n.child("cues") : n.append_child("cues");
            else if (!is_cue(n) || (op.into != "conditions" && op.into != "actions" && op.into != "cues")) throw Error("only a step has " + op.into);
            else n = cue_part(n, op.into);
        }
        const auto place = op.index < 0 ? pugi::xml_node() : nth_element(n, op.index);
        selected = place ? n.insert_child_before(op.name.c_str(), place) : n.append_child(op.name.c_str());
        auto values = op.values;
        if (is_cue(selected)) {
            // (its name first, as the game writes it)
            const auto taken = names_of_cues(*doc);
            auto name = values["name"].value_or("");
            if (name.empty()) name = taken.contains("Step") ? free_name(taken, "Step") : "Step";
            selected.append_attribute("name").set_value(name.c_str());
            values.erase("name");
        }
        set_values(selected, values);
    } else if (op.kind == "remove") {
        auto parent = n.parent();
        selected = parent;
        for (auto last = last_of_chain(n); ; ) {
            const bool end = n == last;
            const auto next = n.next_sibling();
            parent.remove_child(n);
            if (end) break;
            n = next;
        }
        // a part of a step with nothing in it goes too: an empty one is no valid script
        while (called(parent, {"conditions", "actions", "cues", "check_any", "check_all"}) && !parent.first_child() && parent.parent() != doc->document_element()) {
            const auto empty = parent;
            parent = parent.parent();
            parent.remove_child(empty);
            selected = parent;
        }
        if (is_cue(parent)) join_neighbours(parent);
    } else if (op.kind == "duplicate") {
        if (std::string_view(n.name()) == "delay" && is_cue(n.parent())) throw Error("a step waits once between two lists of actions: set a longer time instead");
        const auto last = last_of_chain(n);
        auto after = last;
        auto taken = names_of_cues(*doc);
        std::vector<pugi::xml_node> copies;
        for (auto from = n;; from = next_element(from)) {
            after = from.parent().insert_copy_after(from, after);
            copies.push_back(after);
            if (from == last) break;
        }
        selected = copies[0];
        for (auto& copy : copies)
            for (auto& x : copy.select_nodes("descendant-or-self::cue | descendant-or-self::library")) {
                const std::string old = x.node().attribute("name").value();
                if (old.empty()) continue;
                const auto fresh = free_name(taken, old);
                taken.insert(fresh);
                x.node().attribute("name").set_value(fresh.c_str());
                rename_cue(copy, old, fresh, script);
            }
        if (std::string_view(n.name()) == "actions" && is_cue(n.parent())) selected = n, join_neighbours(n.parent());
    } else if (op.kind == "move") {
        const bool up = op.by < 0, branch = called(n, {"do_elseif", "do_else"});
        const auto last = branch ? n : last_of_chain(n);
        const auto beside = up ? previous_element(n) : next_element(last);
        auto parent = n.parent();
        pugi::xml_node to_parent, before_this;  // where it goes: before a sibling, or at the end
        if (branch) {
            // only among the branches of its own if
            if (!beside || !called(beside, {"do_elseif"}) || !called(n, {"do_elseif"})) throw Error("this cannot go any further");
            to_parent = parent;
            before_this = up ? beside : next_element(beside);
        } else if (beside && is_block(beside) && !is_cue(n)) {
            to_parent = beside;  // into the block next to it
            if (!up)
                for (auto c : beside.children())
                    if (!before_this && c.type() == pugi::node_element) before_this = c;
        } else if (beside) {
            to_parent = parent;
            before_this = up ? beside : next_element(beside);
        } else if (is_block(parent)) {
            // out of the block: into the branch before or after it, else beside the whole if
            const auto other = up ? previous_element(parent) : next_element(parent);
            const auto links = up ? parent : other;
            if (other && links && called(links, {"do_elseif", "do_else"})) {
                to_parent = other;
                if (!up)
                    for (auto c : other.children())
                        if (!before_this && c.type() == pugi::node_element) before_this = c;
            } else {
                to_parent = parent.parent();
                before_this = up ? first_of_chain(parent) : next_element(parent);
            }
        } else throw Error("this cannot go any further");
        std::vector<pugi::xml_node> chain;
        for (auto x = n;; x = next_element(x)) {
            chain.push_back(x);
            if (x == last) break;
        }
        for (auto& x : chain) {
            if (before_this) to_parent.insert_move_before(x, before_this);
            else to_parent.append_move(x);
        }
    } else if (op.kind == "rename") {
        if (!is_cue(n)) throw Error("only a step is renamed");
        const std::string old = n.attribute("name").value();
        const bool valid = !op.name.empty() && is_upper(op.name[0]) && std::all_of(op.name.begin(), op.name.end(), is_word);
        if (!valid) throw Error("a step's name begins with a capital letter and holds letters, digits and _ only");
        if (op.name != old) {
            if (names_of_cues(*doc).contains(op.name)) throw Error("there is a step " + op.name + " already");
            (n.attribute("name") ? n.attribute("name") : n.prepend_attribute("name")).set_value(op.name.c_str());
            if (!old.empty()) rename_cue(doc->document_element(), old, op.name, script);
        }
    } else {
        throw Error("unknown change: " + op.kind);
    }

    Applied out;
    out.at = place_of_element(selected);
    out.text = to_string(*doc);
    // checked as it will be read again, so that its places are those of the new text
    const auto after = script::parse(out.text, broken);
    if (!after) throw Error("this would be no XML that can be read: " + broken.message);
    if (auto list = problems(before.get(), *after, out.text, false); !list.empty()) out.refused = std::move(list[0]);
    return out;
}

ScriptStore::Created ScriptStore::create(const NewScript& s) const {
    if (project_.empty()) throw Error("no project is open");
    if (s.file.empty() || s.file.size() > 60 || !std::all_of(s.file.begin(), s.file.end(), is_word)) throw Error("a file name holds letters, digits and _ only");
    const auto dir = "extensions/" + normalize_path(missions_->project_dir());
    const auto path = dir + "/md/" + lower(s.file) + ".xml";
    if (game_->find(path) || game_->find("md/" + lower(s.file) + ".xml")) throw Error("there is a script " + lower(s.file) + ".xml already");

    auto value = [&](const char* key, const char* otherwise) {
        auto it = s.values.find(key);
        return it == s.values.end() || trim(it->second).empty() ? std::string(otherwise) : std::string(trim(it->second));
    };
    auto number = [&](const char* key, const char* otherwise) {
        auto v = value(key, otherwise);
        if (!number_literal(v)) throw Error("\"" + v + "\" is no number");
        return v;
    };
    auto doc = std::make_unique<pugi::xml_document>();
    auto root = doc->append_child("mdscript");
    // the script's name must be the only one of its kind among all mods: it carries the project's
    std::string script = "X4K_";
    for (char c : project_ + "_" + s.file) script += is_word(c) ? c : '_';
    root.append_attribute("name").set_value(script.c_str());
    auto cue = root.append_child("cues").append_child("cue");
    cue.append_attribute("name").set_value("Start");
    auto with_start = [&] { cue.append_child("conditions").append_child("event_cue_signalled").append_attribute("cue").set_value("md.Setup.Start"); };
    auto log = [&](pugi::xml_node actions, const std::string& text) {
        auto d = actions.append_child("debug_text");
        d.append_attribute("text").set_value(text.c_str());
        d.append_attribute("filter").set_value("scripts");
    };
    auto every = [&](pugi::xml_node c) {
        c.append_attribute("instantiate").set_value("true");
        c.append_attribute("checkinterval").set_value((number("interval", "10") + "s").c_str());
    };
    if (s.start == "start") {
        with_start();
        log(cue.append_child("actions"), "'" + script + " has started'");
    } else if (s.start == "event") {
        if (!s.event.starts_with("event_") || !std::all_of(s.event.begin(), s.event.end(), is_word)) throw Error("\"" + s.event + "\" is no event");
        cue.append_attribute("instantiate").set_value("true");
        auto event = cue.append_child("conditions").append_child(s.event.c_str());
        for (auto& [name, v] : s.values)
            if (!trim(v).empty()) set_values(event, {{name, v}});
        log(cue.append_child("actions"), "'" + script + ": " + s.event + "'");
    } else if (s.start == "repeat") {
        every(cue);
        log(cue.append_child("actions"), "'" + script + " does it again'");
    } else if (s.start == "count") {
        with_start();
        auto set = cue.append_child("actions").append_child("set_value");
        set.append_attribute("name").set_value("$Value");
        set.append_attribute("exact").set_value(number("begin", "0").c_str());
        auto tick = cue.append_child("cues").append_child("cue");
        tick.append_attribute("name").set_value("Change");
        every(tick);
        auto actions = tick.append_child("actions");
        auto add = actions.append_child("set_value");
        add.append_attribute("name").set_value("Start.$Value");
        add.append_attribute("operation").set_value("add");
        add.append_attribute("exact").set_value(number("step", "1").c_str());
        log(actions, "'" + script + ": ' + Start.$Value");
    } else if (s.start != "empty") {
        throw Error("unknown beginning: " + s.start);
    }
    const auto text = to_string(*doc);
    ScriptProblem broken;
    const auto after = script::parse(text, broken);
    if (!after) throw Error(broken.message);
    if (auto list = problems(nullptr, *after, text, false); !list.empty()) {
        std::string message = list[0].message;
        for (std::size_t i = 0; i < list[0].args.size(); ++i)
            if (auto at = message.find("%" + std::to_string(i + 1)); at != std::string::npos) message.replace(at, 2, list[0].args[i]);
        throw Error("the game's schema does not allow this: " + list[0].element + " " + message);
    }
    Created out{path, {}};
    out.files[path] = std::move(doc);
    return out;
}

}  // namespace x4
