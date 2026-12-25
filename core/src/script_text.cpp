// A script's text: its tags as they stand, however broken the rest is, the names in it, and its elements for the
// structured view. docs/SCRIPTS.md
#include <algorithm>
#include <functional>

#include "mission_script.h"
#include "script_parts.h"
#include "x4/error.h"
#include "xml_read.h"

namespace x4 {

using namespace md;

namespace {

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool name_char(char c) { return is_word(c) || c == ':' || c == '-' || c == '.' || static_cast<unsigned char>(c) >= 0x80; }

}  // namespace

void scan_tags(std::string_view text, const std::function<void(const ScriptTag&)>& each) {
    ScriptTag tag;
    for (std::size_t i = 0; (i = text.find('<', i)) != std::string_view::npos;) {
        auto past = [&](std::string_view end) {
            auto at = text.find(end, i);
            i = at == std::string_view::npos ? text.size() : at + end.size();
        };
        if (text.substr(i).starts_with("<!--")) {
            past("-->");
            continue;
        }
        if (text.substr(i).starts_with("<![CDATA[")) {
            past("]]>");
            continue;
        }
        if (text.substr(i).starts_with("<?") || text.substr(i).starts_with("<!")) {
            past(">");
            continue;
        }
        tag.begin = i++;
        tag.attributes.clear();
        tag.empty = false;
        tag.closing = i < text.size() && text[i] == '/';
        i += tag.closing;
        const auto name = i;
        while (i < text.size() && name_char(text[i])) ++i;
        tag.name = text.substr(name, i - name);
        if (tag.name.empty()) continue;
        // attributes up to '>'; a '<' before it begins the next tag: this one is still being typed
        while (i < text.size() && text[i] != '>' && text[i] != '<') {
            if (!name_char(text[i])) {
                tag.empty = text[i] == '/' && i + 1 < text.size() && text[i + 1] == '>';
                ++i;
                continue;
            }
            const auto from = i;
            while (i < text.size() && name_char(text[i])) ++i;
            const auto attribute = text.substr(from, i - from);
            auto next = i;
            while (next < text.size() && space(text[next])) ++next;
            if (next >= text.size() || text[next] != '=') continue;
            ++next;
            while (next < text.size() && space(text[next])) ++next;
            if (next >= text.size() || (text[next] != '"' && text[next] != '\'')) {
                i = next;
                continue;
            }
            // (no '<' inside a value: XML does not allow it, and it bounds a quote nobody has closed yet)
            const char stop[] = {text[next], '<', 0};
            const auto end = text.find_first_of(stop, next + 1);
            if (end == std::string_view::npos || text[end] == '<') {
                i = end == std::string_view::npos ? text.size() : end;
                continue;
            }
            tag.attributes.push_back({attribute, text.substr(next + 1, end - next - 1)});
            i = end + 1;
        }
        if (i < text.size() && text[i] == '>') ++i;
        tag.end = i;
        each(tag);
    }
}

std::vector<ScriptLiteral> script_literals(std::string_view e) {
    static constexpr std::string_view prefixes[] = {"ware", "faction", "macro", "race", "class", "md"};
    std::vector<ScriptLiteral> out;
    for (auto& t : text_tokens(e))
        if (t.key.page && t.key.id) out.push_back({t.pos, t.len, "{" + std::to_string(t.key.page) + "," + std::to_string(t.key.id) + "}", {}});
    for (auto& t : literal_tokens(e, prefixes)) {
        if (t.prefix.empty()) continue;
        ScriptLiteral l{t.pos, t.len, std::string(e.substr(t.pos, t.len)), {}};
        if (!is_word(l.key.back())) continue;
        if (l.key.find('$') != std::string::npos) continue;  // md.$Table: a variable, not a script
        if (t.prefix == "macro") l.key = lower(l.key);
        if (t.prefix == "md") {
            // the cue behind the script: md.Setup.Start
            auto rest = e.substr(t.pos + t.len);
            if (rest.starts_with(".") && rest.size() > 1 && is_upper(rest[1])) {
                std::size_t n = 1;
                while (n < rest.size() && is_word(rest[n])) ++n;
                l.cue = rest.substr(1, n - 1);
                l.len += n;
            }
        }
        out.push_back(std::move(l));
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.pos < b.pos; });
    return out;
}

