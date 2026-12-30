#pragma once
// What the mission code knows of Mission Director scripts: expressions and the literals in them, places by cue name,
// readable names. Shared by the outline (mission.cpp), the words of conditions and the building blocks.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "x4/entity.h"
#include "x4/error.h"
#include "x4/mission.h"

namespace x4::md {

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }
inline bool is_upper(char c) { return c >= 'A' && c <= 'Z'; }
inline bool is_lower(char c) { return c >= 'a' && c <= 'z'; }
inline bool is_word(char c) { return is_digit(c) || is_upper(c) || is_lower(c) || c == '_'; }

inline std::string_view trim(std::string_view s) {
    auto a = s.find_first_not_of(" \t\r\n");
    return a == std::string_view::npos ? std::string_view() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
inline std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (is_upper(c)) c = static_cast<char>(c + 32);
    return out;
}
inline bool has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }

// --- expressions ------------------------------------------------------------------------------------------------------

inline std::optional<std::uint32_t> digits(std::string_view s) {
    std::uint32_t v = 0;
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    return !s.empty() && ec == std::errc{} && p == s.data() + s.size() ? std::optional(v) : std::nullopt;
}

// a text the expression names outright: {30254,1001} or readtext.{30254}.{1001}
struct TextToken {
    std::size_t pos = 0, len = 0;
    TextKey key;
    bool readtext = false;
};

inline std::vector<TextToken> text_tokens(std::string_view e) {
    std::vector<TextToken> out;
    constexpr std::string_view kRead = "readtext.{";
    bool quoted = false;
    for (std::size_t i = 0; i < e.size(); ++i) {
        if (quoted && e[i] == '\\') {
            ++i;
            continue;
        }
        if (e[i] == '\'') quoted = !quoted;
        if (quoted) continue;  // braces inside a quoted text are that text's
        if (e[i] == '{') {
            auto end = e.find('}', i);
            if (end == std::string_view::npos) break;
            if (auto key = parse_text_ref(e.substr(i, end - i + 1))) {
                out.push_back({i, end - i + 1, *key, false});
                i = end;
            }
        } else if (e.substr(i).starts_with(kRead) && (i == 0 || !is_word(e[i - 1]))) {
            auto a = e.find('}', i);
            if (a == std::string_view::npos || !e.substr(a).starts_with("}.{")) continue;
            auto b = e.find('}', a + 1);
            if (b == std::string_view::npos) continue;
            auto page = digits(trim(e.substr(i + kRead.size(), a - i - kRead.size())));
            auto id = digits(trim(e.substr(a + 3, b - a - 3)));
            if (!page || !id) continue;  // computed: $Page
            out.push_back({i, b - i + 1, {*page, *id}, true});
            i = b;
        }
    }
    return out;
}

// a literal inside a longer expression: `$Ship.distanceto.{$Station} lt 5km`, `event.param.ware == ware.energycells`
struct LiteralToken {
    std::size_t pos = 0, len = 0;
    std::string prefix;  // "ware", "faction", "macro"; empty: a number
};
inline constexpr std::string_view kThingPrefixes[] = {"ware", "faction", "macro"};
std::vector<LiteralToken> literal_tokens(std::string_view e, std::span<const std::string_view> prefixes = kThingPrefixes);

struct NumberLiteral {
    std::string number, unit;
};
// "30s", "50000Cr", "-0.5", "5km"; the unit is one X4's expressions know
inline std::optional<NumberLiteral> number_literal(std::string_view s) {
    s = trim(s);
    std::size_t i = s.starts_with("-") ? 1 : 0, start = i;
    bool dot = false;
    while (i < s.size() && (is_digit(s[i]) || (s[i] == '.' && !dot && i > start))) dot |= s[i++] == '.';
    if (i == start || s[i - 1] == '.') return std::nullopt;
    static const std::set<std::string_view> units{"", "ms", "s", "min", "h", "Cr", "ct", "m", "km", "deg", "f", "L", "LF"};
    auto unit = trim(s.substr(i));
    if (!units.contains(unit)) return std::nullopt;
    return NumberLiteral{std::string(s.substr(0, i)), std::string(unit)};
}

