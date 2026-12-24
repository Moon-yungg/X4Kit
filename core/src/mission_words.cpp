// Conditions of Mission Director scripts in words: "$Ship.distanceto.{$Station} lt 5km" -> distance from "Ship" to
// "Station" is less than 5 km. What has no words here keeps the way the script writes it; nothing is guessed.
#include "mission_script.h"

#include <cmath>

namespace x4::md {

namespace {

using Words = std::vector<MissionWord>;

// what the player and the event are called; longest first
constexpr Named kRoots[] = {
    {"player.controlled", L("the ship the player steers")}, {"player.occupiedship", L("the ship the player is on")},
    {"player.galaxy.macro", L("the galaxy")}, {"player.computer", L("the ship's computer")}, {"player.entity", L("the player")},
    {"player.sector", L("the player's sector")}, {"player.cluster", L("the player's system")}, {"player.zone", L("the player's zone")},
    {"player.station", L("the station the player is on")}, {"player.ship", L("the player's ship")}, {"player.room", L("the player's room")},
    {"player.container", L("what the player is aboard")}, {"player.money", L("the player's money")}, {"player.age", L("game time")},
    {"player.target", L("the player's target")}, {"player", L("the player")}, {"faction.player", L("the player's faction")},
    {"event.param3", L("the event's third value")}, {"event.param2", L("the event's second value")}, {"event.param", L("the event's value")},
    {"event.object", L("the object of the event")}, {"this", L("this step")},
};
// a yes/no property after a thing
constexpr Named kIs[] = {
    {"exists", L("exists")}, {"isoperational", L("is working")}, {"isplayerowned", L("belongs to the player")}, {"isactive", L("is active")},
    {"isdocked", L("is docked")}, {"isinconversation", L("is in a conversation")}, {"isinfullscreenmenu", L("has a menu open")},
    {"isscreenshotmode", L("is taking pictures")}, {"hasguidance", L("is the guided mission")}, {"ishostile", L("is hostile")},
    {"iswreck", L("is a wreck")}, {"isenemy", L("is an enemy")}, {"isunit", L("is a drone")}, {"isvisitor", L("is a visitor")},
    {"iscapitalship", L("is a capital ship")}, {"hasmissionoffer", L("has a mission offer")}, {"istradingwith", L("trades with")},
};
// a property with a value
constexpr Named kHas[] = {
    {"count", L("number")}, {"owner", L("owner")}, {"trueowner", L("true owner")}, {"sector", L("sector")}, {"cluster", L("system")},
    {"zone", L("zone")}, {"station", L("station")}, {"room", L("room")}, {"ship", L("ship")}, {"container", L("container")}, {"state", L("state")},
    {"hullpercentage", L("hull in percent")}, {"shieldpercentage", L("shield in percent")}, {"macro", L("model")}, {"ware", L("ware")},
    {"amount", L("amount")}, {"money", L("money")}, {"commander", L("commander")}, {"pilot", L("pilot")}, {"dock", L("dock")},
    {"order", L("order")}, {"time", L("time")}, {"speed", L("speed")}, {"name", L("name")}, {"knownname", L("name")}, {"object", L("object")},
};
constexpr Named kStates[] = {
    {"cuestate.complete", L("is done")}, {"cuestate.waiting", L("still waits")}, {"cuestate.active", L("is running")},
    {"cuestate.cancelled", L("was cancelled")}, {"cuestate.disabled", L("is not ready yet")},
};

struct Compare {
    std::string_view sign;
    const char* label;
};
constexpr Compare kCompare[] = {
    {" == ", L("is")}, {" != ", L("is not")}, {" ge ", L("is at least")}, {" gt ", L("is more than")}, {" le ", L("is at most")},
    {" lt ", L("is less than")}, {" >= ", L("is at least")}, {" <= ", L("is at most")}, {" > ", L("is more than")}, {" < ", L("is less than")},
};

// where `sign` stands outside quotes and brackets
std::size_t find_outside(std::string_view e, std::string_view sign, std::size_t from = 0) {
    int depth = 0;
    bool quoted = false;
    for (std::size_t i = 0; i < e.size(); ++i) {
        const char c = e[i];
        if (quoted && c == '\\') {
            ++i;
            continue;
        }
        if (c == '\'') quoted = !quoted;
        if (quoted) continue;
        if (c == '(' || c == '[' || c == '{') ++depth;
        if (c == ')' || c == ']' || c == '}') --depth;
        if (i >= from && !depth && e.substr(i).starts_with(sign)) return i;
    }
    return std::string_view::npos;
}

// where the bracket that opens `e` closes
std::size_t closing(std::string_view e) {
    int depth = 0;
    bool quoted = false;
    for (std::size_t i = 0; i < e.size(); ++i) {
        const char c = e[i];
        if (quoted && c == '\\') ++i;
        else if (c == '\'') quoted = !quoted;
        else if (quoted) continue;
        else if (c == '(' || c == '[' || c == '{') ++depth;
        else if ((c == ')' || c == ']' || c == '}') && --depth == 0) return i;
    }
    return std::string_view::npos;
}

// -30 to 30 as the player reads a relation: the game's own table in gamestarts.xml (custom_budgeted, <relations><parameters>),
// the nearest entry; as toPoints in frontend/src/entities/loadout.ts
int relation_points(double relation) {
    static constexpr double table[] = {0.00064, 0.00127, 0.00192, 0.00256, 0.0032, 0.0041, 0.0051, 0.0064, 0.0081, 0.01, 0.0129, 0.0163, 0.0205, 0.0259, 0.032,
                                       0.041, 0.0515, 0.0647, 0.0813, 0.1, 0.1292, 0.163, 0.205, 0.2596, 0.32, 0.41, 0.515, 0.646, 0.812, 1};
    const double size = std::abs(relation);
    if (size < 0.0003) return 0;
    int best = 0;
    for (int i = 1; i < 30; ++i)
        if (std::abs(std::log(table[i] / size)) < std::abs(std::log(table[best] / size))) best = i;
    return relation < 0 ? -best - 1 : best + 1;
}

struct Speaker {
    const Reader& reader;
    Words out;
    int depth = 0;