namespace script {

std::vector<ScriptLiteral> literals_of(std::string_view element, std::string_view attribute, std::string_view value) {
    if (attribute == "comment" || value.empty()) return {};
    auto out = script_literals(value);
    // names in quotes say what they are by the attribute they stand in, no other text in quotes is taken for a name
    auto quoted = [&](std::string_view kind, std::size_t from) {
        for (std::size_t i = value.find('\'', from); i != std::string_view::npos; i = value.find('\'', i + 1)) {
            std::size_t n = i + 1;
            while (n < value.size() && is_word(value[n])) ++n;
            if (n < value.size() && value[n] == '\'' && n > i + 1)
                out.push_back({i + 1, n - i - 1, std::string(kind) + "." + std::string(value.substr(i + 1, n - i - 1)), {}});
            i = n < value.size() && value[n] == '\'' ? n : value.find('\'', n);
            if (i == std::string_view::npos) break;
        }
    };
    // what AI scripts call by name: a whole value only, 'move.generic' or, for parts of reactions, without quotes
    const char* called = nullptr;
    std::size_t from = 0, length = value.size();
    if (attribute == "ref") {
        called = element == "handler" ? "aihandler." : element == "include_interrupt_actions" || element == "actions" ? "aiactions." : element == "conditions" ? "aiconditions." : nullptr;
    } else if ((attribute == "name" && (element == "run_script" || element == "run_interrupt_script")) || (attribute == "id" && element == "create_order")) {
        if (length > 2 && value.front() == '\'' && value.back() == '\'') called = attribute == "id" ? "aiorder." : "aiscript.", from = 1, length -= 2;
    }
    if (called && std::all_of(value.begin() + static_cast<std::ptrdiff_t>(from), value.begin() + static_cast<std::ptrdiff_t>(from + length), [](char c) { return is_word(c) || c == '.'; }))
        return {{from, length, called + std::string(value.substr(from, length)), {}}};
    // plain ids: <loadout ref="..."/>, <people ref="..."/>, <drop ref="..."/>, <person role="..."/>
    const char* plain = attribute == "ref" ? (element == "loadout" ? "loadout." : element == "people" ? "people." : element == "drop" ? "droplist." : nullptr)
                        : attribute == "role" && element == "person" ? "role." : nullptr;
    if (plain && std::all_of(value.begin(), value.end(), is_word)) return {{0, value.size(), plain + std::string(value), {}}};
    if (attribute == "job") quoted("job", 0);
    else if (attribute == "drop") quoted("droplist", 0);
    else if (attribute == "constructionplan") quoted("stationplan", 0);
    else if (attribute == "godstationentry") quoted("startstation", 0);
    else if (auto module = value.find("player.module"); module != std::string_view::npos && value.find('\'') != std::string_view::npos) {
        for (; module != std::string_view::npos; module = value.find("player.module", module + 1)) {
            // player.module == 'x4ep1_gamestart_hub'
            std::size_t i = module + 13;
            while (i < value.size() && (space(value[i]) || value[i] == '=' || value[i] == '!')) ++i;
            std::size_t n = i + 1;
            while (n < value.size() && is_word(value[n])) ++n;
            if (i < value.size() && value[i] == '\'' && n < value.size() && value[n] == '\'' && n > i + 1)
                out.push_back({i + 1, n - i - 1, "gamestart." + std::string(value.substr(i + 1, n - i - 1)), {}});
        }
    } else if (attribute == "module" && element == "cue" && std::all_of(value.begin(), value.end(), is_word)) {
        out.push_back({0, value.size(), "gamestart." + std::string(value), {}});
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.pos < b.pos; });
    return out;
}

bool names_cues(std::string_view attribute) { return attribute == "cue" || attribute == "ref" || attribute == "missioncue" || attribute == "offercue"; }