// 'text' as one literal -> its content
inline std::optional<std::string> string_literal(std::string_view s) {
    s = trim(s);
    if (s.size() < 2 || s.front() != '\'' || s.back() != '\'') return std::nullopt;
    std::string out;
    for (std::size_t i = 1; i + 1 < s.size(); ++i) {
        if (s[i] == '\'') return std::nullopt;  // two literals with something between them
        if (s[i] == '\\' && i + 2 < s.size() && (s[i + 1] == '\'' || s[i + 1] == '\\' || s[i + 1] == 'n')) {
            out += s[++i] == 'n' ? '\n' : s[i];
            continue;
        }
        if (s[i] == '\\' && i + 2 >= s.size()) return std::nullopt;  // the closing quote is escaped
        out += s[i];
    }
    return out;
}
inline std::vector<LiteralToken> literal_tokens(std::string_view e, std::span<const std::string_view> prefixes) {
    std::vector<LiteralToken> out;
    for (std::size_t i = 0; i < e.size();) {
        if (e[i] == '\'') {  // a quoted text
            for (++i; i < e.size() && e[i] != '\''; ++i)
                if (e[i] == '\\') ++i;
            ++i;
        } else if (is_digit(e[i])) {
            const std::size_t start = i;
            while (i < e.size() && (is_word(e[i]) || (e[i] == '.' && i + 1 < e.size() && is_digit(e[i + 1])))) ++i;
            auto n = number_literal(e.substr(start, i - start));
            // {1} is an index; zero and one without a unit are the script's own logic
            const bool index = start > 0 && e[start - 1] == '{' && i < e.size() && e[i] == '}';
            if (n && !index && !(n->unit.empty() && (n->number == "0" || n->number == "1"))) out.push_back({start, i - start, {}});
        } else if (is_word(e[i]) || e[i] == '$') {
            const std::size_t start = i;
            while (i < e.size() && (is_word(e[i]) || e[i] == '$' || e[i] == '.')) ++i;
            if (start > 0 && e[start - 1] == '.') continue;
            auto chain = e.substr(start, i - start);
            for (std::string_view p : prefixes)
                if (chain.starts_with(p) && chain.size() > p.size() + 1 && chain[p.size()] == '.') {
                    auto id = chain.substr(p.size() + 1);
                    if (auto dot = id.find('.'); dot != std::string_view::npos) id = id.substr(0, dot);
                    if (!id.empty() && !(p == "faction" && id == "player")) out.push_back({start, p.size() + 1 + id.size(), std::string(p)});
                }
        } else {
            ++i;
        }
    }
    return out;
}

inline std::string quote(std::string_view s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\r') continue;
        if (c == '\n') out += "\\n";
        else {
            if (c == '\'' || c == '\\') out += '\\';
            out += c;
        }
    }
    return out + "'";
}

inline bool is_variable(std::string_view s) {
    return s.starts_with("$") && s.size() > 1 &&
           std::all_of(s.begin(), s.end(), [](char c) { return is_word(c) || c == '$' || c == '.'; });
}

// quotes and brackets close: what would break the whole script is refused
inline void check_expression(std::string_view e) {
    std::string open;
    bool quoted = false;
    for (std::size_t i = 0; i < e.size(); ++i) {
        char c = e[i];
        if (quoted && c == '\\') ++i;
        else if (c == '\'') quoted = !quoted;
        else if (quoted) continue;
        else if (c == '(' || c == '[' || c == '{') open += c;
        else if (c == ')' || c == ']' || c == '}') {
            const char want = c == ')' ? '(' : c == ']' ? '[' : '{';
            if (open.empty() || open.back() != want) throw Error("a bracket does not match in: " + std::string(e.substr(0, 80)));
            open.pop_back();
        }
    }
    if (quoted || !open.empty()) throw Error("a quote or bracket is not closed in: " + std::string(e.substr(0, 80)));
}

// a text for reading and editing: what the game's escapes stand for, but control codes stay visible as \033
inline std::string editable_text(std::string_view resolved) {
    std::string out;
    for (char c : resolved) {
        auto u = static_cast<unsigned char>(c);
        if (u >= 32 || c == '\n') out += c;
        else if (u == '\t') out += ' ';
        else if (c != '\r') out += {'\\', char('0' + u / 64), char('0' + u / 8 % 8), char('0' + u % 8)};
    }
    return out;
}

// pages whose texts a script asks for by number alone: spoken lines, and help on screen
inline bool is_line_page(std::uint32_t page) { return (page > 10000 && page < 11000) || page == 1012; }

inline std::string text_key(TextKey k) { return "text:" + std::to_string(k.page) + "," + std::to_string(k.id); }
inline std::optional<TextKey> parse_text_key(std::string_view key) {
    if (!key.starts_with("text:")) return std::nullopt;
    return parse_text_ref("{" + std::string(key.substr(5)) + "}");
}

// --- places -----------------------------------------------------------------------------------------------------------

inline bool is_cue(const pugi::xml_node& n) {
    std::string_view name = n.name();
    return name == "cue" || name == "library";
}

