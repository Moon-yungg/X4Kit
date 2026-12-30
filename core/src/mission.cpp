#include "x4/mission.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <set>
#include <span>
#include <utility>

#include "mission_script.h"
#include "project_text.h"
#include "x4/entity.h"
#include "x4/error.h"

namespace x4 {

namespace {

using namespace md;

// --- the outline --------------------------------------------------------------------------------------------------------

struct Definition {
    pugi::xml_node node;
    int count = 0;  // how often the script sets the variable; only a single setting can be followed
};
using Definitions = std::map<std::string, Definition, std::less<>>;

Definitions definitions_of(const pugi::xml_document& doc) {
    Definitions out;
    for (auto& [name, cue] : cues_of(doc)) {
        struct Walk : pugi::xml_tree_walker {
            Definitions& out;
            pugi::xml_node cue;
            Walk(Definitions& o, pugi::xml_node c) : out(o), cue(c) {}
            bool for_each(pugi::xml_node& n) override {
                if (n.type() != pugi::node_element) return true;
                std::string_view tag = n.name();
                const char* target = tag == "set_value" ? "name" : tag == "substitute_text" ? "text" : nullptr;
                if (!target || owner_cue(n) != cue || in_patch(n)) return true;
                auto& d = out[n.attribute(target).value()];
                ++d.count;
                if (tag == "set_value" && n.attribute("exact") && !n.attribute("operation")) d.node = n;
                return true;
            }
        } walk(out, cue);
        cue.traverse(walk);
    }
    return out;
}

// the place a variable gets its value, when the script sets it exactly once
pugi::xml_node followed(const Definitions& defs, std::string_view expression) {
    if (!is_variable(expression)) return {};
    auto it = defs.find(expression);
    return it != defs.end() && it->second.count == 1 ? it->second.node : pugi::xml_node();
}

struct Outline {
    const Reader& reader;
    const Definitions& defs;
    const CueMap& game_cues;                    // the game's own script
    std::map<std::string, bool> same_shape;     // cue -> its paths mean the same in the game's script
    const pugi::xml_document *factions, *wares;
    std::string condition;
    const TextDb* game_texts = nullptr;  // the texts without the project
    std::map<std::uint32_t, std::string> voices;  // the pages of spoken lines, by who speaks

    // a text of the game that the script finds by number, so it can only be changed in place
    std::optional<MissionValue> game_text(TextKey k, std::string label) const {
        if (!reader.db->raw(k) && !reader.english->raw(k)) return std::nullopt;
        ResolveOptions opt;
        opt.gender_forms = false;
        opt.fallback = reader.db.get();  // references to other pages
        MissionValue t;
        t.type = MissionValueType::GameText;
        t.key = text_key(k);
        t.label = std::move(label);
        t.text = reader.text_of(k, true);
        t.has_game = true;
        t.game_text = game_texts && game_texts->raw(k) ? editable_text(text(*game_texts, k, opt)) : editable_text(text(*reader.english, k, opt));
        return t;
    }

    // Spoken lines name only a number: the page is the speaker's, known when the game runs. A line's number is long in
    // stories (page and id in one) and then on one or two voice pages; short ones are everybody's stock phrases.
    void spoken(MissionStep& s, const pugi::xml_node& n) const {
        auto line = digits(trim(n.attribute("line").value()));
        if (!line) return;
        std::vector<std::uint32_t> pages;
        if (auto given = digits(trim(n.attribute("page").value()))) {
            if (!is_line_page(*given)) return;
            pages.push_back(*given);
        }
        else
            for (auto& [page, who] : voices)
                if (reader.english->raw({page, *line}) || reader.db->raw({page, *line})) pages.push_back(page);
        // the script's note often is the line itself: it tells two speakers' texts apart
        auto letters = [](std::string_view t) {
            std::string out;
            for (char c : t)
                if (is_digit(c) || is_lower(c) || is_upper(c)) out += c;
            return lower(out).substr(0, 24);
        };
        const auto note = letters(n.attribute("comment").value());
        if (pages.size() > 1 && note.size() > 7) {
            std::vector<std::uint32_t> said;
            ResolveOptions opt;
            for (auto p : pages)
                if (letters(text(*reader.english, {p, *line}, opt)).starts_with(note.substr(0, 12))) said.push_back(p);
            if (!said.empty()) pages = said;
        }
        if (pages.empty()) return;
        if (s.caption.empty()) s.caption = reader.said({pages[0], *line});
        if (pages.size() > 3) return;  // a phrase every voice has: its texts are under "Game texts"
        for (auto p : pages) {
            auto who = voices.find(p);
            auto v = game_text({p, *line}, pages.size() > 1 && who != voices.end() ? who->second : L("Spoken text"));
            if (!v || trim(v->text).empty()) continue;
            v->spoken = true;
            s.values.push_back(std::move(*v));
        }
    }
    void spoken_lines(MissionStep& s, const pugi::xml_node& n) const {
        spoken(s, n);
        for (auto t : n.children("text")) spoken(s, t);
    }

    // the literals of one attribute of a condition: a whole value, or each one inside a comparison
    void literals(std::vector<MissionValue>& out, const pugi::xml_node& n, const char* attr) const {
        const std::string raw = n.attribute(attr).value();
        auto tokens = literal_tokens(raw);
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            auto v = reader.whole(raw.substr(tokens[i].pos, tokens[i].len));
            const char* label = nullptr;
            if (v.type == MissionValueType::Ref) label = find_entity_kind(v.ref) ? find_entity_kind(v.ref)->label.c_str() : L("Value");
            else if (v.type != MissionValueType::Number && v.type != MissionValueType::Integer) continue;
            else label = v.unit == "Cr" || v.unit == "ct" ? L("Money") : v.unit == "m" || v.unit == "km" ? L("Distance")
                       : v.unit == "ms" || v.unit == "s" || v.unit == "min" || v.unit == "h" ? L("Time") : L("Number");
            const std::string_view a = attr;
            if (a == "min") label = L("At least");
            if (a == "max") label = L("At most");
            v.key = place_of(n) + "@" + attr + "~" + std::to_string(i);
            v.label = label;
            // "$Faction.relationto.{faction.player} ge 0.01"; nothing between the two but the comparison
            if (label == std::string_view("Number"))
                if (const auto at = raw.rfind(".relationto.{", tokens[i].pos); at != std::string::npos)
                    if (const auto end = raw.find('}', at); end < tokens[i].pos && tokens[i].pos - end < 6) {
                        v.standing = true;
                        v.label = L("Relation");
                    }
            if (auto p = parse_place(v.key)) game_value(v, p->cue, *p);
            out.push_back(std::move(v));
        }
    }

    void condition_of(std::vector<MissionCondition>& out, const pugi::xml_node& n, int depth) const {
        const std::string_view tag = n.name();
        if (tag == "debug_text" || tag == "set_value" || tag == "patch") return;
        MissionCondition c;
        c.depth = depth;
        auto say = [&](const char* label) { c.words.push_back({true, label}); };
        auto print = [&](std::string t) { c.words.push_back({false, std::move(t)}); };
        if (tag == "check_any" || tag == "check_all") {
            c.kind = tag == "check_any" ? "any" : "all";
            say(tag == "check_any" ? L("one of these") : L("all of these"));
            out.push_back(std::move(c));
            for (auto k : n.children())
                if (k.type() == pugi::node_element) condition_of(out, k, depth + 1);
            return;
        }
        const bool event = tag.starts_with("event_");
        c.kind = event ? "event" : "check";
        if (tag == "check_value") {
            c.words = words_of(n.attribute("value").value(), reader);
            if (c.words.size() == 1 && c.words[0].key) c.words.push_back({true, L("is known")});  // the thing itself is the condition
        } else if (tag == "cue_is_waiting" || tag == "cue_is_complete" || tag == "cue_is_cancelled" || tag == "cue_is_active") {
            print("\xE2\x80\x9E" + readable_name(n.attribute("cue").value()) + "\xE2\x80\x9C");
            say(tag == "cue_is_waiting" ? L("still waits") : tag == "cue_is_complete" ? L("is done") : tag == "cue_is_active" ? L("is running") : L("was cancelled"));
        } else if (auto l = event ? label_for(kEvents, tag) : nullptr) {
            say(l);
        } else {
            print(readable_name(event ? tag.substr(6) : tag));
        }
        if (std::string_view(n.attribute("negate").value()) == "true") c.words.insert(c.words.begin(), {true, L("not:")});
        if (event || tag != "check_value")
            for (const char* attr : {"cue", "object", "actor", "group", "station", "buyer", "seller", "sector", "space", "faction", "otherfaction", "owner", "ware", "macro", "section", "class"})
                if (auto a = n.attribute(attr); a && !(tag.starts_with("cue_is_") && std::string_view(attr) == "cue")) {
                    print("(");
                    auto w = words_of(a.value(), reader);
                    c.words.insert(c.words.end(), w.begin(), w.end());
                    print(")");
                }
        for (auto& [attr, label] : {std::pair("exact", L("is")), std::pair("min", L("is at least")), std::pair("max", L("is at most"))})
            if (n.attribute(attr)) {
                say(label);
                auto w = words_of(n.attribute(attr).value(), reader);
                c.words.insert(c.words.end(), w.begin(), w.end());
            }
        for (auto a : n.attributes()) {
            const std::string_view name = a.name();
            if (name == "comment" || name == "line" || name == "control" || name == "screen" || name == "name" || name == "section" || name == "cue") continue;
            const auto before = c.values.size();
            literals(c.values, n, a.name());
            // numbers count where the condition measures; elsewhere they are the script's own codes
            if (name != "value" && name != "min" && name != "max" && name != "exact" && name != "amount")
                c.values.erase(std::remove_if(c.values.begin() + static_cast<std::ptrdiff_t>(before), c.values.end(),
                                              [](auto& v) { return v.type != MissionValueType::Ref; }), c.values.end());
        }
        out.push_back(std::move(c));
        for (auto k : n.children())
            if (k.type() == pugi::node_element) condition_of(out, k, depth + 1);
    }

    void game_value(MissionValue& v, const std::string& cue, const Place& p) const {
        auto it = same_shape.find(cue);
        if (it == same_shape.end() || !it->second) return;
        auto n = find_place(game_cues, p);
        if (!n) return;
        auto g = reader.at(n, p);
        const bool numbers = g && (g->type == MissionValueType::Number || g->type == MissionValueType::Integer) &&
                             (v.type == MissionValueType::Number || v.type == MissionValueType::Integer);
        if (!g || (g->type != v.type && !numbers) || g->unit != v.unit) return;
        v.has_game = true;
        v.game_text = g->text;
        v.game_display = g->display;
        if (g->type != v.type || numbers) v.type = g->type;  // 0.5 stays a decimal field when it is 1 at the moment
        if (numbers) v.min = std::min(v.min, g->min);
    }

    MissionValue located(MissionValue v, const pugi::xml_node& n, const std::string& attr, std::size_t index, std::string label) const {
        v.key = place_of(n) + "@" + attr + (index == std::string::npos ? "" : "#" + std::to_string(index));
        v.label = std::move(label);
        if (auto p = parse_place(v.key)) game_value(v, p->cue, *p);
        return v;
    }

    enum Accept { Texts = 1, Numbers = 2, Bools = 4, Strings = 8, Expressions = 16, Refs = 32 };