Lines::Lines(std::string_view t) : text(t) {
    starts.push_back(0);
    for (std::size_t i = t.find('\n'); i != std::string_view::npos; i = t.find('\n', i + 1)) starts.push_back(i + 1);
}
std::uint32_t Lines::units(std::size_t from, std::size_t to) const {
    std::uint32_t n = 0;
    for (; from < to && from < text.size(); ++from) {
        const auto c = static_cast<unsigned char>(text[from]);
        n += c < 0x80 || c >= 0xc0;  // the first byte of a character
        n += c >= 0xf0;              // two units beyond the basic plane
    }
    return n;
}
ScriptPosition Lines::at(std::size_t offset) const {
    offset = std::min(offset, text.size());
    const auto line = static_cast<std::size_t>(std::upper_bound(starts.begin(), starts.end(), offset) - starts.begin() - 1);
    // asked for in order nearly always: counted on from the last answer, else a script on one long line is quadratic
    if (last_line_ != line || last_offset_ > offset) last_line_ = line, last_offset_ = starts[line], last_units_ = 0;
    last_units_ += units(last_offset_, offset);
    last_offset_ = offset;
    return {static_cast<std::uint32_t>(line + 1), last_units_ + 1};
}

pugi::xml_node element_at(const pugi::xml_document& doc, std::string_view at) {
    auto n = doc.document_element();
    while (!at.empty() && n) {
        const auto slash = std::min(at.find('/'), at.size());
        const auto k = digits(at.substr(0, slash));
        if (!k) return {};
        at.remove_prefix(std::min(slash + 1, at.size()));
        auto c = n.first_child();
        for (std::uint32_t i = 0; c; c = c.next_sibling())
            if (c.type() == pugi::node_element && i++ == *k) break;
        n = c;
    }
    return n;
}

XmlDoc parse(std::string_view text, ScriptProblem& problem) {
    auto doc = std::make_unique<pugi::xml_document>();
    const auto r = doc->load_buffer(text.data(), text.size(), kXmlFlags, pugi::encoding_utf8);
    const Lines lines(text);
    problem.length = 1;
    if (!r) {
        switch (r.status) {
            case pugi::status_end_element_mismatch: problem.message = L("This closes another element than the one that is open"); break;
            case pugi::status_bad_attribute: problem.message = L("An attribute is not written correctly: name=\"value\""); break;
            case pugi::status_bad_start_element: problem.message = L("An element is not written correctly"); break;
            case pugi::status_bad_end_element: problem.message = L("The end of an element is not written correctly"); break;
            case pugi::status_bad_comment: problem.message = L("A comment is not closed"); break;
            case pugi::status_no_document_element: problem.message = L("There is no script in it"); break;
            default: problem.message = L("This is no valid XML");
        }
        problem.at = lines.at(r.offset < 0 ? 0 : static_cast<std::size_t>(r.offset));
        return nullptr;
    }
    // (deeper than any script; what walks the elements later may recurse)
    int depth = 0;
    for (pugi::xml_node n = doc->first_child(); n;) {
        if (depth > 250) {
            problem.message = L("The elements are nested too deeply");
            problem.at = lines.at(n.offset_debug() < 0 ? 0 : static_cast<std::size_t>(n.offset_debug()));
            return nullptr;
        }
        if (auto c = n.first_child()) {
            n = c;
            ++depth;
            continue;
        }
        while (n && !n.next_sibling()) {
            n = n.parent();
            --depth;
        }
        n = n.next_sibling();
    }
    drop_layout(*doc);
    return doc;
}

}  // namespace script