inline pugi::xml_node owner_cue(pugi::xml_node n) {
    while (n && !is_cue(n)) n = n.parent();
    return n;
}

// the element's path below its cue, positions counted among same-named siblings
inline std::string place_of(const pugi::xml_node& n) {
    std::string path;
    pugi::xml_node at = n;
    for (; at && !is_cue(at); at = at.parent()) {
        std::size_t k = 1;
        for (auto p = at.previous_sibling(at.name()); p; p = p.previous_sibling(at.name())) ++k;
        path = std::string(at.name()) + "[" + std::to_string(k) + "]" + (path.empty() ? "" : "/") + path;
    }
    return std::string(at.attribute("name").value()) + ":" + path;
}

struct Place {
    std::string cue, path, attr;
    std::size_t index = std::string::npos;    // the n-th text of the expression
    std::size_t literal = std::string::npos;  // or its n-th literal
};
inline std::optional<Place> parse_place(std::string_view key) {
    auto colon = key.find(':'), at = key.rfind('@');
    if (colon == std::string_view::npos || at == std::string_view::npos || at <= colon) return std::nullopt;
    Place p{std::string(key.substr(0, colon)), std::string(key.substr(colon + 1, at - colon - 1)), std::string(key.substr(at + 1)),
            std::string::npos, std::string::npos};
    if (auto tilde = p.attr.find('~'); tilde != std::string::npos) {
        auto n = digits(std::string_view(p.attr).substr(tilde + 1));
        if (!n) return std::nullopt;
        p.literal = *n;
        p.attr.resize(tilde);
        return p;
    }
    if (auto hash = p.attr.find('#'); hash != std::string::npos) {
        auto n = digits(std::string_view(p.attr).substr(hash + 1));
        if (!n) return std::nullopt;
        p.index = *n;
        p.attr.resize(hash);
    }
    return p;
}

using CueMap = std::map<std::string, pugi::xml_node, std::less<>>;
inline CueMap cues_of(const pugi::xml_document& doc) {
    CueMap out;
    struct Walk : pugi::xml_tree_walker {
        CueMap& out;
        explicit Walk(CueMap& o) : out(o) {}
        bool for_each(pugi::xml_node& n) override {
            if (n.type() == pugi::node_element && is_cue(n)) out.emplace(n.attribute("name").value(), n);
            return true;
        }
    } walk(out);
    const_cast<pugi::xml_document&>(doc).traverse(walk);  // (reads only; pugixml has no const traversal)
    return out;
}

// every cue the script signals, cancels or waits for by its plain name and does not have, with the first that names it
inline std::map<std::string, pugi::xml_node> missing_cues(const pugi::xml_document& d) {
    std::map<std::string, pugi::xml_node> out;
    const auto cues = cues_of(d);
    for (auto& x : d.select_nodes("//@cue | //param[@name='EndSignalCue']/@value")) {
        const std::string v = x.attribute().value();
        if (v.empty() || !is_upper(v[0]) || !std::all_of(v.begin(), v.end(), is_word) || cues.contains(v)) continue;
        out.emplace(v, x.parent());
    }
    return out;
}

inline pugi::xml_node find_place(const CueMap& cues, const Place& p) {
    auto it = cues.find(p.cue);
    if (it == cues.end()) return {};
    pugi::xml_node n = it->second;
    for (std::string_view rest = p.path; !rest.empty() && n;) {
        auto slash = rest.find('/');
        auto step = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
        auto open = step.find('[');
        auto k = open == std::string_view::npos ? std::nullopt : digits(step.substr(open + 1, step.size() - open - 2));
        if (!k || !*k) return {};
        const std::string name(step.substr(0, open));
        n = n.child(name.c_str());
        for (std::uint32_t i = 1; i < *k && n; ++i) n = n.next_sibling(name.c_str());
    }
    return n;
}

// the cue's own elements without its child cues: equal shapes mean one path names the same element in both documents
inline std::string shape(const pugi::xml_node& n) {
    std::string out;
    for (auto c : n.children())
        if (c.type() == pugi::node_element && std::string_view(c.name()) != "cues") out += std::string(c.name()) + "(" + shape(c) + ")";
    return out;
}

// --- one value --------------------------------------------------------------------------------------------------------

const std::string kLevelNames[] = {"trivial", "veryeasy", "easy", "medium", "hard", "veryhard", "impossible"};  // {1001,4001}..

// the entities a script names: `ware.x`, `faction.x`, and by their macro sectors and what is a ware (ships, modules)
struct Things {
    const pugi::xml_document *wares = nullptr, *factions = nullptr, *sectors = nullptr;
    std::map<std::string, std::string> ware_of_macro;  // lower case
    std::map<std::string, pugi::xml_node> sector_of_macro;