    // the editable values of one attribute; a variable set once elsewhere is followed to where it gets its value
    void add(MissionStep& step, const pugi::xml_node& n, const char* attr, std::string label, int accept, int depth = 0,
             const std::string& via = {}) const {
        auto a = n.attribute(attr);
        const std::string raw(trim(a.value()));
        if (!a || raw.empty() || raw == "null") return;
        auto put = [&](std::size_t index, std::string l) {
            auto v = reader.at(n, attr, index);
            if (!v) return;
            // a macro says what it is of: a ship, a sector
            if (v->type == MissionValueType::Ref && std::string_view(attr) == "macro")
                if (auto kind = find_entity_kind(v->ref)) l = kind->label;
            auto out = located(std::move(*v), n, attr, index, std::move(l));
            out.via = via;
            step.values.push_back(std::move(out));
        };
        if (auto tokens = text_tokens(raw); !tokens.empty()) {
            if (accept & Texts)
                for (std::size_t i = 0; i < tokens.size(); ++i) put(i, label);
            return;
        }
        if (depth < 3)
            if (auto def = followed(defs, raw)) {
                const auto before = step.values.size();
                add(step, def, "exact", label, accept & ~Expressions, depth + 1, owner_cue(def).attribute("name").value());
                if (step.values.size() != before) return;
            }
        auto v = reader.at(n, attr, std::string::npos);
        if (!v) return;
        int is = Expressions;
        switch (v->type) {
            case MissionValueType::Number:
            case MissionValueType::Integer: is = Numbers; break;
            case MissionValueType::Bool: is = Bools; break;
            case MissionValueType::String: is = Strings; break;
            case MissionValueType::Choice: is = Numbers; break;
            case MissionValueType::Ref: is = Refs; break;
            default: break;
        }
        if (accept & is) put(std::string::npos, std::move(label));
    }

    static std::string attribute_label(std::string_view attr) {
        auto l = label_for(kAttributes, attr);
        return l ? l : readable_name(attr);
    }

    // texts anywhere on the element, for elements without a treatment of their own
    void add_texts(MissionStep& step, const pugi::xml_node& n) const {
        for (auto a : n.attributes())
            if (std::string_view(a.name()) != "comment" && !text_tokens(a.value()).empty()) add(step, n, a.name(), attribute_label(a.name()), Texts);
    }

    void params(MissionStep& step, const pugi::xml_node& n) const {
        for (auto p : n.children("param")) {
            std::string_view name = p.attribute("name").value();
            const char* attr = p.attribute("value") ? "value" : "default";
            const bool internal = internal_name(name);
            add(step, p, attr, readable_name(name), (internal ? 0 : Texts | Numbers | Bools) | Refs);
        }
    }

    std::string objective_word(std::string_view action) const {
        if (!action.starts_with("objective.")) return {};
        for (auto& o : kObjectives)
            if (action.substr(10) == o.id) return reader.said({1004, o.text});
        return action == "objective.custom" || action == "objective.none" ? std::string() : readable_name(action.substr(10));
    }

    void objective_values(MissionStep& step, const pugi::xml_node& n) const {
        step.caption = objective_word(n.attribute("action").value());
        add(step, n, "customaction", L("Task"), Texts | Strings);
        add(step, n, "text", L("Text"), Texts | Strings | Expressions);
        add(step, n, "endtime", L("Ends after"), Numbers);
    }

    void mission_values(MissionStep& step, const pugi::xml_node& n) const {
        for (const char* attr : {"name", "description"}) add(step, n, attr, attribute_label(attr), Texts | Strings | Expressions);
        for (const char* attr : {"reward", "rewardtext", "difficulty", "duration"})
            add(step, n, attr, attribute_label(attr), Texts | Strings | Numbers | Expressions);
        add(step, n, "iconcaption", attribute_label("iconcaption"), Texts);
        add(step, n, "abortable", attribute_label("abortable"), Bools);
    }

    bool own = false;  // the project's own script: every step may go
    std::map<std::string, int, std::less<>> variables;  // how often each $name and each word stands in the script

    // every $name and word of the attributes at and below an element
    static void count_words(const pugi::xml_node& n, std::map<std::string, int, std::less<>>& out) {
        for (auto a : n.attributes()) {
            if (std::string_view(a.name()) == "comment") continue;
            const std::string_view v = a.value();
            for (std::size_t i = 0; i < v.size();) {
                if (v[i] != '$' && !is_word(v[i])) {
                    ++i;
                    continue;
                }
                std::size_t end = i + 1;
                while (end < v.size() && is_word(v[end])) ++end;
                const auto word = v.substr(i, end - i);
                if (auto it = out.find(word); it != out.end()) ++it->second;
                else out.emplace(word, 1);
                i = end;
            }
        }
        for (auto c : n.children())
            if (c.type() == pugi::node_element) count_words(c, out);
    }

    // what may be done with an element as a whole. In the game's scripts only what nothing else waits for or reads
    std::vector<std::string> abilities(const pugi::xml_node& n) const {
        static const std::set<std::string_view> plain{"show_notification", "write_to_logbook", "show_help", "reward_player", "add_inventory", "add_faction_relation"};
        const std::string_view tag = n.name();
        const bool block = std::string_view(n.attribute("comment").value()).starts_with("x4kit:");
        const bool frame = tag == "create_offer" || tag == "create_mission" || tag == "remove_mission" || tag == "update_mission" ||
                           tag == "update_offer" || tag == "objective" || tag == "param" || tag == "conditions";
        std::vector<std::string> can;
        if (tag == "delay") {
            can.push_back("remove");
            return can;
        }
        if (frame || !n.parent()) return can;
        const bool branch = tag == "do_if" || tag == "do_elseif" || tag == "do_else";
        // (only an action list can take a neighbour)
        const std::string_view parent = n.parent().name();
        const bool list = parent == "actions" || parent == "do_if" || parent == "do_else" || parent == "do_elseif" || parent == "do_all" || parent == "do_for_each";
        if (!list) return can;
        auto after = n.next_sibling();
        while (after && after.type() != pugi::node_element) after = after.next_sibling();
        const bool continued = std::string_view(after.name()) == "do_elseif" || std::string_view(after.name()) == "do_else";
        if (branch) {  // (without its "if" an "else" says nothing)
            if (!continued && may_go(n)) can.push_back("remove");
            return can;
        }
        can.push_back("after");
        const bool simple = plain.contains(tag) || block;
        if (simple || may_go(n)) can.push_back("remove");
        if (simple || (own && nothing_reads(n))) can.push_back("duplicate");
        if (plain.contains(tag) || block) {
            auto neighbour = [&](bool forward) {
                auto k = forward ? n.next_sibling() : n.previous_sibling();
                while (k && k.type() != pugi::node_element) k = forward ? k.next_sibling() : k.previous_sibling();
                return k;
            };
            auto steps_over = [](std::string_view t) { return t != "do_elseif" && t != "do_else"; };
            if (neighbour(false)) can.push_back("up");
            if (auto next = neighbour(true); next && steps_over(next.name())) can.push_back("down");
        }
        return can;
    }
    // the variables set at and below an element are read nowhere else in the script
    bool nothing_reads(const pugi::xml_node& n) const {
        std::map<std::string, int, std::less<>> inside;
        count_words(n, inside);
        bool free = true;
        each_set(n, [&](std::string_view v) {
            if (!v.starts_with("$")) {
                free = free && (own || v.find('$') == v.npos);  // player.entity.$x, md.Other.Cue.$y: who knows who reads it
                return;
            }
            std::size_t end = 1;
            while (end < v.size() && is_word(v[end])) ++end;
            const auto all = variables.find(v.substr(0, end));
            const auto here = inside.find(v.substr(0, end));
            free = free && (all == variables.end() || here == inside.end() || all->second <= here->second);
        });
        return free;
    }
    template <class F>
    static void each_set(const pugi::xml_node& n, F&& f) {
        for (const char* attr : {"name", "groupname", "result", "text", "counter", "list"})
            if (auto a = n.attribute(attr)) f(std::string_view(a.value()));
        for (auto c : n.children())
            if (c.type() == pugi::node_element) each_set(c, f);
    }
    // an action the course hangs on: it starts, ends or answers something
    static bool drives(const pugi::xml_node& n) {
        const std::string_view tag = n.name();
        for (auto part : {"cue", "mission", "offer", "conversation", "choice", "_actions", "include", "return", "break", "continue", "lua_event"})
            if (tag.find(part) != tag.npos) return true;
        return std::any_of(n.begin(), n.end(), [](const pugi::xml_node& c) { return c.type() == pugi::node_element && drives(c); });
    }
    bool may_go(const pugi::xml_node& n) const { return (own || !drives(n)) && nothing_reads(n); }
    // a whole step of a script: one nobody names, with nothing below it that others need
    bool cue_may_go(const pugi::xml_node& n) const {
        if (!step_kind(n).empty()) return true;
        if (std::string_view(n.name()) != "cue" || std::string_view(n.parent().parent().name()) != "cue") return false;
        if (n.child("cues").child("cue")) return false;
        auto named = variables.find(std::string_view(n.attribute("name").value()));
        if (named == variables.end() || named->second != 1) return false;
        for (auto list : n.children("actions"))
            if (drives(list)) return false;
        return nothing_reads(n);
    }