ScriptAnalysis ScriptStore::analyze(std::string_view id, std::string_view text, int lang) const {
    ScriptAnalysis a;
    const script::Lines lines(text);
    const auto path = normalize_path(id);

    const bool ai = path.starts_with("aiscripts/") || has(path, "/aiscripts/");  // (its <library> is no step)
    // the cues first: a name before a dot or in cue="" may be one of them
    std::set<std::string, std::less<>> cues;
    scan_tags(text, [&](const ScriptTag& t) {
        if (ai || t.closing || (t.name != "cue" && t.name != "library")) return;
        for (auto& x : t.attributes)
            if (x.name == "name") cues.emplace(x.value);
    });
    std::vector<std::string> open;
    auto mark = [&](std::size_t offset, std::size_t length, std::string key) {
        a.marks.push_back({lines.at(offset), lines.units(offset, offset + length), std::move(key), open.empty() ? std::string() : open.back()});
    };
    scan_tags(text, [&](const ScriptTag& t) {
        const bool cue = !ai && (t.name == "cue" || t.name == "library");
        if (t.closing) {
            if (cue && !open.empty()) open.pop_back();
            return;
        }
        if (cue) {
            std::string name;
            for (auto& x : t.attributes)
                if (x.name == "name") name = x.value;
            open.push_back(std::move(name));
        }
        for (auto& x : t.attributes) {
            const auto base = static_cast<std::size_t>(x.value.data() - text.data());
            for (auto& l : script::literals_of(t.name, x.name, x.value)) {
                const auto key = l.cue.empty() ? l.key : l.key + "." + l.cue;
                if (!a.things.contains(key)) {
                    auto thing = this->thing(key, lang);
                    if (!thing) continue;
                    a.things.emplace(key, std::move(*thing));
                }
                mark(base + l.pos, l.len, key);
            }
            if (script::names_cues(x.name)) {
                std::size_t n = 0;
                while (n < x.value.size() && is_word(x.value[n])) ++n;
                if (auto name = x.value.substr(0, n); n && (n == x.value.size() || x.value[n] == '.') && cues.contains(name)) {
                    const auto key = "cue." + std::string(name);
                    a.things.try_emplace(key, ScriptThing{"cue", std::string(name), readable_name(name)});
                    mark(base, n, key);
                }
            }
        }
        if (cue && t.empty) open.pop_back();
    });

    ScriptProblem broken;
    const auto doc = script::parse(text, broken);
    if (!doc) {
        a.problems.push_back(std::move(broken));
        return a;
    }
    a.readable = true;
    std::shared_ptr<const pugi::xml_document> before;
    if (is_script(path)) before = missions_->document(path);  // (an AI script looked at stays in memory from here on: only those opened)
    a.problems = problems(before.get(), *doc, text, true);
    if (ai && before)
        for (auto& w : script::save_warnings(*before, *doc, text)) a.problems.push_back(std::move(w));
    return a;
}