    Things() = default;
    Things(const pugi::xml_document* w, const pugi::xml_document* f, const pugi::xml_document* s) : wares(w), factions(f), sectors(s) {
        if (wares)
            for (auto row : wares->document_element().children("ware"))
                if (auto ref = row.child("component").attribute("ref")) ware_of_macro.emplace(lower(ref.value()), row.attribute("id").value());
        if (sectors)
            for (auto d : sectors->document_element().children("dataset")) sector_of_macro.emplace(lower(d.attribute("macro").value()), d);
    }

    struct Thing {
        std::string kind, id, name;  // name: a text reference
    };
    std::optional<Thing> ware(std::string_view id) const {
        if (!wares) return std::nullopt;
        auto row = wares->document_element().find_child_by_attribute("ware", "id", std::string(id).c_str());
        if (!row) return std::nullopt;
        for (auto& k : entity_kinds())
            if (k.file == "libraries/wares.xml" && k.accept && k.accept(row)) return Thing{k.id, std::string(id), row.attribute("name").value()};
        return Thing{"ware", std::string(id), row.attribute("name").value()};
    }
    // "ware.energycells" -> the entity; nothing for what no kind describes (a prop's macro, a tag)
    std::optional<Thing> find(std::string_view literal) const {
        auto dot = literal.find('.');
        if (dot == std::string_view::npos || literal.find_first_of(" .{}", dot + 1) != std::string_view::npos) return std::nullopt;
        const std::string prefix(literal.substr(0, dot)), id(literal.substr(dot + 1));
        if (prefix == "ware") return ware(id);
        if (prefix == "faction" && factions && id != "player") {
            auto row = factions->document_element().find_child_by_attribute("faction", "id", id.c_str());
            return row ? std::optional<Thing>({"faction", id, row.attribute("name").value()}) : std::nullopt;
        }
        if (prefix == "macro") {
            if (auto it = ware_of_macro.find(lower(id)); it != ware_of_macro.end()) return ware(it->second);
            if (auto it = sector_of_macro.find(lower(id)); it != sector_of_macro.end() && map_place_of(it->second) == MapPlace::Sector)
                return Thing{"sector", it->second.attribute("macro").value(), it->second.child("properties").child("identification").attribute("name").value()};
        }
        return std::nullopt;
    }
    // the literal for an entity of a kind: "ware.x", "faction.x", a macro for ships and sectors; empty: there is none
    std::string literal_of(std::string_view kind, std::string_view id) const {
        if (kind == "faction") return find("faction." + std::string(id)) ? "faction." + std::string(id) : "";
        if (kind == "sector") return sector_of_macro.contains(lower(id)) ? "macro." + lower(id) : "";
        auto thing = ware(id);
        if (!thing || thing->kind != kind) return {};
        if (kind == "ware" || kind == "item") return "ware." + std::string(id);
        auto row = wares->document_element().find_child_by_attribute("ware", "id", std::string(id).c_str());
        const std::string macro = row.child("component").attribute("ref").value();
        return macro.empty() ? "" : "macro." + macro;
    }
    // the literal that names another entity in place of `old`, which decides the way it is written; empty: there is none
    std::string literal(std::string_view old, std::string_view id) const {
        auto prefix = old.substr(0, old.find('.'));
        if (prefix == "faction" && factions) return find("faction." + std::string(id)) ? "faction." + std::string(id) : "";
        if (prefix == "ware") return ware(id) ? "ware." + std::string(id) : "";
        if (prefix != "macro") return {};
        const bool sector = sector_of_macro.contains(lower(old.substr(6)));
        if (sector) return sector_of_macro.contains(lower(id)) ? "macro." + lower(id) : "";
        if (!wares) return {};
        auto row = wares->document_element().find_child_by_attribute("ware", "id", std::string(id).c_str());
        const std::string macro = row.child("component").attribute("ref").value();
        return macro.empty() ? "" : "macro." + macro;
    }
};

struct Reader {
    std::shared_ptr<const TextDb> db, english;
    const Things* things = nullptr;

    // `forms`: with its forms by gender ("[mp:he|fp:she]"), for editing
    std::string text_of(TextKey k, bool forms = false) const {
        ResolveOptions opt;
        opt.gender_forms = !forms;
        opt.fallback = english.get();
        return editable_text(text(*db, k, opt));
    }
    // for reading only (names, sentences): without colour codes, which editing keeps visible
    std::string said(TextKey k) const {
        ResolveOptions opt;
        opt.fallback = english.get();
        return editable_text(plain_text(text(*db, k, opt)));
    }