    // one element of an action list, and what stands under it
    void action(MissionCue& cue, const pugi::xml_node& n) {
        const std::string_view comment = n.attribute("comment").value();
        if (comment.starts_with("x4kit:") && std::string_view(n.name()) == "do_all") {
            // a building block of several actions is one step with all their values
            MissionCue inner;
            for (auto c : n.children())
                if (c.type() == pugi::node_element) action(inner, c);
            MissionStep s;
            s.kind = "create";
            s.place = place_of(n);
            s.can = abilities(n);
            s.condition = condition;
            if (!condition.empty() && condition != "else") s.words = words_of(condition, reader);
            const auto id = comment.substr(6);
            for (auto& b : mission_blocks())
                if (b.id == id) s.label = b.label;
            std::set<std::string> seen;
            for (auto& i : inner.steps)
                for (auto& v : i.values)
                    if (i.kind != "if" && seen.insert(v.type == MissionValueType::Ref ? v.ref + v.text : v.key).second) s.values.push_back(v);
            cue.steps.push_back(std::move(s));
            return;
        }
        const std::string_view tag = n.name();
        auto step = [&](const char* kind, const char* label, bool technical = false) -> MissionStep {
            MissionStep s;
            s.kind = kind;
            s.label = label;
            s.condition = condition;
            if (!condition.empty() && condition != "else") s.words = words_of(condition, reader);
            s.technical = technical;
            s.place = place_of(n);
            s.can = abilities(n);
            return s;
        };
        auto keep = [&](MissionStep s) { cue.steps.push_back(std::move(s)); };
        auto keep_filled = [&](MissionStep s) {
            if (!s.values.empty()) keep(std::move(s));
        };
        auto inside = [&](std::string under) {
            auto before = std::exchange(condition, std::move(under));
            for (auto c : n.children())
                if (c.type() == pugi::node_element) action(cue, c);
            condition = std::move(before);
        };

        if (tag == "debug_text" || tag == "patch" || tag == "assert") return;
        if (tag == "do_if" || tag == "do_elseif" || tag == "do_else" || tag == "do_while") {
            auto s = step("chance", L("Chance"));
            add(s, n, "chance", L("Chance"), Numbers);
            for (auto& v : s.values) {
                v.min = 0;
                v.max = 100;
                v.bar = true;
                if (v.unit.empty()) v.unit = "%";  // shown only; see edit()
            }
            keep_filled(std::move(s));
            const std::string value = n.attribute("value").value();
            if (tag != "do_else" && !value.empty()) {
                auto c = step("if", tag == "do_while" ? L("As long as") : L("Only if"));
                c.condition.clear();
                c.words = words_of(value, reader);
                for (auto& [attr, label] : {std::pair("exact", L("is")), std::pair("min", L("is at least")), std::pair("max", L("is at most"))})
                    if (n.attribute(attr)) {
                        c.words.push_back({true, label});
                        auto w = words_of(n.attribute(attr).value(), reader);
                        c.words.insert(c.words.end(), w.begin(), w.end());
                    }
                for (const char* attr : {"value", "exact", "min", "max"}) literals(c.values, n, attr);
                // a thing, a distance, a sum decide something a player sees; bare numbers are mostly states
                c.technical = std::none_of(c.values.begin(), c.values.end(), [](auto& v) { return v.type == MissionValueType::Ref || !v.unit.empty(); });
                keep_filled(std::move(c));
            }
            inside(tag == "do_else" ? "else" : value);
            return;
        }
        if (tag == "do_all" || tag == "do_for_each" || tag == "do_any" || tag == "actions") {
            // a loop that creates things: its count is how many
            if (tag == "do_all")
                if (auto count = number_literal(n.attribute("exact").value()); count && count->unit.empty() && !n.attribute("reverse"))
                    for (const char* what : {"create_ship", "create_station", "create_object", "create_npc", "drop_ware"})
                        if (auto made = n.select_node((std::string(".//") + what).c_str()).node()) {
                            auto s = step("amount", L("Amount"));
                            s.caption = readable_name(std::string_view(what).substr(std::string_view(what).find('_') + 1));
                            add(s, n, "exact", L("Amount"), Numbers);
                            keep_filled(std::move(s));
                            break;
                        }
            inside(condition);
            return;
        }
        if (tag == "create_offer" || tag == "create_mission" || tag == "update_mission" || tag == "update_offer") {
            const bool offer = tag.ends_with("offer"), update = tag.starts_with("update");
            auto s = step(offer ? (update ? "offer-update" : "offer") : update ? "mission-update" : "mission",
                          offer ? (update ? L("The offer changes") : L("Mission is offered"))
                                : update ? L("The mission changes") : L("Mission starts"));
            mission_values(s, n);
            keep(std::move(s));
            for (auto o : n.child("briefing").children("objective")) {
                auto b = step("briefing", L("Briefing"));
                b.place = place_of(o);
                objective_values(b, o);
                if (auto k = number_literal(o.attribute("step").value())) b.caption = k->number + (b.caption.empty() ? "" : " \xC2\xB7 " + b.caption);
                keep(std::move(b));
            }
            return;
        }
        if (tag == "set_objective") {
            auto s = step("objective", L("New objective"));
            objective_values(s, n);
            keep(std::move(s));
            return;
        }
        if (tag == "set_objective_from_briefing") {
            auto s = step("objective", L("Next objective of the briefing"));
            if (auto k = number_literal(n.attribute("step").value())) s.caption = k->number;
            keep(std::move(s));
            return;
        }
        if (tag == "remove_mission") {
            const std::string_view type = trim(n.attribute("type").value());
            keep(step("end", type == "completed" ? L("Mission completed") : type == "failed" ? L("Mission failed")
                           : type == "aborted" ? L("Mission aborted") : L("Mission is removed")));
            return;
        }
        if (tag == "reward_player" || tag == "transfer_money") {
            const bool reward = tag == "reward_player";
            auto s = step(reward ? "reward" : "money", reward ? L("Reward") : L("Money changes hands"));
            add(s, n, reward ? "money" : "amount", L("Money"), Numbers | Expressions);
            for (auto item : n.children("item")) add_item(s, item);
            keep(std::move(s));
            return;
        }
        if (tag == "add_inventory") {
            auto s = step("reward", L("Item"));
            add_item(s, n);
            keep(std::move(s));
            return;
        }
        if (tag == "add_faction_relation" || tag == "set_faction_relation") {
            auto s = step("relation", L("Relation changes"));
            for (const char* attr : {"faction", "otherfaction"}) add(s, n, attr, L("Faction"), Refs);
            const auto things = s.values.size();
            add(s, n, "value", L("Change"), Numbers | Expressions);
            for (auto i = things; i < s.values.size(); ++i) s.values[i].standing = s.values[i].type == MissionValueType::Number || s.values[i].type == MissionValueType::Integer;
            keep(std::move(s));
            return;
        }
        if (tag == "write_to_logbook") {
            auto s = step("message", L("Logbook entry"));
            for (const char* attr : {"title", "text"}) add(s, n, attr, attribute_label(attr), Texts | Strings);
            keep(std::move(s));
            return;
        }
        if (tag == "show_notification") {
            auto s = step("message", L("Notification"));
            add(s, n, "text", L("Text"), Texts | Strings);
            keep(std::move(s));
            return;
        }
        if (tag == "show_help") {
            auto s = step("message", L("Hint on screen"));
            s.caption = n.attribute("comment").value();
            // help texts stand on page 1012 by their number
            auto line = digits(trim(n.attribute("line").value()));
            for (auto t = n.child("text"); t || line; t = t ? t.next_sibling("text") : t) {
                if (t && !line) line = digits(trim(t.attribute("line").value()));
                if (auto v = line ? game_text({1012, *line}, L("Text")) : std::nullopt) {
                    s.values.push_back(std::move(*v));
                    s.caption.clear();
                }
                line.reset();
                if (!t) break;
            }
            add(s, n, "custom", L("Text"), Texts | Strings);
            add(s, n, "duration", L("Duration"), Numbers);
            keep(std::move(s));
            return;
        }
        if (tag.starts_with("add_player_choice")) {
            auto s = step("choice", L("Answer of the player"));
            for (const char* attr : {"text", "tooltip"}) add(s, n, attr, attribute_label(attr), Texts | Strings);
            keep_filled(std::move(s));
            return;
        }
        if (tag == "speak") {
            auto s = step("speech", L("Spoken"));
            spoken_lines(s, n);
            if (s.values.empty() && n.attribute("comment")) s.caption = n.attribute("comment").value();
            if (!s.values.empty()) s.caption.clear();  // the text stands in its field
            keep(std::move(s));
            return;
        }
        if (tag == "add_npc_line") {
            auto s = step("speech", L("Spoken in the conversation"));
            spoken_lines(s, n);
            if (!s.values.empty()) s.caption.clear();
            else if (n.attribute("comment")) s.caption = n.attribute("comment").value();
            keep(std::move(s));
            return;
        }
        if (tag == "find_sector" || tag == "find_cluster" || tag == "find_station" || tag == "find_station_by_true_owner" || tag == "find_ship") {
            auto s = step("find", L("Looks for"));
            s.caption = readable_name(n.attribute("name").value());
            for (auto a : n.attributes())
                if (std::string_view(a.name()) != "name" && std::string_view(a.name()) != "comment") add(s, n, a.name(), attribute_label(a.name()), Refs);
            keep_filled(std::move(s));
            inside(condition);
            return;
        }
        if (tag == "start_conversation") {
            auto s = step("speech", L("Conversation"));
            s.caption = readable_name(n.attribute("conversation").value());
            keep(std::move(s));
            return;
        }
        if (tag == "run_actions" || tag == "include_actions") {
            auto s = step("call", L("Runs"), true);
            s.caption = reference_name(n.attribute("ref").value());
            params(s, n);
            texts_first(cue, std::move(s));
            return;
        }
        if (tag == "create_order") {
            auto s = step("order", L("Order to a ship"), true);
            s.caption = string_literal(n.attribute("id").value()).value_or("");
            params(s, n);
            keep(std::move(s));
            return;
        }
        if (tag == "create_ship" || tag == "create_station" || tag == "create_object") {
            auto s = step("create", tag == "create_ship" ? L("Creates a ship") : tag == "create_station" ? L("Creates a station") : L("Creates an object"));
            s.caption = readable_name(n.attribute("macro").value());
            if (s.caption.starts_with("Macro ")) s.caption.erase(0, 6);
            if (s.caption.ends_with(" macro")) s.caption.resize(s.caption.size() - 6);
            add_texts(s, n);
            for (const char* attr : {"macro", "sector", "faction"}) {
                const auto had = s.values.size();
                add(s, n, attr, attribute_label(attr), Refs);
                if (attr[0] == 'm' && s.values.size() != had) s.caption.clear();
            }
            for (auto o : n.children("owner")) add(s, o, "exact", L("Faction"), Refs);
            keep(std::move(s));
            return;
        }
        if (tag == "set_value" || tag == "substitute_text") {
            const char* target = tag == "set_value" ? "name" : "text";
            const std::string_view name = n.attribute(target).value();
            auto s = step("value", L("Value"));
            s.caption = readable_name(name);
            if (tag == "substitute_text") {
                add(s, n, "source", L("Text"), Texts);
            } else if (!internal_name(name) && !n.attribute("operation")) {
                add(s, n, "exact", readable_name(name), Texts | Numbers | Refs);
                add(s, n, "min", L("At least"), Numbers);
                add(s, n, "max", L("At most"), Numbers);
                // a followed variable is shown where it is used; a start value of zero or one is the script's own business
                std::erase_if(s.values, [](const MissionValue& v) {
                    if (!v.via.empty()) return true;
                    double d = 1;
                    if (v.type == MissionValueType::Integer || v.type == MissionValueType::Number)
                        std::from_chars(v.text.data(), v.text.data() + v.text.size(), d);
                    else return false;
                    return d == 0 || (std::abs(d) == 1 && v.unit.empty());
                });
                // money and texts matter to a player; other numbers are the script's settings
                s.technical = std::none_of(s.values.begin(), s.values.end(), [](const MissionValue& v) {
                    return v.type == MissionValueType::Text || v.type == MissionValueType::Ref || v.unit == "Cr" || v.unit == "ct";
                });
            }
            keep_filled(std::move(s));
            for (auto r : n.children("replace")) {
                auto w = step("value", L("Value"));
                w.caption = readable_name(name);
                add_texts(w, r);
                keep_filled(std::move(w));
            }
            return;
        }
        // anything else that shows a text
        auto s = step("text", L("Text"));
        s.caption = readable_name(tag);
        add_texts(s, n);
        keep_filled(std::move(s));
        inside(condition);
    }

    // a call that hands texts over is part of the story, its other settings are not
    void texts_first(MissionCue& cue, MissionStep s) const {
        MissionStep texts = s;
        std::erase_if(texts.values, [](const MissionValue& v) { return v.type != MissionValueType::Text; });
        std::erase_if(s.values, [](const MissionValue& v) { return v.type == MissionValueType::Text; });
        if (!texts.values.empty()) {
            texts.technical = false;
            cue.steps.push_back(std::move(texts));
            if (s.values.empty()) return;
        }
        cue.steps.push_back(std::move(s));
    }

    void add_item(MissionStep& s, const pugi::xml_node& n) const {
        std::string_view ware = n.attribute("ware").value();
        if (ware.starts_with("ware.")) {
            const std::string id(ware.substr(5));
            auto row = wares ? wares->document_element().find_child_by_attribute("ware", "id", id.c_str()) : pugi::xml_node();
            auto key = parse_text_ref(row.attribute("name").value());
            const auto had = s.values.size();
            add(s, n, "ware", L("Ware"), Refs);
            if (s.values.size() == had) s.caption += (s.caption.empty() ? "" : ", ") + (key ? reader.said(*key) : readable_name(id));
        } else if (!ware.empty() && s.caption.empty()) {
            s.caption = readable_name(ware);
        }
        for (const char* attr : {"exact", "amount", "min", "max"}) add(s, n, attr, L("Amount"), Numbers | Expressions);
    }

