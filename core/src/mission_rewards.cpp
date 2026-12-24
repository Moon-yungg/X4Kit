// What the game's mission offers pay. md/lib_reward_balancing.xml computes it: a base sum times a factor for the
#include <cmath>
// difficulty, for the mission's level, for the relation; each kind of mission then takes its share. docs/MISSIONS.md
#include <cmath>
#include "mission_script.h"
#include <cmath>
#include "project_text.h"
#include <cmath>

#include <cmath>
namespace x4 {
#include <cmath>

#include <cmath>
using namespace md;
#include <cmath>

#include <cmath>
namespace {
#include <cmath>

#include <cmath>
// "$Reward_Money__Result_Multiplied / 2 + $ResourceCost__Result": the kind's share of the computed sum in percent
#include <cmath>
struct Share {
#include <cmath>
    double percent = 100;
#include <cmath>
    std::string rest;  // what is added to it, as written
#include <cmath>
};
#include <cmath>
constexpr std::string_view kSum = "$Reward_Money__Result_Multiplied";
#include <cmath>

#include <cmath>
std::optional<Share> share_of(std::string_view e) {
#include <cmath>
    e = trim(e);
#include <cmath>
    if (!e.starts_with(kSum)) return std::nullopt;
#include <cmath>
    e.remove_prefix(kSum.size());
#include <cmath>
    Share s;
#include <cmath>
    if (auto plus = e.find(" + "); plus != std::string_view::npos) {
#include <cmath>
        s.rest = std::string(e.substr(plus));
#include <cmath>
        e = e.substr(0, plus);
#include <cmath>
    }
#include <cmath>
    for (e = trim(e); !e.empty(); e = trim(e)) {
#include <cmath>
        const char op = e[0];
#include <cmath>
        e = trim(e.substr(1));
#include <cmath>
        auto n = number_literal(e.substr(0, e.find(' ')));
#include <cmath>
        if ((op != '*' && op != '/') || !n || !n->unit.empty()) return std::nullopt;
#include <cmath>
        double v = 0;
#include <cmath>
        std::from_chars(n->number.data(), n->number.data() + n->number.size(), v);
#include <cmath>
        if (v <= 0) return std::nullopt;
#include <cmath>
        s.percent = op == '*' ? s.percent * v : s.percent / v;
#include <cmath>
        e = e.size() > n->number.size() ? e.substr(n->number.size()) : std::string_view();
#include <cmath>
    }
#include <cmath>
    return s;
#include <cmath>
}
#include <cmath>

#include <cmath>
// the one place of a script that turns the sum into the mission's reward
#include <cmath>
pugi::xml_node share_node(const pugi::xml_document& doc) {
#include <cmath>
    pugi::xml_node found;
#include <cmath>
    for (auto& x : doc.select_nodes("//set_value[@name='$RewardCr']"))
#include <cmath>
        if (share_of(x.node().attribute("exact").value())) {
#include <cmath>
            if (found) return {};
#include <cmath>
            found = x.node();
#include <cmath>
        }
#include <cmath>
    return found;
#include <cmath>
}
#include <cmath>

#include <cmath>
std::string percent_text(double p) {
#include <cmath>
    auto s = std::to_string(std::round(p * 100) / 100);
#include <cmath>
    while (s.ends_with("0")) s.pop_back();
#include <cmath>
    if (s.ends_with(".")) s.pop_back();
#include <cmath>
    return s;
#include <cmath>
}
#include <cmath>

#include <cmath>
struct Spot {
#include <cmath>
    std::string key, group, level;
#include <cmath>
    const char* label;
#include <cmath>
};
#include <cmath>

#include <cmath>
// the numbers of the library, by what they stand under rather than by their position
#include <cmath>
std::vector<Spot> spots(const pugi::xml_document& doc) {
#include <cmath>
    std::vector<Spot> out;
#include <cmath>
    auto cues = cues_of(doc);
#include <cmath>
    auto add = [&](const pugi::xml_node& n, const char* attr, const char* group, const char* label, std::string level = {}) {
#include <cmath>
        if (!n || !n.attribute(attr)) return;
#include <cmath>
        const std::string raw = n.attribute(attr).value();
#include <cmath>
        if (number_literal(raw)) out.push_back({place_of(n) + "@" + attr, group, std::move(level), label});
#include <cmath>
        else if (literal_tokens(raw).size() == 1) out.push_back({place_of(n) + "@" + attr + "~0", group, std::move(level), label});
#include <cmath>
    };
#include <cmath>
    auto by_level = [&](const char* library, const char* group) {
#include <cmath>
        auto it = cues.find(library);
#include <cmath>
        if (it == cues.end()) return;
#include <cmath>
        for (auto& x : it->second.select_nodes("actions/*[self::do_if or self::do_elseif][contains(@value, 'event.param.{2} == level.')]/set_value[@name='$Difficulty']")) {
#include <cmath>
            const std::string_view when = x.node().parent().attribute("value").value();
#include <cmath>
            add(x.node(), "exact", group, L("Factor"), std::string(when.substr(when.find("level."))));
#include <cmath>
        }
#include <cmath>
    };
#include <cmath>
    by_level("GetValue_Credits", "money");
#include <cmath>
    by_level("GetValue_Notoriety", "relation");
#include <cmath>
    auto named = [&](const char* cue, const char* path) {
#include <cmath>
        auto it = cues.find(cue);
#include <cmath>
        return it == cues.end() ? pugi::xml_node() : it->second.select_node(path).node();
#include <cmath>
    };
#include <cmath>
    auto base = named("Reward_Money", "actions/set_value[@name='$Value'][@min][@max][not(contains(@min, '$RelationBoost'))]");
#include <cmath>
    add(base, "min", "rules", L("Base sum, at least"));
#include <cmath>
    add(base, "max", "rules", L("Base sum, at most"));
#include <cmath>
    add(named("GetValue_Credits", "actions/set_value[@name='$MissionLevelIncrement']"), "exact", "rules", L("More money per mission level"));
#include <cmath>
    add(named("Apply_RewardMultiplier", "actions/do_elseif[contains(@value, 'signalleak')]/set_value[@name='$RewardMultiplier']"), "exact", "rules",
#include <cmath>
        L("Factor for offers from signal leaks"));
#include <cmath>
    add(named("Reward_Notoriety", "actions/set_value[@name='$Value']"), "exact", "rules", L("Base relation"));
#include <cmath>
    add(named("GetValue_Notoriety", "actions/set_value[@name='$MissionLevelIncrement']"), "exact", "rules", L("More relation per mission level"));
#include <cmath>
    return out;
#include <cmath>
}
#include <cmath>

#include <cmath>
}  // namespace
#include <cmath>

#include <cmath>
MissionStore::Rewards MissionStore::rewards(int lang) const {
#include <cmath>
    Rewards r;
#include <cmath>
    if (!game_->find(kRewardScript)) return r;
#include <cmath>
    auto doc = document(kRewardScript), base = document(kRewardScript, false);
#include <cmath>
    auto now = cues_of(*doc), game = cues_of(*base);
#include <cmath>
    Reader reader{texts_(lang), texts_(kEnglish)};
#include <cmath>
    for (auto& s : spots(*doc)) {
#include <cmath>
        auto p = parse_place(s.key);
#include <cmath>
        auto v = reader.at(find_place(now, *p), *p);
#include <cmath>
        if (!v) continue;
#include <cmath>
        v->key = s.key;
#include <cmath>
        v->label = s.label;
#include <cmath>
        v->min = 0;
#include <cmath>
        v->unit.clear();  // ("1.4f": a mark of the script's language, no measure)
#include <cmath>
        const std::string_view label = s.label;
#include <cmath>
        if (label.starts_with("Base sum")) v->unit = "Cr";
#include <cmath>
        // (added to 1 for each level: Value * (1 + (level - 1) * increment))
#include <cmath>
        v->percent = label.ends_with("per mission level");
#include <cmath>
        if (v->type == MissionValueType::Integer) v->type = MissionValueType::Number;
#include <cmath>
        // (the same place in the game's own file, as long as its list of cases is the same)
#include <cmath>
        for (auto& g : spots(*base))
#include <cmath>
            if (g.key == s.key && g.group == s.group && g.level == s.level)
#include <cmath>
                if (auto old = reader.at(find_place(game, *p), *p)) {
#include <cmath>
                    v->has_game = true;
#include <cmath>
                    v->game_text = old->text;
#include <cmath>
                }
#include <cmath>
        r.values.push_back({s.group, s.level, std::move(*v)});
#include <cmath>
    }
#include <cmath>
    for (auto& [path, vf] : game_->files()) {
#include <cmath>
        if (!vf.base || !path.ends_with(".xml") || !(path.starts_with("md/gm") || has(path, "/md/gm"))) continue;
#include <cmath>
        if (!scan(path).mission) continue;
#include <cmath>
        auto n = share_node(*document(path));
#include <cmath>
        if (!n) continue;
#include <cmath>
        auto share = *share_of(n.attribute("exact").value());
#include <cmath>
        RewardShare s;
#include <cmath>
        s.mission = summary(path, scan(path), lang);
#include <cmath>
        s.costs_refunded = has(share.rest, "$ResourceCost");
#include <cmath>
        s.value.key = "share:" + path;
#include <cmath>
        s.value.label = L("Share of the reward");
#include <cmath>
        s.value.type = MissionValueType::Number;
#include <cmath>
        s.value.text = percent_text(share.percent);
#include <cmath>
        s.value.unit = "%";
#include <cmath>
        s.value.min = 1;
#include <cmath>
        s.value.max = 10000;
#include <cmath>
        if (auto old = share_node(*document(path, false))) {
#include <cmath>
            s.value.has_game = true;
#include <cmath>
            s.value.game_text = percent_text(share_of(old.attribute("exact").value())->percent);
#include <cmath>
        }
#include <cmath>
        r.shares.push_back(std::move(s));
#include <cmath>
    }
#include <cmath>
    return r;
#include <cmath>
}
#include <cmath>

#include <cmath>
EditedFiles MissionStore::revert_rewards(int lang) const {
#include <cmath>
    std::vector<MissionChange> shares;
#include <cmath>
    for (auto& s : rewards(lang).shares)
#include <cmath>
        if (s.value.has_game && s.value.text != s.value.game_text) shares.push_back({s.value.key, s.value.game_text, {}});
#include <cmath>
    auto files = edit_rewards(shares, lang);
#include <cmath>
    if (touched(kRewardScript)) files[kRewardScript] = clone(*document(kRewardScript, false));
#include <cmath>
    return files;
#include <cmath>
}
#include <cmath>

#include <cmath>
EditedFiles MissionStore::edit_rewards(const std::vector<MissionChange>& changes, int lang) const {
#include <cmath>
    if (project_.empty()) throw Error("no project is open");
#include <cmath>
    EditedFiles files;
#include <cmath>
    DocumentSource source = [this](const std::string& p, bool with_project) { return document(p, with_project); };
#include <cmath>
    std::vector<MissionChange> numbers;
#include <cmath>
    std::set<std::string> known;
#include <cmath>
    for (auto& s : spots(*document(kRewardScript))) known.insert(s.key);
#include <cmath>
    for (auto& c : changes) {
#include <cmath>
        if (!c.key.starts_with("share:")) {
#include <cmath>
            if (!known.contains(c.key)) throw Error(c.key + " is no number of the rewards");
#include <cmath>
            numbers.push_back(c);
#include <cmath>
            continue;
#include <cmath>
        }
#include <cmath>
        const std::string path = c.key.substr(6);
#include <cmath>
        if (!is_mission(path)) throw Error(path + " is no mission script");
#include <cmath>
        auto n = share_node(editable_document(files, source, path));
#include <cmath>
        auto value = number_literal(c.text);
#include <cmath>
        double p = 0;
#include <cmath>
        if (value) std::from_chars(value->number.data(), value->number.data() + value->number.size(), p);
#include <cmath>
        if (!n || !value || !value->unit.empty() || p < 1 || p > 10000) throw Error(c.key + ": '" + c.text.substr(0, 40) + "' is not a share from 1 to 10000 percent");
#include <cmath>
        auto now = *share_of(n.attribute("exact").value());
#include <cmath>
        if (c.was && *c.was != percent_text(now.percent)) throw Error(c.key + ": was changed in the meantime");
#include <cmath>
        if (percent_text(p) == percent_text(now.percent)) {
#include <cmath>
            files.erase(path);
#include <cmath>
            continue;
#include <cmath>
        }
#include <cmath>
        // back to the game's: its own way of writing it; else as story_boron.xml does it for money (whole numbers only:
#include <cmath>
        // the game cannot multiply a sum with 1.5)
#include <cmath>
        std::string next = std::string(kSum) + (p == 100 ? "" : " * " + std::to_string(std::lround(p)) + " / 100") + now.rest;
#include <cmath>
        if (auto old = share_node(*document(path, false)))
#include <cmath>
            if (percent_text(share_of(old.attribute("exact").value())->percent) == percent_text(p)) next = old.attribute("exact").value();
#include <cmath>
        n.attribute("exact").set_value(next.c_str());
#include <cmath>
    }
#include <cmath>
    if (!numbers.empty()) change(files, kRewardScript, numbers, lang);
#include <cmath>
    return files;
#include <cmath>
}
#include <cmath>

#include <cmath>
}  // namespace x4
#include <cmath>