    std::string name_of(const Things::Thing& t) const {
        auto key = parse_text_ref(t.name);
        return key ? said(*key) : t.name.empty() ? t.id : t.name;
    }

    std::optional<MissionValue> at(const pugi::xml_node& n, const Place& p) const {
        if (p.literal == std::string::npos) return at(n, p.attr.c_str(), p.index);
        const std::string raw = n.attribute(p.attr.c_str()).value();
        auto tokens = literal_tokens(raw);
        return p.literal < tokens.size() ? std::optional(whole(raw.substr(tokens[p.literal].pos, tokens[p.literal].len))) : std::nullopt;
    }

    // what is at a place, by its form alone; `#index` asks for the n-th text of the expression
    std::optional<MissionValue> at(const pugi::xml_node& n, const char* attr, std::size_t index) const {
        auto a = n.attribute(attr);
        if (!a) return std::nullopt;
        const std::string raw = a.value();
        if (index != std::string::npos) {
            auto tokens = text_tokens(raw);
            if (index >= tokens.size()) return std::nullopt;
            MissionValue v;
            v.type = MissionValueType::Text;
            v.text = raw.substr(tokens[index].pos, tokens[index].len);
            v.display = text_of(tokens[index].key, true);
            return v;
        }
        return whole(raw);
    }

    // a whole expression, or one literal of it
    MissionValue whole(std::string_view raw) const {
        MissionValue v;
        const auto s = trim(raw);
        if (auto thing = things ? things->find(s) : std::nullopt) {
            v.type = MissionValueType::Ref;
            v.ref = thing->kind;
            v.text = thing->id;
            v.display = name_of(*thing);
            return v;
        }
        if (auto num = number_literal(s)) {
            v.text = num->number;
            v.unit = num->unit;
            // a whole number stays one: 2.5 where the script counts would change the value's type for the game
            v.type = (num->unit.empty() || num->unit == "Cr" || num->unit == "ct" || num->unit == "ms" || num->unit == "L") && !has(num->number, ".")
                         ? MissionValueType::Integer : MissionValueType::Number;
            // times, money and counts do not go below zero; a relation, an angle or a distance may
            const bool measure = num->unit == "ms" || num->unit == "s" || num->unit == "min" || num->unit == "h" || num->unit == "Cr" || num->unit == "ct";
            if (!num->number.starts_with("-") && (measure || v.type == MissionValueType::Integer)) v.min = 0;
        } else if (s == "true" || s == "false") {
            v.type = MissionValueType::Bool;
            v.text = std::string(s);
        } else if (auto str = string_literal(s)) {
            v.type = MissionValueType::String;
            v.text = *str;
        } else if (auto level = level_of(s)) {
            v.type = MissionValueType::Choice;
            v.text = std::string(s);
            v.display = said({1001, 4001 + *level});
        } else {
            v.type = MissionValueType::Expression;
            v.text = std::string(s);
        }
        return v;
    }

    static std::optional<std::uint32_t> level_of(std::string_view s) {
        if (!s.starts_with("level.")) return std::nullopt;
        for (std::uint32_t i = 0; i < std::size(kLevelNames); ++i)
            if (s.substr(6) == kLevelNames[i]) return i;
        return std::nullopt;
    }

    // an expression as the player would read it: texts and quotes joined, what the game computes as an ellipsis
    std::string describe(std::string_view e) const {
        std::string out;
        auto tokens = text_tokens(e);
        std::size_t next = 0;
        bool gap = false;
        for (std::size_t i = 0; i < e.size();) {
            if (next < tokens.size() && tokens[next].pos == i) {
                out += said(tokens[next].key);
                i += tokens[next++].len;
                gap = false;
            } else if (e[i] == '\'') {
                std::size_t end = i + 1;
                while (end < e.size() && e[end] != '\'') end += e[end] == '\\' ? 2 : 1;
                if (auto s = string_literal(e.substr(i, end + 1 - i))) out += *s;
                i = end + 1;
                gap = false;
            } else {
                if (is_word(e[i]) && !gap) {
                    out += "\xE2\x80\xA6";
                    gap = true;
                }
                ++i;
            }
        }
        return std::string(trim(out));
    }
};

// --- building blocks (mission_blocks.cpp)

struct BlockMaker {
    const Things* things = nullptr;
    std::function<std::string(const std::string& text)> text;  // writes a text of the project, gives its "{page,id}"
    std::string mission_cue;                                   // the mission an objective is set for
};
const MissionBlock& block_of(std::string_view id);
// the block's elements under a root of its own; its variables and cues have names `script` does not use
pugi::xml_document make_block(const MissionBlock& block, const std::map<std::string, std::string>& values, const BlockMaker& make,
                              const pugi::xml_document& script);
