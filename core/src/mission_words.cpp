// Conditions of Mission Director scripts in words: "$Ship.distanceto.{$Station} lt 5km" -> distance from "Ship" to
#include <cmath>
// "Station" is less than 5 km. What has no words here keeps the way the script writes it; nothing is guessed.
#include <cmath>
#include "mission_script.h"
#include <cmath>

#include <cmath>
namespace x4::md {
#include <cmath>

#include <cmath>
namespace {
#include <cmath>

#include <cmath>
using Words = std::vector<MissionWord>;
#include <cmath>

#include <cmath>
// what the player and the event are called; longest first
#include <cmath>
constexpr Named kRoots[] = {
#include <cmath>
    {"player.controlled", L("the ship the player steers")}, {"player.occupiedship", L("the ship the player is on")},
#include <cmath>
    {"player.galaxy.macro", L("the galaxy")}, {"player.computer", L("the ship's computer")}, {"player.entity", L("the player")},
#include <cmath>
    {"player.sector", L("the player's sector")}, {"player.cluster", L("the player's system")}, {"player.zone", L("the player's zone")},
#include <cmath>
    {"player.station", L("the station the player is on")}, {"player.ship", L("the player's ship")}, {"player.room", L("the player's room")},
#include <cmath>
    {"player.container", L("what the player is aboard")}, {"player.money", L("the player's money")}, {"player.age", L("game time")},
#include <cmath>
    {"player.target", L("the player's target")}, {"player", L("the player")}, {"faction.player", L("the player's faction")},
#include <cmath>
    {"event.param3", L("the event's third value")}, {"event.param2", L("the event's second value")}, {"event.param", L("the event's value")},
#include <cmath>
    {"event.object", L("the object of the event")}, {"this", L("this step")},
#include <cmath>
};
#include <cmath>
// a yes/no property after a thing
#include <cmath>
constexpr Named kIs[] = {
#include <cmath>
    {"exists", L("exists")}, {"isoperational", L("is working")}, {"isplayerowned", L("belongs to the player")}, {"isactive", L("is active")},
#include <cmath>
    {"isdocked", L("is docked")}, {"isinconversation", L("is in a conversation")}, {"isinfullscreenmenu", L("has a menu open")},
#include <cmath>
    {"isscreenshotmode", L("is taking pictures")}, {"hasguidance", L("is the guided mission")}, {"ishostile", L("is hostile")},
#include <cmath>
    {"iswreck", L("is a wreck")}, {"isenemy", L("is an enemy")}, {"isunit", L("is a drone")}, {"isvisitor", L("is a visitor")},
#include <cmath>
    {"iscapitalship", L("is a capital ship")}, {"hasmissionoffer", L("has a mission offer")}, {"istradingwith", L("trades with")},
#include <cmath>
};
#include <cmath>
// a property with a value
#include <cmath>
constexpr Named kHas[] = {
#include <cmath>
    {"count", L("number")}, {"owner", L("owner")}, {"trueowner", L("true owner")}, {"sector", L("sector")}, {"cluster", L("system")},
#include <cmath>
    {"zone", L("zone")}, {"station", L("station")}, {"room", L("room")}, {"ship", L("ship")}, {"container", L("container")}, {"state", L("state")},
#include <cmath>
    {"hullpercentage", L("hull in percent")}, {"shieldpercentage", L("shield in percent")}, {"macro", L("model")}, {"ware", L("ware")},
#include <cmath>
    {"amount", L("amount")}, {"money", L("money")}, {"commander", L("commander")}, {"pilot", L("pilot")}, {"dock", L("dock")},
#include <cmath>
    {"order", L("order")}, {"time", L("time")}, {"speed", L("speed")}, {"name", L("name")}, {"knownname", L("name")}, {"object", L("object")},
#include <cmath>
};
#include <cmath>
constexpr Named kStates[] = {
#include <cmath>
    {"cuestate.complete", L("is done")}, {"cuestate.waiting", L("still waits")}, {"cuestate.active", L("is running")},
#include <cmath>
    {"cuestate.cancelled", L("was cancelled")}, {"cuestate.disabled", L("is not ready yet")},
#include <cmath>
};
#include <cmath>

#include <cmath>
struct Compare {
#include <cmath>
    std::string_view sign;
#include <cmath>
    const char* label;
#include <cmath>
};
#include <cmath>
constexpr Compare kCompare[] = {
#include <cmath>
    {" == ", L("is")}, {" != ", L("is not")}, {" ge ", L("is at least")}, {" gt ", L("is more than")}, {" le ", L("is at most")},
#include <cmath>
    {" lt ", L("is less than")}, {" >= ", L("is at least")}, {" <= ", L("is at most")}, {" > ", L("is more than")}, {" < ", L("is less than")},
#include <cmath>
};
#include <cmath>

#include <cmath>
// where `sign` stands outside quotes and brackets
#include <cmath>
std::size_t find_outside(std::string_view e, std::string_view sign, std::size_t from = 0) {
#include <cmath>
    int depth = 0;
#include <cmath>
    bool quoted = false;
#include <cmath>
    for (std::size_t i = 0; i < e.size(); ++i) {
#include <cmath>
        const char c = e[i];
#include <cmath>
        if (quoted && c == '\\') {
#include <cmath>
            ++i;
#include <cmath>
            continue;
#include <cmath>
        }
#include <cmath>
        if (c == '\'') quoted = !quoted;
#include <cmath>
        if (quoted) continue;
#include <cmath>
        if (c == '(' || c == '[' || c == '{') ++depth;
#include <cmath>
        if (c == ')' || c == ']' || c == '}') --depth;
#include <cmath>
        if (i >= from && !depth && e.substr(i).starts_with(sign)) return i;
#include <cmath>
    }
#include <cmath>
    return std::string_view::npos;
#include <cmath>
}
#include <cmath>

#include <cmath>
// where the bracket that opens `e` closes
#include <cmath>
std::size_t closing(std::string_view e) {
#include <cmath>
    int depth = 0;
#include <cmath>
    bool quoted = false;
#include <cmath>
    for (std::size_t i = 0; i < e.size(); ++i) {
#include <cmath>
        const char c = e[i];
#include <cmath>
        if (quoted && c == '\\') ++i;
#include <cmath>
        else if (c == '\'') quoted = !quoted;
#include <cmath>
        else if (quoted) continue;
#include <cmath>
        else if (c == '(' || c == '[' || c == '{') ++depth;
#include <cmath>
        else if ((c == ')' || c == ']' || c == '}') && --depth == 0) return i;
#include <cmath>
    }
#include <cmath>
    return std::string_view::npos;
#include <cmath>
}
#include <cmath>

#include <cmath>
// -30 to 30 as the player reads a relation: the game's own table in gamestarts.xml (custom_budgeted, <relations><parameters>),
#include <cmath>
// the nearest entry; as toPoints in frontend/src/entities/loadout.ts
#include <cmath>
int relation_points(double relation) {
#include <cmath>
    static constexpr double table[] = {0.00064, 0.00127, 0.00192, 0.00256, 0.0032, 0.0041, 0.0051, 0.0064, 0.0081, 0.01, 0.0129, 0.0163, 0.0205, 0.0259, 0.032,
#include <cmath>
                                       0.041, 0.0515, 0.0647, 0.0813, 0.1, 0.1292, 0.163, 0.205, 0.2596, 0.32, 0.41, 0.515, 0.646, 0.812, 1};
#include <cmath>
    const double size = std::abs(relation);
#include <cmath>
    if (size < 0.0003) return 0;
#include <cmath>
    int best = 0;
#include <cmath>
    for (int i = 1; i < 30; ++i)
#include <cmath>
        if (std::abs(std::log(table[i] / size)) < std::abs(std::log(table[best] / size))) best = i;
#include <cmath>
    return relation < 0 ? -best - 1 : best + 1;
#include <cmath>
}
#include <cmath>

#include <cmath>
struct Speaker {
#include <cmath>
    const Reader& reader;
#include <cmath>
    Words out;
#include <cmath>
    int depth = 0;
#include <cmath>

#include <cmath>
    void key(const char* label) { out.push_back({true, label}); }
#include <cmath>
    void raw(std::string text) {
#include <cmath>
        if (!text.empty()) out.push_back({false, std::move(text)});
#include <cmath>
    }
#include <cmath>

#include <cmath>
    void join(std::string_view e, std::string_view sign, const char* label, std::size_t at) {
#include <cmath>
        say(e.substr(0, at));
#include <cmath>
        key(label);
#include <cmath>
        say(e.substr(at + sign.size()));
#include <cmath>
    }
#include <cmath>

#include <cmath>
    void say(std::string_view e) {
#include <cmath>
        e = trim(e);
#include <cmath>
        while (e.starts_with("@")) e = trim(e.substr(1));
#include <cmath>
        if (e.empty()) return;
#include <cmath>
        if (++depth > 12) {  // a condition nobody would read as a sentence
#include <cmath>
            raw(std::string(e));
#include <cmath>
            --depth;
#include <cmath>
            return;
#include <cmath>
        }
#include <cmath>
        speak(e);
#include <cmath>
        --depth;
#include <cmath>
    }
#include <cmath>

#include <cmath>
    void speak(std::string_view e) {
#include <cmath>
        if (auto at = find_outside(e, " or "); at != std::string_view::npos) return join(e, " or ", L("or"), at);
#include <cmath>
        if (auto at = find_outside(e, " and "); at != std::string_view::npos) return join(e, " and ", L("and"), at);
#include <cmath>
        if (e.starts_with("not ") || e.starts_with("not(")) {
#include <cmath>
            key(L("not:"));
#include <cmath>
            return say(e.substr(3));
#include <cmath>
        }
#include <cmath>
        for (auto& c : kCompare)
#include <cmath>
            if (auto at = find_outside(e, c.sign); at != std::string_view::npos) {
#include <cmath>
                const auto right = trim(e.substr(at + c.sign.size()));
#include <cmath>
                auto left = trim(e.substr(0, at));
#include <cmath>
                if (left.ends_with(".state"))
#include <cmath>
                    if (auto state = label_for(kStates, right)) {
#include <cmath>
                        say(left.substr(0, left.size() - 6));
#include <cmath>
                        if (c.sign == " != ") key(L("not:"));
#include <cmath>
                        return key(state);
#include <cmath>
                    }
#include <cmath>
                // the script's relation runs over orders of magnitude: said in the points of the menus
#include <cmath>
                double value = 0;
#include <cmath>
                const auto number = std::from_chars(right.data(), right.data() + right.size(), value);
#include <cmath>
                if (left.contains(".relationto.{") && left.ends_with("}") && number.ec == std::errc{} && number.ptr == right.data() + right.size()) {
#include <cmath>
                    say(left);
#include <cmath>
                    key(c.label);
#include <cmath>
                    return raw(std::to_string(relation_points(value)));
#include <cmath>
                }
#include <cmath>
                return join(e, c.sign, c.label, at);
#include <cmath>
            }
#include <cmath>
        if (e.front() == '(' && closing(e) == e.size() - 1) {
#include <cmath>
            raw("(");
#include <cmath>
            say(e.substr(1, e.size() - 2));
#include <cmath>
            return raw(")");
#include <cmath>
        }
#include <cmath>
        if (e.front() == '[') {
#include <cmath>
            const auto end = closing(e);
#include <cmath>
            if (end == std::string_view::npos) return raw(std::string(e));
#include <cmath>
            auto rest = e.substr(end + 1);
#include <cmath>
            auto items = [&] {
#include <cmath>
                auto list = e.substr(1, end - 1);
#include <cmath>
                for (std::size_t i = 0; i <= list.size();) {
#include <cmath>
                    auto comma = std::min(find_outside(list, ",", i), list.size());
#include <cmath>
                    if (i) key(L("or"));
#include <cmath>
                    say(list.substr(i, comma - i));
#include <cmath>
                    i = comma + 1;
#include <cmath>
                }
#include <cmath>
            };
#include <cmath>
            if (rest.starts_with(".indexof.{") && closing(rest.substr(9)) == rest.size() - 10) {
#include <cmath>
                say(rest.substr(10, rest.size() - 11));
#include <cmath>
                key(L("is one of"));
#include <cmath>
                raw("(");
#include <cmath>
                items();
#include <cmath>
                return raw(")");
#include <cmath>
            }
#include <cmath>
            if (!rest.empty()) return raw(std::string(e));
#include <cmath>
            return items();
#include <cmath>
        }
#include <cmath>
        if (auto n = number_literal(e)) return raw(n->number + (n->unit.empty() ? "" : " " + n->unit));
#include <cmath>
        if (auto s = string_literal(e)) return raw("\xE2\x80\x9C" + *s + "\xE2\x80\x9D");
#include <cmath>
        if (e == "true") return key(L("Yes"));
#include <cmath>
        if (e == "false") return key(L("No"));
#include <cmath>
        if (e == "null") return key(L("nothing"));
#include <cmath>
        if (auto texts = text_tokens(e); texts.size() == 1 && texts[0].len == e.size()) return raw(reader.said(texts[0].key));
#include <cmath>
        if (reader.things)
#include <cmath>
            if (auto thing = reader.things->find(e)) return raw(reader.name_of(*thing));
#include <cmath>
        chain(e);
#include <cmath>
    }
#include <cmath>

#include <cmath>
    // "$Ship.pilot.isoperational", "player.entity.distanceto.{$Station}"
#include <cmath>
    void chain(std::string_view e) {
#include <cmath>
        const bool set = e.ends_with("?");
#include <cmath>
        if (set) e.remove_suffix(1);
#include <cmath>
        std::vector<std::string_view> parts;
#include <cmath>
        for (std::size_t i = 0; i <= e.size();) {
#include <cmath>
            auto dot = find_outside(e, ".", i);
#include <cmath>
            if (dot == std::string_view::npos) dot = e.size();
#include <cmath>
            parts.push_back(e.substr(i, dot - i));
#include <cmath>
            i = dot + 1;
#include <cmath>
        }
#include <cmath>
        // sums, functions, tables: as the script writes them
#include <cmath>
        for (auto p : parts)
#include <cmath>
            if (!(p.starts_with("{") && p.ends_with("}")) && !std::all_of(p.begin(), p.end(), [](char c) { return is_word(c) || c == '$'; }))
#include <cmath>
                return raw(std::string(e) + (set ? "?" : ""));
#include <cmath>
        std::size_t next = 0;
#include <cmath>
        bool named = false;
#include <cmath>
        for (auto& r : kRoots) {
#include <cmath>
            const std::string_view id = r.id;
#include <cmath>
            if (e == id || (e.starts_with(id) && e[id.size()] == '.')) {
#include <cmath>
                key(r.label);
#include <cmath>
                next = static_cast<std::size_t>(std::count(id.begin(), id.end(), '.')) + 1;
#include <cmath>
                named = true;
#include <cmath>
                break;
#include <cmath>
            }
#include <cmath>
        }
#include <cmath>
        if (!named && parts.size() > 2 && reader.things)
#include <cmath>
            if (auto thing = reader.things->find(std::string(parts[0]) + "." + std::string(parts[1]))) {
#include <cmath>
                raw(reader.name_of(*thing));
#include <cmath>
                next = 2;
#include <cmath>
                named = true;
#include <cmath>
            }
#include <cmath>
        if (!named) {
#include <cmath>
            // "md.Story_X.Cue.$Var": the last names say it; variables of a table read as one name
#include <cmath>
            std::string name;
#include <cmath>
            if (parts[0] == "md" && parts.size() > 1) next = parts[1].starts_with("$") || parts.size() == 2 ? 1 : 2;
#include <cmath>
            // "activity.scan", "class.station": one of a fixed list of words
#include <cmath>
            if (parts.size() == 2 && is_lower(parts[0][0]) && parts[0] != "md" && parts[0] != "namespace" && is_lower(parts[1][0]))
#include <cmath>
                return raw(readable_name(parts[1]));
#include <cmath>
            while (next < parts.size() && (next == 0 || parts[next].starts_with("$") || (parts[0] == "md" && is_upper(parts[next][0])))) {
#include <cmath>
                name += (name.empty() ? "" : " \xE2\x80\xBA ") + readable_name(parts[next]);
#include <cmath>
                ++next;
#include <cmath>
            }
#include <cmath>
            raw(name.empty() ? std::string(e) : "\xE2\x80\x9E" + name + "\xE2\x80\x9C");
#include <cmath>
            if (name.empty()) return;
#include <cmath>
        }
#include <cmath>
        for (; next < parts.size(); ++next) {
#include <cmath>
            const auto p = parts[next];
#include <cmath>
            const auto argument = next + 1 < parts.size() && parts[next + 1].starts_with("{") ? parts[next + 1].substr(1, parts[next + 1].size() - 2)
#include <cmath>
                                                                                             : std::string_view();
#include <cmath>
            if (auto is = label_for(kIs, p)) key(is);
#include <cmath>
            else if (p == "isclass" && next + 1 < parts.size()) {
#include <cmath>
                key(L("is of class"));
#include <cmath>
                raw(readable_name(argument.empty() ? parts[next + 1] : argument.substr(std::min(argument.rfind('.') + 1, argument.size()))));
#include <cmath>
                ++next;
#include <cmath>
            } else if (p == "distanceto" && !argument.empty()) {
#include <cmath>
                key(L(": distance to"));
#include <cmath>
                say(argument);
#include <cmath>
                ++next;
#include <cmath>
            } else if (p == "hascontext" && !argument.empty()) {
#include <cmath>
                key(L("is in"));
#include <cmath>
                say(argument);
#include <cmath>
                ++next;
#include <cmath>
            } else if (p == "hasrelation" && next + 2 < parts.size() && parts[next + 2].starts_with("{")) {
#include <cmath>
                static constexpr Named kRelations[] = {{"enemy", L("is hostile to")}, {"friend", L("is friendly to")}, {"neutral", L("is neutral to")},
#include <cmath>
                                                       {"ally", L("is allied with")}, {"killmilitary", L("shoots at warships of")}, {"kill", L("shoots at ships of")},
#include <cmath>
                                                       {"dock", L("lets dock")}};
#include <cmath>
                if (auto l = label_for(kRelations, parts[next + 1])) key(l);
#include <cmath>
                else raw(readable_name(parts[next + 1]));
#include <cmath>
                say(parts[next + 2].substr(1, parts[next + 2].size() - 2));
#include <cmath>
                next += 2;
#include <cmath>
            } else if (p == "ismacro" && !argument.empty()) {
#include <cmath>
                key(L("is"));
#include <cmath>
                say(argument);
#include <cmath>
                ++next;
#include <cmath>
            } else if (p == "relationto" && !argument.empty()) {
#include <cmath>
                key(L(": relation to"));
#include <cmath>
                say(argument);
#include <cmath>
                ++next;
#include <cmath>
            } else if (auto has = label_for(kHas, p)) {
#include <cmath>
                raw("\xE2\x80\xBA");
#include <cmath>
                key(has);
#include <cmath>
            } else if (p.starts_with("{")) {
#include <cmath>
                raw("[");
#include <cmath>
                say(p.substr(1, p.size() - 2));
#include <cmath>
                raw("]");
#include <cmath>
            } else {
#include <cmath>
                raw("\xE2\x80\xBA " + readable_name(p));
#include <cmath>
            }
#include <cmath>
        }
#include <cmath>
        if (set) key(L("is known"));
#include <cmath>
    }
#include <cmath>
};
#include <cmath>

#include <cmath>
}  // namespace
#include <cmath>

#include <cmath>
std::vector<MissionWord> words_of(std::string_view expression, const Reader& reader) {
#include <cmath>
    Speaker s{reader, {}};
#include <cmath>
    s.say(expression);
#include <cmath>
    return std::move(s.out);
#include <cmath>
}
#include <cmath>

#include <cmath>
}  // namespace x4::md
#include <cmath>