    void key(const char* label) { out.push_back({true, label}); }
    void raw(std::string text) {
        if (!text.empty()) out.push_back({false, std::move(text)});
    }

    void join(std::string_view e, std::string_view sign, const char* label, std::size_t at) {
        say(e.substr(0, at));
        key(label);
        say(e.substr(at + sign.size()));
    }

    void say(std::string_view e) {
        e = trim(e);
        while (e.starts_with("@")) e = trim(e.substr(1));
        if (e.empty()) return;
        if (++depth > 12) {  // a condition nobody would read as a sentence
            raw(std::string(e));
            --depth;
            return;
        }
        speak(e);
        --depth;
    }

    void speak(std::string_view e) {
        if (auto at = find_outside(e, " or "); at != std::string_view::npos) return join(e, " or ", L("or"), at);
        if (auto at = find_outside(e, " and "); at != std::string_view::npos) return join(e, " and ", L("and"), at);
        if (e.starts_with("not ") || e.starts_with("not(")) {
            key(L("not:"));
            return say(e.substr(3));
        }
        for (auto& c : kCompare)
            if (auto at = find_outside(e, c.sign); at != std::string_view::npos) {
                const auto right = trim(e.substr(at + c.sign.size()));
                auto left = trim(e.substr(0, at));
                if (left.ends_with(".state"))
                    if (auto state = label_for(kStates, right)) {
                        say(left.substr(0, left.size() - 6));
                        if (c.sign == " != ") key(L("not:"));
                        return key(state);
                    }
                // the script's relation runs over orders of magnitude: said in the points of the menus
                double value = 0;
                const auto number = std::from_chars(right.data(), right.data() + right.size(), value);
                if (left.contains(".relationto.{") && left.ends_with("}") && number.ec == std::errc{} && number.ptr == right.data() + right.size()) {
                    say(left);
                    key(c.label);
                    return raw(std::to_string(relation_points(value)));
                }
                return join(e, c.sign, c.label, at);
            }
        if (e.front() == '(' && closing(e) == e.size() - 1) {
            raw("(");
            say(e.substr(1, e.size() - 2));
            return raw(")");
        }
        if (e.front() == '[') {
            const auto end = closing(e);
            if (end == std::string_view::npos) return raw(std::string(e));
            auto rest = e.substr(end + 1);
            auto items = [&] {
                auto list = e.substr(1, end - 1);
                for (std::size_t i = 0; i <= list.size();) {
                    auto comma = std::min(find_outside(list, ",", i), list.size());
                    if (i) key(L("or"));
                    say(list.substr(i, comma - i));
                    i = comma + 1;
                }
            };
            if (rest.starts_with(".indexof.{") && closing(rest.substr(9)) == rest.size() - 10) {
                say(rest.substr(10, rest.size() - 11));
                key(L("is one of"));
                raw("(");
                items();
                return raw(")");
            }
            if (!rest.empty()) return raw(std::string(e));
            return items();
        }
        if (auto n = number_literal(e)) return raw(n->number + (n->unit.empty() ? "" : " " + n->unit));
        if (auto s = string_literal(e)) return raw("\xE2\x80\x9C" + *s + "\xE2\x80\x9D");
        if (e == "true") return key(L("Yes"));
        if (e == "false") return key(L("No"));
        if (e == "null") return key(L("nothing"));
        if (auto texts = text_tokens(e); texts.size() == 1 && texts[0].len == e.size()) return raw(reader.said(texts[0].key));
        if (reader.things)
            if (auto thing = reader.things->find(e)) return raw(reader.name_of(*thing));
        chain(e);
    }