XmlDoc make_mission(const std::string& script, const std::map<std::string, std::string>& values, const BlockMaker& make);
std::string step_kind(const pugi::xml_node& cue);  // the block a step of an own mission was made from, else empty
void relink_mission(pugi::xml_document& doc);

// a condition in words (mission_words.cpp)
std::vector<MissionWord> words_of(std::string_view expression, const Reader& reader);

// --- names for people ---------------------------------------------------------------------------------------------------

struct Named {
    const char* id;
    const char* label;
};
inline const char* label_for(std::span<const Named> list, std::string_view id) {
    for (auto& n : list)
        if (id == n.id) return n.label;
    return nullptr;
}

constexpr Named kAttributes[] = {
    {"name", L("Name")}, {"description", L("Description")}, {"text", L("Text")}, {"rewardtext", L("Reward text")},
    {"customaction", L("Task")}, {"title", L("Title")}, {"tooltip", L("Tooltip")}, {"custom", L("Text")}, {"source", L("Text")},
    {"iconcaption", L("Picture caption")}, {"difficulty", L("Difficulty")}, {"reward", L("Reward")}, {"money", L("Money")},
    {"duration", L("Duration")}, {"abortable", L("Can be aborted")}, {"with", L("Text")}, {"separator", L("Separator")},
    {"amount", L("Amount")}, {"reason", L("Reason")}, {"param", L("Text")}, {"caption", L("Caption")}, {"endtime", L("Ends after")},
};

// what starts a cue; the rest is shown by the event's own name
constexpr Named kEvents[] = {
    {"event_cue_signalled", L("another step starts it")},
    {"event_cue_completed", L("another step is done")},
    {"event_cue_cancelled", L("another step was cancelled")},
    {"event_conversation_started", L("a conversation starts")},
    {"event_conversation_next_section", L("the player picks an answer")},
    {"event_conversation_returned_to_section", L("the conversation returns to a topic")},
    {"event_conversation_finished", L("a conversation ends")},
    {"event_speak_finished", L("someone has finished speaking")},
    {"event_speak_line_finished", L("a sentence was spoken")},
    {"event_object_destroyed", L("something is destroyed")},
    {"event_object_attacked", L("something is attacked")},
    {"event_object_signalled", L("a signal arrives")},
    {"event_ui_triggered", L("something is clicked in a menu")},
    {"event_object_changed_sector", L("someone enters another sector")},
    {"event_object_changed_zone", L("someone enters another zone")},
    {"event_object_changed_room", L("someone enters another room")},
    {"event_object_changed_attention", L("the player comes near or leaves")},
    {"event_object_docked", L("something docks")},
    {"event_object_docked_at", L("something docks")},
    {"event_object_undocked", L("something undocks")},
    {"event_object_changed_owner", L("something changes its owner")},
    {"event_object_changed_true_owner", L("something changes its owner")},
    {"event_object_hull_damaged", L("the hull is damaged")},
    {"event_object_hull_below_function_threshold", L("the hull is badly damaged")},
    {"event_object_order_finished", L("a ship has carried out its order")},
    {"event_mission_aborted", L("the player aborts the mission")},
    {"event_briefing_started", L("the briefing is opened")},
    {"event_briefing_cancelled", L("the briefing is closed")},
    {"event_cutscene_started", L("a cutscene starts")},
    {"event_cutscene_stopped", L("a cutscene ends")},
    {"event_faction_relation_changed", L("a relation changes")},
    {"event_player_relation_changed", L("a relation changes")},
    {"event_player_started_control", L("the player takes the helm")},
    {"event_player_stopped_control", L("the player leaves the helm")},
    {"event_player_teleport_successful", L("the player has teleported")},
};