    static std::string reference_name(std::string_view ref) {
        if (ref.starts_with("md.")) ref.remove_prefix(3);
        std::string out;
        for (std::size_t i = 0; i <= ref.size();) {
            auto dot = std::min(ref.find('.', i), ref.size());
            out += (out.empty() ? "" : " \xE2\x80\xBA ") + readable_name(ref.substr(i, dot - i));
            i = dot + 1;
        }
        return out;
    }

    void triggers(MissionCue& cue, const pugi::xml_node& conditions, bool root) const {
        if (!conditions) {
            if (!cue.library) cue.triggers.push_back({root ? L("the game loads the script") : L("the step above is done"), {}});
            return;
        }
        bool checks = false;
        std::set<std::pair<std::string, std::string>> seen;
        struct Walk : pugi::xml_tree_walker {
            std::vector<pugi::xml_node> events;
            bool checks = false;
            bool for_each(pugi::xml_node& n) override {
                std::string_view tag = n.name();
                if (tag.starts_with("event_")) events.push_back(n);
                else checks |= tag.starts_with("check_value") || tag.starts_with("find_") || tag.starts_with("check_age");
                return true;
            }
        } walk;
        pugi::xml_node(conditions).traverse(walk);
        checks = walk.checks;
        for (auto& e : walk.events) {
            std::string_view tag = e.name();
            MissionTrigger t;
            if (auto l = label_for(kEvents, tag)) t.label = l;
            else t.detail = readable_name(tag.substr(6));
            if (tag.starts_with("event_cue_")) t.detail = readable_name(e.attribute("cue").value());
            if (seen.emplace(t.label, t.detail).second) cue.triggers.push_back(std::move(t));
        }
        if (walk.events.empty() && checks) cue.triggers.push_back({L("a condition is met"), {}});
    }

    MissionCue cue(const pugi::xml_node& n, int depth, bool technical) {
        MissionCue c;
        c.name = n.attribute("name").value();
        c.title = readable_name(c.name);
        c.note = n.attribute("comment").value();
        c.depth = depth;
        c.library = std::string_view(n.name()) == "library";
        c.technical = technical;
        c.step = step_kind(n);
        if (!c.step.empty()) c.can = {"remove", "duplicate", "up", "down", "after"};
        else if (cue_may_go(n)) c.can = {"remove"};
        if (!n.attribute("ref") && !c.library) c.can.push_back("insert");
        if (n.attribute("ref")) c.calls = reference_name(n.attribute("ref").value());
        triggers(c, n.child("conditions"), depth == 0);
        for (auto k : n.child("conditions").children())
            if (k.type() == pugi::node_element) condition_of(c.conditions, k, 0);
        condition.clear();

        auto technical_step = [](const char* kind, const char* label) {
            MissionStep s;
            s.kind = kind;
            s.label = label;
            s.technical = true;
            return s;
        };
        auto check = technical_step("check", L("Checked again"));
        add(check, n, "checkinterval", L("Every"), Numbers);
        if (!check.values.empty()) c.steps.push_back(std::move(check));
        if (n.child("params")) {
            auto s = technical_step("settings", L("Settings of the caller"));
            params(s, n.child("params"));
            if (!s.values.empty()) c.steps.push_back(std::move(s));
        }
        if (n.child("param")) {  // a cue made from a library
            auto s = technical_step("call", L("Runs"));
            s.caption = c.calls;
            params(s, n);
            texts_first(c, std::move(s));
        }
        for (auto part : n.children()) {
            std::string_view tag = part.name();
            if (tag == "delay") {
                MissionStep s;
                s.kind = "wait";
                s.label = L("Waits");
                s.place = place_of(part);
                s.can = abilities(part);
                add(s, part, "exact", L("Time"), Numbers | Expressions);
                add(s, part, "min", L("At least"), Numbers | Expressions);
                add(s, part, "max", L("At most"), Numbers | Expressions);
                // less than a second only orders the script's own steps
                s.technical = std::all_of(s.values.begin(), s.values.end(), [](const MissionValue& v) {
                    return v.unit == "ms" || (v.unit == "s" && v.text.starts_with("0"));
                });
                if (!s.values.empty()) c.steps.push_back(std::move(s));
            } else if (tag == "actions") {
                action(c, part);
            }
        }
        return c;
    }
};

// --- variants of generic missions -----------------------------------------------------------------------------------------

// GM scripts keep their texts as page + variant offset + number: $TextOffsets.{30157} = table[{1000} = ..., {1100} = ...],
// $TextTable.$missionname = readtext.{$Page}.{$TextOffset + 1}
struct VariantTexts {
    std::vector<std::pair<std::uint32_t, std::vector<std::uint32_t>>> pages;  // page -> offsets
    std::vector<std::pair<std::uint32_t, std::string>> roles;                 // number -> variable name
    std::vector<std::uint32_t> shared;                                       // readtext.{$Page}.{100}
};

VariantTexts variants_of(const pugi::xml_document& doc) {
    VariantTexts out;
    struct Walk : pugi::xml_tree_walker {
        VariantTexts& out;
        explicit Walk(VariantTexts& o) : out(o) {}
        bool for_each(pugi::xml_node& n) override {
            std::string_view tag = n.name();
            if (tag != "set_value" && tag != "substitute_text") return true;
            const std::string_view name = n.attribute(tag == "set_value" ? "name" : "text").value();
            const std::string_view value = n.attribute(tag == "set_value" ? "exact" : "source").value();
            if (auto at = name.find("$TextOffsets.{"); at != std::string_view::npos && name.ends_with("}")) {
                auto page = digits(name.substr(at + 14, name.size() - at - 15));
                if (!page) return true;
                std::vector<std::uint32_t> offsets;
                for (auto i = value.find('{'); i != std::string_view::npos; i = value.find('{', i + 1)) {
                    auto end = value.find('}', i);
                    if (end == std::string_view::npos) break;
                    auto id = digits(trim(value.substr(i + 1, end - i - 1)));
                    if (id && trim(value.substr(end + 1)).starts_with("=")) offsets.push_back(*id);
                }
                if (!offsets.empty()) out.pages.emplace_back(*page, std::move(offsets));
                return true;
            }
            constexpr std::string_view kText = "readtext.{$Page}.{";
            for (auto i = value.find(kText); i != std::string_view::npos; i = value.find(kText, i + 1)) {
                auto end = value.find('}', i + kText.size());
                if (end == std::string_view::npos) break;
                auto inner = trim(value.substr(i + kText.size(), end - i - kText.size()));
                constexpr std::string_view kOffset = "$TextOffset";
                std::optional<std::uint32_t> id;
                if (inner.starts_with(kOffset)) {
                    auto rest = trim(inner.substr(kOffset.size()));
                    if (rest.starts_with("+")) id = digits(trim(rest.substr(1)));
                    if (id && std::none_of(out.roles.begin(), out.roles.end(), [&](auto& r) { return r.first == *id; }))
                        out.roles.emplace_back(*id, std::string(name.substr(std::min(name.rfind('$'), name.size()))));
                } else if ((id = digits(inner)) && std::find(out.shared.begin(), out.shared.end(), *id) == out.shared.end()) {
                    out.shared.push_back(*id);
                }
            }
            return true;
        }
    } walk(out);
    const_cast<pugi::xml_document&>(doc).traverse(walk);
    std::sort(out.roles.begin(), out.roles.end());
    if (out.roles.empty()) out.pages.clear();
    return out;
}

std::string role_label(std::string_view variable) {
    auto n = lower(variable);
    if (n == "$missionname") return L("Name");
    if (n == "$description" || n == "$missiondescription") return L("Description");
    if (n == "$objective" || n == "$objectivetext") return L("Objective");
    return readable_name(variable);
}

pugi::xml_node text_node(const pugi::xml_document& doc, TextKey k) {
    auto root = doc.document_element();
    const auto page = std::to_string(k.page), id = std::to_string(k.id);
    pugi::xml_node found;  // the last one wins, as in TextDb::add
    for (auto p : root.children("page"))
        if (page == p.attribute("id").value())
            for (auto t : p.children("t"))
                if (id == t.attribute("id").value()) found = t;
    return found;
}

bool same_number(std::string_view a, std::string_view b) {
    double x = 0, y = 0;
    std::from_chars(a.data(), a.data() + a.size(), x);
    std::from_chars(b.data(), b.data() + b.size(), y);
    return x == y;
}

}  // namespace