namespace {

using Words = std::vector<ScriptPiece>;

// the elements the game's scripts use most, in words; the others go by their own name
constexpr Named kElements[] = {
    {"set_value", L("Set a value")}, {"remove_value", L("Forget a value")}, {"do_if", L("If")}, {"do_elseif", L("Else if")}, {"do_else", L("Else")},
    {"do_all", L("Do all of this in turn")}, {"do_any", L("Do one of these by chance")}, {"do_while", L("As long as")}, {"do_for_each", L("For each")},
    {"break", L("Leave the loop")}, {"continue", L("Go on with the next one")}, {"return", L("Return")},
    {"cue", L("Step")}, {"library", L("Building block")}, {"conditions", L("Starts when")}, {"actions", L("Does")}, {"delay", L("Waits")}, {"cues", L("Steps below")},
    {"param", L("Parameter")}, {"params", L("Parameters")}, {"patch", L("Update of saved games")}, {"force", L("Does in any case")},
    {"debug_text", L("Write to the game's log")}, {"assert", L("Check while testing")},
    {"event_cue_signalled", L("A step is signalled")}, {"event_cue_completed", L("A step is done")}, {"event_cue_cancelled", L("A step is cancelled")},
    {"check_value", L("Only when")}, {"check_any", L("One of these")}, {"check_all", L("All of these")},
    {"signal_cue", L("Signal a step")}, {"signal_cue_instantly", L("Signal a step at once")}, {"cancel_cue", L("Cancel a step")}, {"reset_cue", L("Reset a step")},
    {"complete_cue", L("End a step")}, {"include_actions", L("Do the actions of a building block")}, {"run_actions", L("Run a building block")},
    {"create_list", L("Make a list")}, {"append_to_list", L("Add to a list")}, {"remove_from_list", L("Remove from a list")}, {"append_list_elements", L("Add a list to a list")},
    {"shuffle_list", L("Shuffle a list")}, {"sort_list", L("Sort a list")}, {"create_group", L("Make a group")}, {"add_to_group", L("Add to a group")}, {"remove_from_group", L("Remove from a group")},
    {"show_notification", L("Notification")}, {"show_help", L("Hint on screen")}, {"remove_help", L("Take a hint away")}, {"write_to_logbook", L("Logbook entry")},
    {"speak", L("Spoken line")}, {"add_player_choice", L("Answer of the player")}, {"play_sound", L("Play a sound")},
    {"create_ship", L("Create a ship")}, {"create_station", L("Create a station")}, {"create_object", L("Create an object")}, {"destroy_object", L("Destroy an object")},
    {"warp_object", L("Move an object at once")}, {"create_order", L("Give an order")}, {"cancel_order", L("Cancel an order")}, {"cancel_all_orders", L("Cancel all orders")},
    {"find_object", L("Find objects")}, {"find_ship", L("Find ships")}, {"find_station", L("Find stations")}, {"find_station_by_true_owner", L("Find stations by their true owner")},
    {"find_ship_by_true_owner", L("Find ships by their true owner")}, {"find_sector", L("Find sectors")}, {"find_zone", L("Find zones")}, {"find_object_component", L("Find parts of an object")},
    {"find_cluster_in_range", L("Find systems in range")}, {"find_gate", L("Find gates")}, {"get_safe_pos", L("Find a free place")}, {"create_position", L("Make a position")},
    {"reward_player", L("Reward the player")}, {"transfer_money", L("Transfer money")}, {"add_faction_relation", L("Change a relation")}, {"set_faction_relation", L("Set a relation")},
    {"set_relation_boost", L("Relation for a while")}, {"add_licence", L("Give a licence")}, {"remove_licence", L("Take a licence away")}, {"set_faction_known", L("Make a faction known")},
    {"set_known", L("Make known")}, {"add_inventory", L("Add to the inventory")}, {"remove_inventory", L("Take from the inventory")}, {"add_cargo", L("Add cargo")}, {"remove_cargo", L("Remove cargo")},
    {"set_owner", L("Change the owner")}, {"set_object_name", L("Name an object")}, {"set_object_hull", L("Set the hull")}, {"set_object_shield", L("Set the shield")},
    {"create_mission", L("Start a mission")}, {"update_mission", L("Change a mission")}, {"remove_mission", L("End a mission")}, {"create_offer", L("Offer a mission")}, {"remove_offer", L("Withdraw an offer")},
    {"set_objective", L("Objective")}, {"create_cue_actor", L("Create a person")}, {"signal_objects", L("Signal objects")}, {"unlock_achievement", L("Unlock an achievement")},
    // AI scripts (docs/SCRIPTS.md, "AI scripts")
    {"order", L("Order")}, {"interrupts", L("Reactions")}, {"handler", L("Reaction")}, {"init", L("At the start")}, {"attention", L("While it runs")},
    {"on_abort", L("When it is broken off")}, {"requires", L("Who can do it")}, {"input_param", L("Setting of the parameter")}, {"icon", L("Icon")}, {"location", L("Place on the map")},
    {"patch", L("For saved games")}, {"skill", L("Skill it needs")},
    {"run_script", L("Run another script")}, {"run_interrupt_script", L("Interrupt with another script")}, {"run_order_script", L("Run the script of an order")},
    {"include_interrupt_actions", L("Do the actions of a shared reaction")}, {"abort_called_scripts", L("Break off what it called")}, {"abort_script", L("Break off the script")},
    {"wait", L("Wait")}, {"resume", L("Go on at")}, {"label", L("Place in the script")}, {"set_command", L("Show as the ship's task")}, {"set_command_action", L("Show what it is doing")},
    {"move_to", L("Fly to")}, {"move_strafe", L("Fly sideways")}, {"move_waypoints", L("Fly along points")}, {"move_gate", L("Fly through a gate")}, {"move_docking", L("Dock")},
    {"move_undocking", L("Undock")}, {"move_target_points", L("Fly around a target")}, {"move_attention", L("Fly by attention")}, {"move_collect_ship_drops", L("Collect what lies around")},
    {"stop_moving", L("Stop")}, {"stop_boost", L("End the boost")}, {"shoot_at", L("Shoot at")}, {"attack_object", L("Attack an object")}, {"start_boost", L("Boost")},
    {"request_docking", L("Ask to dock")}, {"interrupt_after_time", L("At the latest after")}, {"set_order_syncpoint_reached", L("The point to wait at is reached")},
    {"edit_order_param", L("Change a parameter of an order")}, {"set_order_state", L("Set the state of an order")}, {"execute_trade", L("Carry out a trade")},
    {"event_object_destroyed", L("An object is destroyed")}, {"event_object_signalled", L("An object is signalled")}, {"event_object_changed_sector", L("An object changes the sector")},
    {"event_object_changed_zone", L("An object changes the zone")}, {"event_object_changed_owner", L("An object changes its owner")}, {"event_object_docked", L("A ship has docked")},
    {"event_object_undocked", L("A ship has undocked")}, {"event_object_attacked", L("An object is attacked")}, {"event_player_changed_sector", L("The player changes the sector")},
    {"event_player_controlled_changed", L("The player steers something else")}, {"event_player_triggered_help", L("The player asks for help")}, {"event_ui_triggered", L("The interface reports something")},
    {"event_mission_aborted", L("The player gives a mission up")}, {"event_offer_accepted", L("The player accepts an offer")}, {"event_conversation_started", L("A conversation begins")},
    {"event_conversation_next_section", L("The player has chosen an answer")}, {"event_conversation_finished", L("A conversation is over")}, {"event_speak_finished", L("A line has been spoken")},
    {"event_game_loaded", L("A saved game is loaded")}, {"event_game_started", L("A game begins")}, {"event_player_ware_added", L("The player receives an item")},
};

}  // namespace