// objective.<id> -> the game's own word on page 1004 ("Shared mission objectives")
struct ObjectiveName {
    const char* id;
    std::uint32_t text;
};
constexpr ObjectiveName kObjectives[] = {
    {"defend", 1}, {"deliver", 2}, {"destroy", 3}, {"dockat", 4}, {"flyto", 6}, {"follow", 7}, {"kill", 8}, {"talkto", 9},
    {"protect", 10}, {"find", 11}, {"buy", 12}, {"sell", 13}, {"build_ship", 14}, {"build_station", 15}, {"scan", 16},
    {"hack", 17}, {"pickup", 18}, {"board", 19}, {"acquire_crew", 20}, {"drop", 21}, {"escort", 22}, {"explore", 23},
    {"patrol", 24}, {"race", 26}, {"repair", 27}, {"transport", 29}, {"upgrade", 30}, {"wait", 31}, {"collect", 32},
    {"claim", 40}, {"sabotage", 43}, {"smuggle", 44}, {"unlock", 45}, {"craft", 48}, {"acquire_units", 49},
    {"assign_subordinate", 50}, {"pickup_person", 51}, {"activate", 53}, {"launch", 55}, {"undock", 57}, {"goto", 60},
    {"achieve_coverage", 62}, {"deploy", 63}, {"gain_reputation", 64}, {"join", 65}, {"secure", 66}, {"disembark", 67},
    {"supply", 68}, {"support", 69}, {"investigate", 70}, {"research", 71}, {"steal", 72}, {"track", 74}, {"attack", 75},
    {"build_module", 76}, {"await", 79}, {"free", 80}, {"approach", 81}, {"survive", 82}, {"retreat", 83}, {"observe", 84},
    {"defeat", 85}, {"usespacesuit", 87}, {"trigger", 88}, {"build_housing", 89}, {"build_project", 90}, {"neutralize", 91},
    {"relocate", 92}, {"embark", 96},
};

// groups by the scripts' own naming, in the order the list shows them (frontend/src/missions/model.ts)
inline const char* group_of(std::string_view path, std::string_view source) {
    auto file = path.substr(path.rfind('/') + 1);
    auto starts = [&](std::string_view p) { return file.starts_with(p); };
    if (starts("story_")) return L("Stories");
    if (starts("gm_") || starts("gmc_") || file == "genericmissions.xml") return L("Mission offers");
    if (starts("x4ep1_") || starts("yaki_supply")) return L("Wars and subscriptions");
    if (starts("gs_") || starts("setup")) return L("Game starts");
    if (starts("tutorial_") || starts("scenario_tutorials")) return L("Tutorials");
    if (starts("scenario_")) return L("Timelines and scenarios");
    if (starts("cm_")) return L("Ventures");
    if (!source.empty() && !source.starts_with("ego_dlc_")) return L("From mods");
    return L("Other");
}

// the script's name without the prefix that already is its group ("GM_RepairObject" -> "Repair Object")
inline std::string script_title(std::string_view script, std::string_view path) {
    auto file = path.substr(path.rfind('/') + 1);
    file = script.empty() ? file.substr(0, file.rfind('.')) : script;
    for (std::string_view p : {"story_", "gmc_", "gm_", "x4ep1_", "gs_", "tutorial_", "scenario_", "cm_"})
        if (lower(file).starts_with(p) && file.size() > p.size()) {
            file.remove_prefix(p.size());
            break;
        }
    return readable_name(file);
}