std::string readable_name(std::string_view id) {
    // the last part of a path of variables says what it is: "$TextTable.$missionname"
    if (auto dot = id.rfind("$"); dot != std::string_view::npos) id = id.substr(dot + 1);
    std::string out;
    for (std::size_t i = 0; i < id.size(); ++i) {
        char c = id[i];
        if (!is_word(c) || c == '_') {
            if (!out.empty() && out.back() != ' ') out += ' ';
            continue;
        }
        const bool boundary = i > 0 && is_upper(c) && (is_lower(id[i - 1]) || (is_upper(id[i - 1]) && i + 1 < id.size() && is_lower(id[i + 1])));
        if (boundary && !out.empty() && out.back() != ' ') out += ' ';
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (!out.empty() && is_lower(out[0])) out[0] = static_cast<char>(out[0] - 32);
    return out;
}

// --- the store ----------------------------------------------------------------------------------------------------------

MissionStore::MissionStore(std::shared_ptr<const GameFs> game, std::shared_ptr<const GameFs> base, std::string project_id,
                           std::function<std::shared_ptr<const TextDb>(int)> texts, std::shared_ptr<MissionScanCache> cache)
    : game_(std::move(game)), base_(std::move(base)), project_(std::move(project_id)), texts_(std::move(texts)),
      cache_(cache ? std::move(cache) : std::make_shared<MissionScanCache>()) {
    std::lock_guard lock(cache_->mutex);
    if (cache_->base != base_) {
        cache_->scans.clear();
        cache_->pages.clear();
        cache_->base = base_;
    }
}

std::shared_ptr<const pugi::xml_document> MissionStore::document(const std::string& path, bool with_project) const {
    // a file the project does not touch is the same in both views
    auto key = std::pair(normalize_path(path), with_project && touched(normalize_path(path)));
    {
        std::lock_guard lock(mutex_);
        if (auto it = documents_.find(key); it != documents_.end()) return it->second;
    }
    std::shared_ptr<const pugi::xml_document> doc = (key.second ? *game_ : *base_).merge_for_edit(key.first);
    std::lock_guard lock(mutex_);
    return documents_.emplace(key, doc).first->second;
}

std::string MissionStore::project_dir() const {
    for (auto& e : game_->extensions())
        if (!project_.empty() && e.id == project_) return e.dir;
    return project_;
}

bool MissionStore::touched(const std::string& path) const {
    if (project_.empty() || game_ == base_) return false;
    auto vf = game_->find(path);
    return vf && ((vf->base && vf->base->owner == project_) ||
                  std::any_of(vf->patches.begin(), vf->patches.end(), [&](auto& p) { return p.owner == project_; }));
}

const MissionScan& MissionStore::scan(const std::string& path) const {
    const bool own = touched(path);
    if (own) {
        std::lock_guard lock(mutex_);
        if (auto it = own_scans_.find(path); it != own_scans_.end()) return it->second;
    } else {
        std::lock_guard lock(cache_->mutex);
        if (auto it = cache_->scans.find(path); it != cache_->scans.end()) return it->second;
    }
    MissionScan s;
    try {
        auto doc = (own ? *game_ : *base_).merge_for_edit(path);
        auto root = doc->document_element();
        if (std::string_view(root.name()) == "mdscript") {
            s.script = root.attribute("name").value();
            std::vector<pugi::xml_node> missions;
            struct Walk : pugi::xml_tree_walker {
                std::vector<pugi::xml_node>& out;
                explicit Walk(std::vector<pugi::xml_node>& o) : out(o) {}
                bool for_each(pugi::xml_node& n) override {
                    std::string_view tag = n.name();
                    if (tag == "create_offer" || tag == "create_mission") out.push_back(n);
                    return true;
                }
            } walk(missions);
            root.traverse(walk);
            s.mission = !missions.empty();
            if (s.mission) {
                auto defs = definitions_of(*doc);
                std::set<std::string> seen;
                std::vector<std::string> quoted;  // not translated: a developer's helper, unless there is nothing else
                for (auto& m : missions) {
                    if (in_debug(m) || in_patch(m)) continue;
                    std::string name(trim(m.attribute("name").value()));
                    for (int i = 0; i < 3; ++i)
                        if (auto def = followed(defs, name)) name = trim(def.attribute("exact").value());
                    if (!name.empty() && (!text_tokens(name).empty() || string_literal(name)) && seen.insert(name).second)
                        (string_literal(name) ? quoted : s.names).push_back(name);
                }
                auto v = variants_of(*doc);
                for (auto& x : root.select_nodes("//@group[starts-with(., 'missiongroup.')]")) {
                    std::string group = x.attribute().value() + 13;
                    if (std::find(s.groups.begin(), s.groups.end(), group) == s.groups.end()) s.groups.push_back(std::move(group));
                }
                for (auto& x : root.select_nodes("//@line"))
                    if (auto line = digits(trim(x.attribute().value()))) s.lines.insert(*line);
                if (s.names.empty() && v.pages.empty()) s.names = std::move(quoted);
                for (auto& [page, offsets] : v.pages) {
                    s.pages.push_back(page);
                    for (auto o : offsets) s.variants.push_back({page, o + v.roles.front().first});
                }
            }
        }
    } catch (const Error&) {
        // a script that cannot be read is no mission to show; `verify` reports it
    }
    // (std::map nodes stay put: the reference outlives the lock)
    if (own) {
        std::lock_guard lock(mutex_);
        return own_scans_.emplace(path, std::move(s)).first->second;
    }
    std::lock_guard lock(cache_->mutex);
    return cache_->scans.emplace(path, std::move(s)).first->second;
}

bool MissionStore::own(const std::string& path) const {
    auto vf = game_->find(path);
    return !project_.empty() && vf && vf->base && vf->base->owner == project_;
}

bool MissionStore::is_mission(const std::string& path) const {
    auto p = normalize_path(path);
    return p.ends_with(".xml") && (p.starts_with("md/") || has(p, "/md/")) && scan(p).mission;
}

std::string MissionStore::readable(std::string_view expression, int lang) const {
    return Reader{texts_(lang), texts_(kEnglish)}.describe(expression);
}

MissionSummary MissionStore::summary(const std::string& path, const MissionScan& s, int lang) const {
    MissionSummary m;
    m.id = path;
    m.script = s.script;
    if (auto vf = game_->find(path); vf && vf->base) m.source = vf->base->owner;
    m.group = group_of(path, m.source);
    m.own = !project_.empty() && m.source == project_;
    if (m.own) m.group = L("Your own missions");
    std::set<std::string> seen;
    // (a mod may name a text it does not bring: "=ReadText999840-811110=" is no name)
    auto told = [](const std::string& name) { return !name.empty() && name.find("=ReadText") == std::string::npos; };
    for (auto& n : s.names)
        if (auto name = readable(n, lang); told(name) && seen.insert(name).second) m.missions.push_back(name);
    Reader reader{texts_(lang), texts_(kEnglish)};
    for (auto& k : s.variants) {
        if (!reader.db->raw(k) && !reader.english->raw(k)) continue;
        if (auto name = reader.said(k); seen.insert(name).second) m.missions.push_back(name);
    }
    // one mission names its script; a story of twenty is known by its own name
    // (nor does a developer's quoted English name a script: "mission guidance helper")
    const bool translated = !s.variants.empty() || (!s.names.empty() && !text_tokens(s.names[0]).empty());
    auto script = lower(s.script), file = path.substr(path.rfind('/') + 1);
    if (m.missions.size() == 1 && translated) m.name = m.missions[0];
    if (m.name.empty() && !s.groups.empty() && game_->find("libraries/missiongroups.xml")) {
        // a story's own name in the game: the group named like the script, else the first it names
        const auto own = file.substr(0, file.rfind('.'));
        auto& group = std::find(s.groups.begin(), s.groups.end(), own) != s.groups.end() ? own : s.groups[0];
        auto row = document("libraries/missiongroups.xml")->document_element().find_child_by_attribute("group", "id", group.c_str());
        if (auto key = parse_text_ref(row.attribute("name").value())) if (auto name = reader.said(*key); told(name)) m.name = name;
    }
    if (m.name.empty())
        if (auto label = label_for(kScripts, script)) {
            m.name = label;
            m.name_key = true;
        }
    if (m.name.empty()) m.name = script_title(s.script, path);
    m.modified = touched(path) && !m.own;
    if (!m.modified)
        for (auto& k : changed_texts())
            m.modified |= std::find(s.pages.begin(), s.pages.end(), k.page) != s.pages.end() || (is_line_page(k.page) && s.lines.contains(k.id));
    return m;
}

// A mod's own texts stand on a page of its own; then neither version of the file has to be read again to know that the
// game's are as they were. Any patch this does not see through counts as a change.
bool MissionStore::only_new_pages(const std::string& file) const {
    auto vf = game_->find(file);
    if (!vf || !base_->opens(file)) return false;
    std::set<std::uint32_t> named;
    for (auto& p : vf->patches) {
        if (p.owner != project_) continue;
        const auto patch = parse_xml(game_->read(p), p.origin());
        if (!is_diff_document(*patch)) return false;
        for (auto op : patch->document_element().children()) {
            if (op.type() != pugi::node_element) continue;
            const std::string_view sel = trim(op.attribute("sel").value());
            if (std::string_view(op.name()) == "add" && !op.attribute("type") && sel == "/language") {
                for (auto c : op.children())
                    if (c.type() == pugi::node_element) named.insert(c.attribute("id").as_uint());
                continue;
            }
            constexpr std::string_view head = "/language/page[@id='";
            if (!sel.starts_with(head)) return false;
            const auto id = digits(sel.substr(head.size(), std::min(sel.find('\'', head.size()), sel.size()) - head.size()));
            if (!id) return false;
            named.insert(*id);
        }
    }
    std::lock_guard lock(cache_->mutex);
    auto it = cache_->pages.find(file);
    if (it == cache_->pages.end()) {
        std::set<std::uint32_t> pages;
        const auto texts = base_->merge_xml(file).doc;
        for (auto p : texts->document_element().children("page")) pages.insert(p.attribute("id").as_uint());
        it = cache_->pages.emplace(file, std::move(pages)).first;
    }
    return std::none_of(named.begin(), named.end(), [&](auto id) { return it->second.contains(id); });
}

const std::set<TextKey>& MissionStore::changed_texts() const {
    {
        std::lock_guard lock(mutex_);
        if (changed_texts_) return *changed_texts_;
    }
    std::set<TextKey> out;
    if (!project_.empty() && game_ != base_)
        for (int l : TextDb::languages(*game_)) {
            const auto file = TextDb::path_for(l);
            if (!touched(file) || only_new_pages(file)) continue;
            TextDb now, before;  // (the documents are not kept: 20 MB each, for every language the mod speaks)
            now.add(*game_->merge_for_edit(file));
            before.add(*base_->merge_xml(file).doc);
            for (auto& [k, raw] : now.texts())
                if (auto old = before.raw(k); old && *old != raw) out.insert(k);
        }
    std::lock_guard lock(mutex_);
    if (!changed_texts_) changed_texts_ = std::move(out);
    return *changed_texts_;
}

std::vector<MissionSummary> MissionStore::list(int lang) const {
    std::vector<MissionSummary> out;
    for (auto& [path, vf] : game_->files()) {
        if (!vf.base || !path.ends_with(".xml") || !(path.starts_with("md/") || has(path, "/md/"))) continue;
        auto& s = scan(path);
        if (s.mission) out.push_back(summary(path, s, lang));
    }
    return out;
}

std::optional<MissionData> MissionStore::read(std::string_view id, int lang) const { return read(id, lang, {}); }

std::optional<MissionData> MissionStore::read(std::string_view id, int lang, const std::vector<MissionOp>& pending) const {
    const auto path = normalize_path(id);
    auto vf = game_->find(path);
    if (!vf || !vf->base || !is_mission(path)) return std::nullopt;
    EditedFiles files;
    std::shared_ptr<const TextDb> edited_texts;
    if (!pending.empty()) {
        files = edit(path, pending, lang);
        // new texts are shown before they are saved
        if (auto t = files.find(TextDb::path_for(lang)); t != files.end()) {
            auto db = std::make_shared<TextDb>();
            db->add(*t->second);
            edited_texts = db;
        }
    }
    std::shared_ptr<const pugi::xml_document> doc = files.contains(path) ? std::shared_ptr<const pugi::xml_document>(std::move(files[path])) : document(path);
    MissionData d;
    d.summary = summary(path, scan(path), lang);
    std::shared_ptr<const pugi::xml_document> base_doc, factions, wares;
    if (!d.summary.own) base_doc = document(path, false);
    auto library = [&](const char* file) { return game_->find(file) ? document(file) : nullptr; };
    factions = library("libraries/factions.xml");
    wares = library("libraries/wares.xml");

    auto places = library("libraries/mapdefaults.xml");
    Things things(wares.get(), factions.get(), places.get());
    Reader reader{edited_texts ? edited_texts : texts_(lang), texts_(kEnglish), &things};
    auto cues = cues_of(*doc);
    auto game_cues = base_doc ? cues_of(*base_doc) : CueMap();
    auto defs = definitions_of(*doc);
    Outline outline{reader, defs, game_cues, {}, factions.get(), wares.get(), {}, nullptr, {}, false, {}};
    // the texts without the project: the same ones as long as it changes none
    TextDb without;
    const auto text_file = TextDb::path_for(lang);
    if (touched(text_file)) without.add(*document(text_file, false));
    const auto saved_texts = texts_(lang);
    outline.game_texts = touched(text_file) ? &without : saved_texts.get();
    outline.own = d.summary.own;
    Outline::count_words(doc->document_element(), outline.variables);
    if (auto english = document(TextDb::path_for(kEnglish), false))
        for (auto page : english->document_element().children("page"))
            if (auto number = page.attribute("id").as_uint(); number > 10000 && number < 11000) {
                std::string_view who = page.attribute("title").value();
                if (auto slash = who.rfind(" / "); slash != std::string_view::npos) who = who.substr(slash + 3);
                outline.voices.emplace(number, std::string(who));
            }
    for (auto& [name, n] : cues)
        if (auto it = game_cues.find(name); it != game_cues.end()) outline.same_shape[name] = doc == base_doc || shape(n) == shape(it->second);

    std::function<void(const pugi::xml_node&, int, bool)> walk = [&](const pugi::xml_node& parent, int depth, bool technical) {
        for (auto n : parent.children()) {
            if (!is_cue(n)) continue;
            const bool aid = technical || has(lower(n.attribute("name").value()), "debug") || lower(n.attribute("name").value()).starts_with("patch");
            d.cues.push_back(outline.cue(n, depth, aid));
            for (auto inner : n.children("cues")) walk(inner, depth + 1, aid);
        }
    };
    for (auto top : doc->document_element().children("cues")) walk(top, 0, false);

    // A mission made here: its frame is an inner working, and each step one form with the fields of its building block
    if (d.summary.own && doc->document_element().child("cues").find_child_by_attribute("cue", "comment", "x4kit:mission")) {
        for (std::size_t i = 0; i < d.cues.size(); ++i) {
            auto& c = d.cues[i];
            static constexpr Named frame[] = {{"Start", L("Beginning")}, {"Offer", L("The offer")}, {"Accepted", L("The player accepts")},
                                              {"Aborted", L("The player gives up")}, {"Failed", L("The mission has failed")}, {"Completed", L("Everything is done")},
                                              {"OfferStationLost", L("The station with the offer is lost")}, {"Cleanup", L("Cleaning up")}};
            if (auto l = label_for(frame, c.name)) c.frame = l;
            c.technical |= !c.frame.empty() && c.name != "Offer" && c.name != "Completed";
            for (auto& s : c.steps) s.technical |= s.kind == "briefing";  // (it repeats the steps' tasks: relink_mission)
            if (c.step.empty()) continue;
            MissionStep all;
            all.kind = "task";
            all.label = block_of(c.step).label;
            std::set<std::string> seen, keys;
            auto take = [&](MissionCue& from) {
                for (auto& s : from.steps) {
                    for (auto v : s.values) {
                        static constexpr Named fields[] = {{"Deliver Ware", L("Ware")}, {"Deliver Amount", L("Amount")}, {"Target", L("Sector")},
                                                           {"Ship Faction", L("Faction")}, {"Attacker Faction", L("Attacked by")}, {"Attackers", L("Attackers")}};
                        if (v.type == MissionValueType::Bool || v.type == MissionValueType::Expression || s.kind == "if" || s.kind == "check") continue;
                        if (s.kind == "message") v.label = L("Reply");
                        if (s.kind == "choice") v.label = L("Answer of the player");
                        if (auto l = label_for(fields, v.label)) v.label = l;
                        if (v.label == "Owner") v.label = c.step == "destroy" ? L("Faction") : L("Station of");
                        if (c.step == "escort") {
                            // its two sectors, told apart by their place; how near the player must come is the block's own
                            if (v.key.contains("find_sector[1]")) v.label = L("Start");
                            if (v.key.contains("find_sector[2]")) v.label = L("Destination");
                            if (!v.unit.empty()) continue;
                        }
                        if (!keys.insert(v.key).second) continue;  // a variable used at several places
                        if (seen.insert(v.type == MissionValueType::Ref ? v.label : v.type == MissionValueType::Text ? v.text : v.key).second) all.values.push_back(std::move(v));
                    }
                }
            };
            take(c);
            for (std::size_t k = i + 1; k < d.cues.size() && d.cues[k].depth > c.depth; ++k) {
                take(d.cues[k]);
                d.cues[k].technical = true;
            }
            all.technical = false;
            c.steps.insert(c.steps.begin(), std::move(all));
            for (std::size_t s = 1; s < c.steps.size(); ++s) c.steps[s].technical = true;
        }
    }

    auto v = variants_of(*doc);
    if (!v.pages.empty()) {
        auto value = [&](TextKey k, std::string label) { return outline.game_text(k, std::move(label)); };
        for (auto& [page, offsets] : v.pages) {
            for (auto o : offsets) {
                MissionVariant one;
                for (auto& [n, role] : v.roles)
                    if (auto t = value({page, o + n}, role_label(role))) one.values.push_back(std::move(*t));
                if (one.values.empty()) continue;
                one.name = one.values[0].text;
                d.variants.push_back(std::move(one));
            }
            MissionVariant shared;
            for (auto n : v.shared)
                if (auto t = value({page, n}, L("Text"))) shared.values.push_back(std::move(*t));
            if (!shared.values.empty()) d.variants.push_back(std::move(shared));  // no name: used by every variant
        }
    }
    return d;
}

EditedFiles MissionStore::edit(std::string_view id, const std::vector<MissionChange>& changes, int lang) const {
    MissionOp values;
    values.kind = "values";
    values.changes = changes;
    return edit(id, std::vector<MissionOp>{std::move(values)}, lang);
}

EditedFiles MissionStore::edit(std::string_view id, const std::vector<MissionOp>& ops, int lang) const {
    const auto path = normalize_path(id);
    if (project_.empty()) throw Error("no project is open");
    if (!is_mission(path)) throw Error(std::string(id) + " is no mission script");
    EditedFiles files;
    bool steps = false;
    for (auto& op : ops) {
        if (op.kind == "values") change(files, path, op.changes, lang);
        else {
            restructure(files, path, op, lang);
            steps = true;
        }
    }
    if (steps) check(*document(path), *files.at(path));
    return files;
}

// per script (missions and AI) that reaches into others: "md.Script" for each, and every ".name" and ".$name" in it
std::shared_ptr<const MissionStore::ForeignNames> MissionStore::foreign_names() const {
    std::lock_guard lock(foreign_mutex_);
    if (foreign_) return foreign_;
    auto out = std::make_shared<ForeignNames>();
    auto is_script = [](std::string_view path) {  // md/x.xml, aiscripts/x.xml, also inside extensions/<id>/
        if (!path.ends_with(".xml")) return false;
        if (path.starts_with("extensions/")) path.remove_prefix(std::min(path.find('/', 11), path.size() - 1) + 1);
        return path.starts_with("md/") || path.starts_with("aiscripts/");
    };
    for (auto it = game_->files().begin(); it != game_->files().end(); ++it) {
        if (!is_script(it->first) || !it->second.base) continue;
        const auto doc = std::move(game_->merge_xml(it->first).doc);  // (with what the mod and the DLCs put in; not worth keeping)
        std::set<std::string> named;
        for (auto& x : doc->select_nodes("//@*")) {
            const std::string_view v = x.attribute().value();
            for (std::size_t i = v.find('.'); i != v.npos; i = v.find('.', i + 1)) {
                std::size_t end = i + 1;
                if (end < v.size() && v[end] == '$') ++end;
                while (end < v.size() && is_word(v[end])) ++end;
                if (end - i < 2) continue;
                named.emplace(v.substr(i, end - i));
                if (i >= 2 && v.substr(i - 2, 2) == "md" && (i == 2 || !is_word(v[i - 3]))) named.emplace(v.substr(i - 2, end - i + 2));
            }
        }
        if (std::any_of(named.begin(), named.end(), [](auto& s) { return s.starts_with("md."); })) out->emplace(it->first, std::move(named));
    }
    return foreign_ = std::move(out);
}

void MissionStore::check(const pugi::xml_document& before, const pugi::xml_document& after) const {
    std::shared_ptr<const Schema> schema;
    {
        std::lock_guard lock(mutex_);
        schema = schema_;
    }
    if (!schema) {
        schema = Schema::load(*game_, "libraries/md.xsd");
        std::lock_guard lock(mutex_);
        schema_ = schema;
    }
    // what the game's script already had is not this change's doing
    std::multiset<std::string> known;
    if (auto root = before.document_element())
        for (auto& p : schema->validate(root)) known.insert(p.message);
    for (auto& p : schema->validate(after.document_element())) {
        if (auto it = known.find(p.message); it != known.end()) {
            known.erase(it);
            continue;
        }
        throw Error("the game's schema does not allow this: " + p.path + " " + p.message);
    }
    const auto before_missing = missing_cues(before);
    for (auto& [name, node] : missing_cues(after))
        if (!before_missing.contains(name)) throw Error("another step still needs " + name);
}

void MissionStore::restructure(EditedFiles& files, const std::string& path, const MissionOp& op, int lang) const {
    DocumentSource source = [this](const std::string& p, bool with_project) { return document(p, with_project); };
    auto& doc = editable_document(files, source, path);
    const bool own = game_->find(path)->base->owner == project_;
    auto cues = cues_of(doc);
    // "Cue:actions[1]/reward_player[2]", or "Cue:" for the cue itself
    auto place = parse_place(op.at + "@");
    auto n = place ? find_place(cues, *place) : pugi::xml_node();
    if (!n) throw Error(op.at + " is not in this script");
    const bool on_cue = is_cue(n);
    auto element = [](pugi::xml_node k, bool forward) {
        do k = forward ? k.next_sibling() : k.previous_sibling();
        while (k && k.type() != pugi::node_element);
        return k;
    };

    // the same question the outline answered: may this be done here?
    Things none;
    Reader words{texts_(lang), texts_(kEnglish), &none};
    Definitions defs;
    CueMap no_game;
    Outline rules{words, defs, no_game, {}, nullptr, nullptr, {}, nullptr, {}, own, {}};
    Outline::count_words(doc.document_element(), rules.variables);
    auto can = [&](std::string_view what) {
        if (on_cue) {
            const bool step = !step_kind(n).empty();
            return what == "insert" ? !n.attribute("ref") : what == "remove" ? rules.cue_may_go(n) : step;
        }
        auto list = rules.abilities(n);
        return std::find(list.begin(), list.end(), what) != list.end();
    };

    if (op.kind == "insert") {
        auto& block = block_of(op.block);
        auto library = [&](const char* file) { return game_->find(file) ? document(file) : nullptr; };
        auto wares = library("libraries/wares.xml"), factions = library("libraries/factions.xml"), places = library("libraries/mapdefaults.xml");
        Things things(wares.get(), factions.get(), places.get());
        BlockMaker make{&things, [&](const std::string& t) { return write_project_text(files, source, project_, {}, escape_text(t), lang, game_.get()); }, {}};
        if (block.needs_mission) {
            // the mission of the nearest cue around that names one, else the only one the script has
            auto named = [](const pugi::xml_node& within, const char* deep) {
                std::set<std::string> found;
                for (auto& x : within.select_nodes((std::string(deep) + "[self::set_objective or self::create_mission or self::update_mission or self::create_offer or self::set_objective_from_briefing]/@cue").c_str()))
                    found.insert(x.attribute().value());
                return found;
            };
            for (auto c = owner_cue(n); c && make.mission_cue.empty(); c = owner_cue(c.parent()))
                if (auto found = named(c, "actions//*"); found.size() == 1) make.mission_cue = *found.begin();
            if (make.mission_cue.empty())
                if (auto found = named(doc.document_element(), ".//*"); found.size() == 1) make.mission_cue = *found.begin();
        }
        auto made = make_block(block, op.values, make, doc);
        auto root = made.document_element();
        if (block.where == "step") {
            // behind a step of the mission, or as its last one
            auto accepted = cues.find("Accepted");
            if (!own || accepted == cues.end() || !doc.document_element().child("cues").find_child_by_attribute("cue", "comment", "x4kit:mission"))
                throw Error("such a step belongs into a mission made here");
            auto list = accepted->second.child("cues");
            pugi::xml_node after = on_cue && !step_kind(n).empty() ? n : pugi::xml_node();
            if (!after)
                for (auto c : list.children("cue"))
                    if (!step_kind(c).empty()) after = c;
            auto step = root.first_child();
            if (after) list.insert_copy_after(step, after);
            else list.prepend_copy(step);
            relink_mission(doc);
            return;
        }
        if (block.id == "wait") {
            // time passes between two action lists of a cue
            auto cue = owner_cue(n);
            auto delay = root.first_child();
            if (on_cue || std::string_view(n.name()) == "delay") {
                auto last = cue.child("actions");
                while (last && last.next_sibling("actions")) last = last.next_sibling("actions");
                if (!last) throw Error("this step does nothing that could wait");
                // (a delay must be followed by actions)
                auto d = cue.insert_copy_after(delay, last);
                cue.insert_child_after("actions", d);
                return;
            }
            if (std::string_view(n.parent().name()) != "actions" || !is_cue(n.parent().parent()))
                throw Error("time can only pass between the actions of a step, not inside a condition or a loop");
            auto list = n.parent();
            auto d = cue.insert_copy_after(delay, list);
            auto rest = cue.insert_child_after("actions", d);
            while (auto k = n.next_sibling()) rest.append_move(k);
            return;
        }
        if (!can(on_cue ? "insert" : "after")) throw Error("nothing can be put there");
        if (on_cue) {
            auto list = n.child("actions");
            while (list && list.next_sibling("actions")) list = list.next_sibling("actions");
            if (!list) {  // the schema's order: conditions, delay, actions
                auto before = n.child("delay") ? n.child("delay") : n.child("conditions");
                list = before ? n.insert_child_after("actions", before) : n.prepend_child("actions");
            }
            // the frame of an own mission ends with its clean-up: a reward goes before it
            pugi::xml_node stop;
            if (own)
                for (auto k : list.children("remove_mission")) stop = k;
            for (auto k : root.children()) stop ? list.insert_copy_before(k, stop) : list.append_copy(k);
        } else {
            auto at = n;
            for (auto k : root.children()) at = n.parent().insert_copy_after(k, at);
        }
        return;
    }
    if (op.kind == "remove") {
        if (!can("remove")) throw Error("other parts of the script need this step");
        if (!own) {
            // md.Script.Cue.$name: other scripts may read what this one sets
            std::set<std::string> names;
            if (on_cue) names.insert("." + std::string(n.attribute("name").value()));
            Outline::each_set(n, [&](std::string_view v) {
                if (v.starts_with("$")) names.insert("." + std::string(v.substr(0, v.find('.'))));
            });
            const std::string script = doc.document_element().attribute("name").value();
            for (auto& [other, named] : *foreign_names()) {
                if (names.empty() || other == path || !named.contains("md." + script)) continue;
                for (auto& name : names)
                    if (named.contains(name)) throw Error(other + " needs this step");
            }
        }
        if (std::string_view(n.name()) == "delay") {
            // the action lists before and after it become one again
            auto cue = n.parent();
            auto before = element(n, false), after = element(n, true);
            cue.remove_child(n);
            if (std::string_view(before.name()) == "actions" && std::string_view(after.name()) == "actions") {
                while (auto k = after.first_child()) before.append_move(k);
                cue.remove_child(after);
            }
            return;
        }
        if (on_cue && step_kind(n).empty()) {
            auto list = n.parent();
            list.remove_child(n);
            if (!list.first_child()) list.parent().remove_child(list);
            return;
        }
        if (on_cue) {
            std::size_t steps = 0;
            for (auto c : n.parent().children("cue")) steps += !step_kind(c).empty();
            if (steps < 2) throw Error("a mission needs at least one step");
        }
        n.parent().remove_child(n);
        relink_mission(doc);
        return;
    }
    if (op.kind == "move") {
        const bool down = op.by > 0;
        auto other = element(n, down);
        while (on_cue && other && step_kind(other).empty()) other = element(other, down);
        // an "if" and its "else" are one thing to step over
        auto otherwise = [](const pugi::xml_node& k) { return std::string_view(k.name()) == "do_elseif" || std::string_view(k.name()) == "do_else"; };
        if (!on_cue && down)
            while (otherwise(element(other, true))) other = element(other, true);
        if (!on_cue && !down)
            while (otherwise(other)) other = element(other, false);
        if (!other || !can(down ? "down" : "up")) throw Error("it cannot move further");
        down ? n.parent().insert_move_after(n, other) : n.parent().insert_move_before(n, other);
        relink_mission(doc);
        return;
    }
    if (op.kind == "duplicate") {
        if (!can("duplicate")) throw Error("this step cannot be there twice");
        auto copy = n.parent().insert_copy_after(n, n);
        if (on_cue) {
            // its cues need names of their own: Step_2, Step_2_Run ... with the next free number
            const std::string old = n.attribute("name").value();
            int k = 1;
            while (cues.contains("Step_" + std::to_string(k))) ++k;
            const std::string fresh = "Step_" + std::to_string(k), old_section = "x4kit_step_" + old.substr(old.rfind('_') + 1) + "'";
            for (auto& x : copy.select_nodes(".//@* | @*")) {
                std::string v = x.attribute().value();
                if (v == old || v.starts_with(old + "_") || v.starts_with(old + ".")) v.replace(0, old.size(), fresh);
                if (auto at = v.find(old_section); at != std::string::npos) v.replace(at, old_section.size(), "x4kit_step_" + std::to_string(k) + "'");
                else if (v + "'" == old_section) v = "x4kit_step_" + std::to_string(k);
                x.attribute().set_value(v.c_str());
            }
            relink_mission(doc);
        }
        return;
    }
    throw Error("unknown operation " + op.kind);
}

EditedFiles MissionStore::create(const NewMission& mission, int lang) const {
    if (project_.empty()) throw Error("no project is open");
    if (mission.file.empty() || mission.file.size() > 60 || !std::all_of(mission.file.begin(), mission.file.end(), [](char c) { return is_word(c); }))
        throw Error("a file name holds letters, digits and _ only");
    if (mission.steps.empty()) throw Error("a mission needs at least one step");
    const auto path = "extensions/" + normalize_path(project_dir()) + "/md/" + lower(mission.file) + ".xml";
    if (game_->find(path) || game_->find("md/" + lower(mission.file) + ".xml")) throw Error("there is a script " + lower(mission.file) + ".xml already");
    DocumentSource source = [this](const std::string& p, bool with_project) { return document(p, with_project); };
    EditedFiles files;
    auto library = [&](const char* file) { return game_->find(file) ? document(file) : nullptr; };
    auto wares = library("libraries/wares.xml"), factions = library("libraries/factions.xml"), places = library("libraries/mapdefaults.xml");
    Things things(wares.get(), factions.get(), places.get());
    BlockMaker make{&things, [&](const std::string& t) { return write_project_text(files, source, project_, {}, escape_text(t), lang, game_.get()); }, "Start"};
    // the script's name must be the only one of its kind among all mods: it carries the project's
    std::string script = "X4K_";
    for (char c : project_ + "_" + mission.file) script += is_word(c) ? c : '_';
    auto doc = make_mission(script, mission.values, make);
    auto list = doc->select_node("//cue[@name='Accepted']/cues").node();
    pugi::xml_node last;
    for (auto& [id, values] : mission.steps) {
        auto& block = block_of(id);
        if (block.where != "step") throw Error(id + " is no step of a mission");
        auto made = make_block(block, values, make, *doc);
        auto step = made.document_element().first_child();
        last = last ? list.insert_copy_after(step, last) : list.prepend_copy(step);
    }
    relink_mission(*doc);
    check(pugi::xml_document(), *doc);
    files[path] = std::move(doc);
    return files;
}

EditedFiles MissionStore::remove(std::string_view id) const {
    const auto path = normalize_path(id);
    auto vf = game_->find(path);
    if (project_.empty() || !vf || !vf->base || vf->base->owner != project_) throw Error(std::string(id) + " is no script of this mod");
    EditedFiles files;
    files[path] = nullptr;  // write_project_files takes the file away
    return files;
}

void MissionStore::change(EditedFiles& files, const std::string& path, const std::vector<MissionChange>& changes, int lang) const {
    DocumentSource source = [this](const std::string& p, bool with_project) { return document(p, with_project); };
    const bool own = game_->find(path)->base->owner == project_, fresh = !files.contains(path);
    auto library = [&](const char* file) { return game_->find(file) ? document(file) : nullptr; };
    auto wares = library("libraries/wares.xml"), factions = library("libraries/factions.xml"), places = library("libraries/mapdefaults.xml");
    Things things(wares.get(), factions.get(), places.get());
    // texts a change before this one wrote count, too
    std::shared_ptr<const TextDb> edited_texts;
    if (auto t = files.find(TextDb::path_for(lang)); t != files.end()) {
        auto db = std::make_shared<TextDb>();
        db->add(*t->second);
        edited_texts = db;
    }
    Reader reader{edited_texts ? edited_texts : texts_(lang), texts_(kEnglish), &things};
    auto& doc = editable_document(files, source, path);
    auto cues = cues_of(doc);
    bool script_changed = false;

    // how often each text stands in the script now: a text of the mod that two places share must not change for one
    std::map<std::string, int> uses;
    for (auto& x : doc.select_nodes("//@*[contains(., '{')]"))
        if (std::string_view(x.attribute().name()) != "comment")
            for (auto& t : text_tokens(x.attribute().value())) ++uses["{" + std::to_string(t.key.page) + "," + std::to_string(t.key.id) + "}"];
    std::optional<TextUses> elsewhere;  // the same in the mod's other files, menus and panels
    std::optional<std::uint32_t> own_page;  // (asked at the first text: it needs the game's texts, 20 MB)
    // In a mission made here the briefing names every step's $Task once more, and a pause shows it as its objective: they
    // follow it, unless they say something else or are changed themselves
    struct Follower {
        pugi::xml_attribute task, copy;
        std::string was;
    };
    std::vector<Follower> followers;
    std::map<std::string, std::string> shown;  // key of a change -> the text its place names now
    {
        std::vector<pugi::xml_attribute> edited;
        for (auto& c : changes)
            if (auto p = parse_place(c.key))
                if (auto a = find_place(cues, *p).attribute(p->attr.c_str())) {
                    edited.push_back(a);
                    const auto tokens = text_tokens(a.value());
                    if (p->index < tokens.size()) shown[c.key] = "{" + std::to_string(tokens[p->index].key.page) + "," + std::to_string(tokens[p->index].key.id) + "}";
                }
        const auto start = own ? doc.document_element().child("cues").find_child_by_attribute("cue", "comment", "x4kit:mission") : pugi::xml_node();
        if (start) {
            auto steps = start.select_nodes(".//cue[starts-with(@comment, 'x4kit:step:')]");
            steps.sort();  // (in this order relink_mission numbers them)
            int number = 0;
            for (auto& x : steps) {
                ++number;
                const auto task = x.node().select_node("actions/set_value[@name='$Task']/@exact").attribute();
                auto add = [&](const pugi::xml_attribute& copy) {
                    if (task && copy && std::string_view(copy.value()) == task.value() && std::none_of(edited.begin(), edited.end(), [&](auto& at) { return at == copy; }))
                        followers.push_back({task, copy, task.value()});
                };
                for (auto& o : start.select_nodes(".//create_offer/briefing/objective"))
                    if (o.node().attribute("step").as_int() == number) add(o.node().attribute("customaction"));
                for (auto& o : x.node().select_nodes("actions/set_objective[@action='objective.wait']/@text")) add(o.attribute());
            }
        }
    }
    std::map<std::string, std::string> written;  // new readable text -> its reference: one text for all places set alike

    // Of several numbers in one expression the last goes first: one set to 0 or 1 is no longer counted among them, and
    // those behind it would be looked for in the wrong place
    std::vector<const MissionChange*> ordered;
    for (auto& c : changes) ordered.push_back(&c);
    {
        auto split = [](const std::string& key) {
            const auto at = key.rfind('~');
            const auto n = at == key.npos ? std::nullopt : digits(std::string_view(key).substr(at + 1));
            return std::pair(n ? key.substr(0, at) : key, n.value_or(0));
        };
        std::map<std::string, std::size_t> first;
        for (auto& c : changes) first.emplace(split(c.key).first, first.size());
        std::stable_sort(ordered.begin(), ordered.end(), [&](auto* a, auto* b) {
            const auto x = split(a->key), y = split(b->key);
            return x.first == y.first ? x.second > y.second : first.at(x.first) < first.at(y.first);
        });
    }

    for (auto* change : ordered) {
        auto& c = *change;
        auto refuse = [&](const std::string& why) { throw Error(c.key + ": '" + c.text.substr(0, 80) + "' " + why); };
        if (auto k = parse_text_key(c.key)) {
            // only the texts the script's variants name, not any text of the game
            auto data = scan(path);
            const bool line = (is_line_page(k->page) || (own && k->page >= 900000)) && (data.lines.contains(k->id) || own);
            if (!line && std::find(data.pages.begin(), data.pages.end(), k->page) == data.pages.end()) refuse("is no text of this mission");
            if (c.was && *c.was != reader.text_of(*k, true)) refuse("was changed in the meantime");
            if (trim(c.text).empty()) refuse("is empty");
            const auto file = TextDb::path_for(lang);
            auto& texts = editable_document(files, source, file);
            auto base_node = text_node(*document(file, false), *k);
            auto node = text_node(texts, *k);
            std::string raw = escape_text(c.text);
            // back to the game's wording: its own notes and references return with it
            if (base_node) {
                TextDb one;
                pugi::xml_document d;
                d.append_child("language").append_copy(base_node.parent());
                one.add(d);
                ResolveOptions opt;
                opt.gender_forms = false;
                opt.fallback = reader.db.get();
                if (editable_text(text(one, *k, opt)) == c.text) raw = direct_text(base_node);
            }
            if (!node) {  // this language has no such text yet
                auto root = texts.document_element();
                auto page = root.find_child_by_attribute("page", "id", std::to_string(k->page).c_str());
                if (!page) (page = root.append_child("page")).append_attribute("id").set_value(k->page);
                (node = page.append_child("t")).append_attribute("id").set_value(k->id);
            }
            node.text().set(raw.c_str());
            continue;
        }
        auto p = parse_place(c.key);
        auto n = p ? find_place(cues, *p) : pugi::xml_node();
        auto now = n ? reader.at(n, *p) : std::nullopt;
        if (!now) throw Error(c.key + " is not in this script");
        if (c.was && *c.was != now->text) refuse("was changed in the meantime");
        auto attr = n.attribute(p->attr.c_str());
        std::string value(c.text);
        // one literal of the expression is exchanged, or the whole of it
        const std::string whole = attr.value();
        std::size_t from = 0, length = whole.size();
        if (p->literal != std::string::npos) {
            auto token = literal_tokens(whole).at(p->literal);
            from = token.pos;
            length = token.len;
        }
        switch (now->type) {
            case MissionValueType::Ref:
                if (value == now->text) continue;
                value = things.literal(trim(std::string_view(whole).substr(from, length)), value);
                if (value.empty()) refuse("is nothing the script can name here");
                break;
            case MissionValueType::Text: {
                const std::string raw = attr.value();
                auto token = text_tokens(raw).at(p->index);
                auto as_reference = text_tokens(value);
                std::string next;
                if (as_reference.size() == 1 && as_reference[0].len == value.size()) next = value;
                else {
                    if (trim(value).empty()) refuse("is empty");
                    if (value == now->display) continue;
                    auto& known = written[value];
                    if (known.empty()) {
                        auto current = "{" + std::to_string(token.key.page) + "," + std::to_string(token.key.id) + "}";
                        bool shared = false;
                        if (!own_page) own_page = project_text_page(source, project_);
                        if (token.key.page == *own_page) {
                            std::set<std::string> same;  // the places that name it and get the same words
                            for (auto& o : changes)
                                if (auto at = shown.find(o.key); o.text == c.text && at != shown.end() && at->second == current) same.insert(o.key);
                            auto count = static_cast<int>(same.size());
                            for (auto& f : followers)
                                for (auto& key : same) {
                                    const auto at = parse_place(key);
                                    count += find_place(cues, *at).attribute(at->attr.c_str()) == f.task;
                                }
                            if (!elsewhere) elsewhere = project_text_uses(*game_, project_, {path});
                            shared = uses[current] > count || elsewhere->contains(token.key);
                        }
                        known = change_project_text(files, source, *game_, project_, current, escape_text(value), lang, shared);
                    }
                    next = known;  // (as {page,id} also where the script wrote readtext: EntityStore::unused_texts looks for it)
                }
                if (raw.compare(token.pos, token.len, next) == 0) continue;
                attr.set_value((raw.substr(0, token.pos) + next + raw.substr(token.pos + token.len)).c_str());
                script_changed = true;
                continue;
            }
            case MissionValueType::Number:
            case MissionValueType::Integer: {
                auto num = number_literal(value);
                if (!num || !num->unit.empty()) refuse("is not a number");
                double v = 0;
                auto end = std::from_chars(num->number.data(), num->number.data() + num->number.size(), v);
                if (end.ec != std::errc{} || !std::isfinite(v)) refuse("is not a number");
                // (a value that was a decimal in the game may take one again)
                auto base_node = own ? pugi::xml_node() : find_place(cues_of(*document(path, false)), *p);
                auto before = base_node ? reader.at(base_node, *p) : std::nullopt;
                auto game = before ? number_literal(before->text) : std::nullopt;
                if (now->type == MissionValueType::Integer && has(num->number, ".") && !(game && has(game->number, "."))) {
                    if (std::floor(v) != v) refuse("is not a whole number");
                    num->number.resize(num->number.find('.'));
                }
                if (v < now->min && !(game && game->number.starts_with("-"))) refuse("must not be negative");
                if (p->attr == "chance" && v < 0 && !(game && game->number.starts_with("-"))) refuse("must not be negative");
                if (p->attr == "chance" && v > 100) refuse("is more than 100");
                if (same_number(num->number, now->text)) num->number = now->text;  // no edit for another spelling
                if (game && same_number(num->number, game->number)) num->number = game->number;
                // (the scripts write a marked decimal with its point: 2.0f)
                if ((now->unit == "f" || now->unit == "LF") && !has(num->number, ".")) num->number += ".0";
                value = num->number + now->unit;
                break;
            }
            case MissionValueType::Bool:
                if (value != "true" && value != "false") refuse("is not true or false");
                break;
            case MissionValueType::Choice:
                if (!Reader::level_of(value)) refuse("is no difficulty");
                break;
            case MissionValueType::String:
                if (value == now->text) continue;
                value = quote(value);
                break;
            default:
                value = trim(value);
                if (value.empty()) refuse("is empty");
                check_expression(value);
        }
        if (trim(std::string_view(whole).substr(from, length)) != value) {
            attr.set_value((whole.substr(0, from) + value + whole.substr(from + length)).c_str());
            script_changed = true;
        }
    }
    for (auto& f : followers)
        if (f.was != f.task.value()) f.copy.set_value(f.task.value());
    // (an own script is written whole: touched for nothing it would only be formatted anew)
    if (!script_changed && fresh) files.erase(path);
}

EditedFiles MissionStore::revert(std::string_view id, int lang) const {
    const auto path = normalize_path(id);
    auto d = read(path, lang);
    if (!d) throw Error(std::string(id) + " does not exist");
    if (d->summary.own) throw Error("this script is the mod's own file: the game has none to go back to");
    std::vector<MissionChange> texts;
    std::set<std::string> seen;
    auto back = [&](const MissionValue& t) {
        if (t.type == MissionValueType::GameText && t.text != t.game_text && seen.insert(t.key).second) texts.push_back({t.key, t.game_text, {}});
    };
    for (auto& v : d->variants)
        for (auto& t : v.values) back(t);
    for (auto& c : d->cues)
        for (auto& s : c.steps)
            for (auto& t : s.values) back(t);
    EditedFiles files = texts.empty() ? EditedFiles() : edit(path, texts, lang);
    if (touched(path)) files[path] = clone(*document(path, false));  // whole, so changes the outline does not show go too
    return files;
}

std::vector<MissionProjectChange> MissionStore::project_changes(int lang) const {
    std::vector<MissionProjectChange> out;
    if (project_.empty() || game_ == base_) return out;
    auto pay = rewards(lang);
    std::set<std::string> shares;  // scripts whose change is told as their share of the reward
    auto reward = [&](const MissionValue& v, const std::string& where) {  // (`where`: maybe a catalog key)
        if (!v.has_game || v.text == v.game_text) return false;
        auto shown = [&](const std::string& text) {
            double n = 0;
            if (v.percent && std::from_chars(text.data(), text.data() + text.size(), n).ec == std::errc{}) return std::format("{:.6g} %", n * 100);
            return v.unit.empty() ? text : text + " " + v.unit;
        };
        out.push_back({kRewardScript, L("What missions pay"), where, v.key, v.label, shown(v.game_text), shown(v.text)});
        return true;
    };
    const Reader names{texts_(lang), texts_(kEnglish)};
    for (auto& r : pay.values) {
        auto level = Reader::level_of(r.level);
        reward(r.value, level ? names.text_of({1001, 4001 + *level}) : "");
    }
    for (auto& s : pay.shares)
        if (reward(s.value, s.mission.name)) shares.insert(s.mission.id);
    // scripts the project patches, and generic missions whose texts it changes
    for (auto& s : list(lang)) {
        if (!s.modified && !s.own) continue;
        MissionProjectChange c;
        c.id = s.id;
        c.name = s.name;
        if (s.own) {
            out.push_back(c);
            continue;
        }
        auto d = read(s.id, lang);
        std::set<std::string> seen;  // a variable shows at each place that uses it
        const auto before = out.size();
        auto add = [&](const MissionValue& v, const std::string& where) {
            if (!v.has_game || v.text == v.game_text || !seen.insert(v.key).second) return;
            c.where = where;
            c.key = v.key;
            c.label = v.label;
            auto words = [&](const std::string& text, const std::string& display) {
                return !display.empty() ? display : v.unit.empty() ? text : text + " " + v.unit;
            };
            c.before = words(v.game_text, v.game_display);
            c.after = words(v.text, v.display);
            out.push_back(c);
        };
        for (auto& v : d->variants)
            for (auto& t : v.values) add(t, v.name);
        for (auto& cue : d->cues) {
            for (auto& con : cue.conditions)
                for (auto& v : con.values) add(v, cue.title);
            for (auto& st : cue.steps)
                for (auto& v : st.values) add(v, v.via.empty() ? cue.title : readable_name(v.via));
        }
        if (out.size() == before && !shares.contains(s.id)) out.push_back({s.id, s.name, {}, {}, {}, {}, {}});
    }
    return out;
}

}  // namespace x4