const char* script_element_label(std::string_view element) {
    const auto label = label_for(kElements, element);
    return label ? label : "";
}

std::vector<ScriptNode> ScriptStore::outline(std::string_view text, int lang) const {
    ScriptProblem broken;
    const auto doc = script::parse(text, broken);
    if (!doc) throw Error("this is no XML that can be read: " + broken.message);
    const script::Lines lines(text);
    auto library = [&](const char* file) { return game_->find(file) ? missions_->document(file) : nullptr; };
    const auto wares = library("libraries/wares.xml"), factions = library("libraries/factions.xml"), places = library("libraries/mapdefaults.xml");
    const Things things(wares.get(), factions.get(), places.get());
    const Reader reader{texts_(lang), texts_(kEnglish), &things};
    std::vector<ScriptNode> out;
    std::function<void(const pugi::xml_node&, const std::string&, int)> walk = [&](const pugi::xml_node& n, const std::string& at, int depth) {
        ScriptNode node;
        node.depth = depth;
        node.line = n.offset_debug() >= 0 ? lines.at(static_cast<std::size_t>(n.offset_debug())).line : 1;
        if (n.type() == pugi::node_comment) {
            node.comment = std::string(trim(n.value())).substr(0, 400);
            out.push_back(std::move(node));
            return;
        }
        node.at = at;
        node.name = n.name();
        node.label = script_element_label(node.name);
        if (auto t = direct_text(n); !trim(t).empty()) node.comment = std::string(trim(t)).substr(0, 400);
        for (auto x : n.attributes()) {
            ScriptNode::Attribute a{x.name(), x.value(), {}};
            // the value with its names readable: what lies between them stays as written
            std::size_t from = 0;
            for (auto& l : script::literals_of(node.name, a.name, a.value)) {
                if (l.pos < from) continue;
                auto t = thing(l.cue.empty() ? l.key : l.key + "." + l.cue, lang);
                if (!t) continue;
                if (l.pos > from) a.pieces.push_back({a.value.substr(from, l.pos - from), false, {}, {}});
                a.pieces.push_back({t->name, false, t->kind, t->id});
                from = l.pos + l.len;
            }
            if (!a.pieces.empty() && from < a.value.size()) a.pieces.push_back({a.value.substr(from), false, {}, {}});
            node.attributes.push_back(std::move(a));
        }
        if (auto v = n.attribute("value"); v && (node.name == "check_value" || node.name == "do_if" || node.name == "do_elseif" || node.name == "do_while"))
            for (auto& w : words_of(v.value(), reader)) node.words.push_back({w.text, w.key, {}, {}});
        out.push_back(std::move(node));
        std::uint32_t k = 0;
        for (auto c : n.children()) {
            if (c.type() == pugi::node_element) walk(c, (at.empty() ? "" : at + "/") + std::to_string(k++), depth + 1);
            else if (c.type() == pugi::node_comment) walk(c, {}, depth + 1);
        }
    };
    if (auto root = doc->document_element()) walk(root, "", 0);
    return out;
}

}  // namespace x4