// What the scripts are about, for those without one name of their own in the game's texts
constexpr Named kScripts[] = {
    {"gm_achievecoverage", L("Cover a sector with satellites")}, {"gm_ambush", L("Lure into an ambush")},
    {"gm_assassinate", L("Eliminate a person's ship")}, {"gm_barterwares", L("Barter wares")}, {"gm_boardship", L("Board a ship")},
    {"gm_bringitems", L("Bring items")}, {"gm_buildstation", L("Build a station")}, {"gm_claimplot", L("Claim a building plot")},
    {"gm_deployinplace", L("Place satellites, mines or probes")}, {"gm_destroy_matching_objects", L("Destroy ships of one kind")},
    {"gm_destroy_objects", L("Destroy objects")}, {"gm_destroy_rarelyonsight", L("Hunt down enemies in a region")},
    {"gm_escort", L("Escort a ship")}, {"gm_findobject", L("Find lost objects")}, {"gm_find_resources", L("Find resources")},
    {"gm_getexactcrew", L("Supply crew")}, {"gm_getexactfleet", L("Deliver ships")}, {"gm_hackpanel", L("Hack a control panel")},
    {"gm_joinsubscription", L("Join a faction's war or guild")}, {"gm_killmasstraffic", L("Shoot down civilian traffic")},
    {"gm_largesupply", L("Supply large amounts of wares")}, {"gm_patrol", L("Patrol an area")}, {"gm_prisonbreak", L("Free a prisoner")},
    {"gm_repairobject", L("Repair objects")}, {"gm_repairsignalleaks", L("Repair signal leaks")}, {"gm_reputation", L("Gain reputation")},
    {"gm_rescue_ship", L("Rescue a ship")}, {"gm_rescue_ship_2", L("Rescue a ship (second kind)")}, {"gm_retrieveitem", L("Retrieve a stolen item")},
    {"gm_sabotage", L("Sabotage a station")}, {"gm_scan", L("Scan ships or stations")}, {"gm_supplyfactory", L("Supply a factory")},
    {"gm_support_invasion", L("Support an invasion")}, {"gm_trackship", L("Track a ship")},
    {"gm_transport_passengers", L("Transport passengers")}, {"gm_unlockshadyguy", L("Find a black marketeer")},
    {"gmc_assisted_task", L("Guard someone at work")}, {"gmc_improve_station_defences", L("Improve a station's defences")},
    {"gmc_retrieve_dead_drop", L("Fetch a hidden container")}, {"gmc_supervised_mining", L("Protect miners")},
    {"genericmissions", L("All mission offers: common rules")},
    {"cm_buildstation", L("Venture: build a station")}, {"cm_chain_defend_station", L("Venture: defend a station")},
    {"cm_chain_disrupt_reinforcements", L("Venture: stop reinforcements")}, {"cm_chain_field_research", L("Venture: field research")},
    {"cm_chain_reconnaissance", L("Venture: reconnaissance")}, {"cm_chain_secure_anomaly", L("Venture: secure an anomaly")},
    {"cm_chain_secure_resource_fields", L("Venture: secure resource fields")}, {"cm_deliverwares", L("Venture: deliver wares")},
    {"cm_destroy_rarely_on_sight", L("Venture: hunt down enemies")}, {"cm_destroy_rarelyonsight", L("Venture: hunt down enemies")},
    {"cm_escort", L("Venture: escort a ship")}, {"cm_getexactcrew", L("Venture: supply crew")},
    {"cm_locate_object", L("Venture: find an object")}, {"cm_repairobject", L("Venture: repair objects")},
    {"setup_dlc_pirate", L("Tides of Avarice: setup")}, {"story_pirate_prelude", L("Tides of Avarice: prelude")},
    {"story_research_welfare_1", L("Worker welfare: baths")}, {"story_research_welfare_2", L("Worker welfare: gambling")},
    {"story_terran_core", L("The core of Terran space")}, {"x4ep1_war_terran", L("The Terran war")},
    {"scenario_hub", L("The Timelines hub")}, {"scenario_waveattack_antigone", L("Attack on Antigone")},
    {"crisis_xenon_khaak_combo", L("The Xenon crisis")}, {"diplomacy", L("Diplomacy")}, {"guidance", L("Route guidance")},
    {"mc_management", L("Mission chains (test)")}, {"npc_agent", L("Diplomatic agents")}, {"playerreputation", L("Reputation: rank missions")},
    {"scenario_advanced", L("Scenarios for advanced players")}, {"setup", L("Setup of a new game")},
    {"setup_gamestarts", L("Setup of the game starts")}, {"showcases", L("Test scenes of the developers")},
    {"story_buccaneers", L("The Buccaneers")}, {"story_diplomacy_intro", L("Diplomacy: the first missions")},
    {"terraforming", L("Terraforming projects")}, {"tutorial_map_missions", L("Missions on the map")}, {"upkeep", L("Reminders for your own property")},
    {"we_distress_call", L("Distress calls")}, {"x4ep1_mentor_subscriptions", L("Mentor missions")},
    {"x4ep1_mentor_subscription", L("Mentor missions")}, {"x4ep1_trade_subscriptions", L("Trade guilds")},
    {"x4ep1_war_subscriptions", L("The factions' wars")},
};

// update blocks for saved games, not part of the course
inline bool in_patch(pugi::xml_node n) {
    for (; n && !is_cue(n); n = n.parent())
        if (std::string_view(n.name()) == "patch") return true;
    return false;
}
inline bool in_debug(pugi::xml_node n) {
    for (; n; n = n.parent())
        if (is_cue(n) && has(lower(n.attribute("name").value()), "debug")) return true;
    return false;
}

// a variable that only serves the script: pages, counters, indexes; no form value
inline bool internal_name(std::string_view name) {
    auto n = lower(name);
    for (std::string_view w : {"debug", "page", "offset", "line", "step", "version", "seed", "index", "counter", "seqid", "chance_"})
        if (has(n, w)) return true;
    return n.ends_with("id") || n.ends_with("_i");
}

inline std::string faction_name(const pugi::xml_document* doc, const Reader& r, std::string_view expression) {
    if (!expression.starts_with("faction.")) return {};
    const std::string id(expression.substr(8));
    if (id == "player") return {};
    if (doc)
        if (auto f = doc->document_element().find_child_by_attribute("faction", "id", id.c_str()))
            if (auto key = parse_text_ref(f.attribute("name").value())) return r.said(*key);
    return readable_name(id);
}

}  // namespace x4::md