    // "$Ship.pilot.isoperational", "player.entity.distanceto.{$Station}"
    void chain(std::string_view e) {
        const bool set = e.ends_with("?");
        if (set) e.remove_suffix(1);
        std::vector<std::string_view> parts;
        for (std::size_t i = 0; i <= e.size();) {
            auto dot = find_outside(e, ".", i);
            if (dot == std::string_view::npos) dot = e.size();
            parts.push_back(e.substr(i, dot - i));
            i = dot + 1;
        }
        // sums, functions, tables: as the script writes them
        for (auto p : parts)
            if (!(p.starts_with("{") && p.ends_with("}")) && !std::all_of(p.begin(), p.end(), [](char c) { return is_word(c) || c == '$'; }))
                return raw(std::string(e) + (set ? "?" : ""));
        std::size_t next = 0;
        bool named = false;
        for (auto& r : kRoots) {
            const std::string_view id = r.id;
            if (e == id || (e.starts_with(id) && e[id.size()] == '.')) {
                key(r.label);
                next = static_cast<std::size_t>(std::count(id.begin(), id.end(), '.')) + 1;
                named = true;
                break;
            }
        }
        if (!named && parts.size() > 2 && reader.things)
            if (auto thing = reader.things->find(std::string(parts[0]) + "." + std::string(parts[1]))) {
                raw(reader.name_of(*thing));
                next = 2;
                named = true;
            }
        if (!named) {
            // "md.Story_X.Cue.$Var": the last names say it; variables of a table read as one name
            std::string name;
            if (parts[0] == "md" && parts.size() > 1) next = parts[1].starts_with("$") || parts.size() == 2 ? 1 : 2;
            // "activity.scan", "class.station": one of a fixed list of words
            if (parts.size() == 2 && is_lower(parts[0][0]) && parts[0] != "md" && parts[0] != "namespace" && is_lower(parts[1][0]))
                return raw(readable_name(parts[1]));
            while (next < parts.size() && (next == 0 || parts[next].starts_with("$") || (parts[0] == "md" && is_upper(parts[next][0])))) {
                name += (name.empty() ? "" : " \xE2\x80\xBA ") + readable_name(parts[next]);
                ++next;
            }
            raw(name.empty() ? std::string(e) : "\xE2\x80\x9E" + name + "\xE2\x80\x9C");
            if (name.empty()) return;
        }
        for (; next < parts.size(); ++next) {
            const auto p = parts[next];
            const auto argument = next + 1 < parts.size() && parts[next + 1].starts_with("{") ? parts[next + 1].substr(1, parts[next + 1].size() - 2)
                                                                                             : std::string_view();
            if (auto is = label_for(kIs, p)) key(is);
            else if (p == "isclass" && next + 1 < parts.size()) {
                key(L("is of class"));
                raw(readable_name(argument.empty() ? parts[next + 1] : argument.substr(std::min(argument.rfind('.') + 1, argument.size()))));
                ++next;
            } else if (p == "distanceto" && !argument.empty()) {
                key(L(": distance to"));
                say(argument);
                ++next;
            } else if (p == "hascontext" && !argument.empty()) {
                key(L("is in"));
                say(argument);
                ++next;
            } else if (p == "hasrelation" && next + 2 < parts.size() && parts[next + 2].starts_with("{")) {
                static constexpr Named kRelations[] = {{"enemy", L("is hostile to")}, {"friend", L("is friendly to")}, {"neutral", L("is neutral to")},
                                                       {"ally", L("is allied with")}, {"killmilitary", L("shoots at warships of")}, {"kill", L("shoots at ships of")},
                                                       {"dock", L("lets dock")}};
                if (auto l = label_for(kRelations, parts[next + 1])) key(l);
                else raw(readable_name(parts[next + 1]));
                say(parts[next + 2].substr(1, parts[next + 2].size() - 2));
                next += 2;
            } else if (p == "ismacro" && !argument.empty()) {
                key(L("is"));
                say(argument);
                ++next;
            } else if (p == "relationto" && !argument.empty()) {
                key(L(": relation to"));
                say(argument);
                ++next;
            } else if (auto has = label_for(kHas, p)) {
                raw("\xE2\x80\xBA");
                key(has);
            } else if (p.starts_with("{")) {
                raw("[");
                say(p.substr(1, p.size() - 2));
                raw("]");
            } else {
                raw("\xE2\x80\xBA " + readable_name(p));
            }
        }
        if (set) key(L("is known"));
    }
};

}  // namespace

std::vector<MissionWord> words_of(std::string_view expression, const Reader& reader) {
    Speaker s{reader, {}};
    s.say(expression);
    return std::move(s.out);
}

}  // namespace x4::md
