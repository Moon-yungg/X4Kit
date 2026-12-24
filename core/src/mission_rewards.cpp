// What the game's mission offers pay. md/lib_reward_balancing.xml computes it: a base sum times a factor for the
// difficulty, for the mission's level, for the relation; each kind of mission then takes its share. docs/MISSIONS.md
#include "mission_script.h"

#include <cmath>
#include "project_text.h"

namespace x4 {

using namespace md;

namespace {

// "$Reward_Money__Result_Multiplied / 2 + $ResourceCost__Result": the kind's share of the computed sum in percent
struct Share {
    double percent = 100;
    std::string rest;  // what is added to it, as written
};
constexpr std::string_view kSum = "$Reward_Money__Result_Multiplied";

std::optional<Share> share_of(std::string_view e) {
    e = trim(e);
    if (!e.starts_with(kSum)) return std::nullopt;
    e.remove_prefix(kSum.size());
    Share s;
    if (auto plus = e.find(" + "); plus != std::string_view::npos) {
        s.rest = std::string(e.substr(plus));
        e = e.substr(0, plus);
    }
    for (e = trim(e); !e.empty(); e = trim(e)) {
        const char op = e[0];
        e = trim(e.substr(1));
        auto n = number_literal(e.substr(0, e.find(' ')));
        if ((op != '*' && op != '/') || !n || !n->unit.empty()) return std::nullopt;
        double v = 0;
        std::from_chars(n->number.data(), n->number.data() + n->number.size(), v);
        if (v <= 0) return std::nullopt;
        s.percent = op == '*' ? s.percent * v : s.percent / v;
        e = e.size() > n->number.size() ? e.substr(n->number.size()) : std::string_view();
    }
    return s;
}

// the one place of a script that turns the sum into the mission's reward
pugi::xml_node share_node(const pugi::xml_document& doc) {
    pugi::xml_node found;
    for (auto& x : doc.select_nodes("//set_value[@name='$RewardCr']"))
        if (share_of(x.node().attribute("exact").value())) {
            if (found) return {};
            found = x.node();
        }
    return found;
}

std::string percent_text(double p) {
    auto s = std::to_string(std::round(p * 100) / 100);
    while (s.ends_with("0")) s.pop_back();
    if (s.ends_with(".")) s.pop_back();
    return s;
}

struct Spot {
    std::string key, group, level;
    const char* label;
};

// the numbers of the library, by what they stand under rather than by their position
std::vector<Spot> spots(const pugi::xml_document& doc) {
    std::vector<Spot> out;
    auto cues = cues_of(doc);
    auto add = [&](const pugi::xml_node& n, const char* attr, const char* group, const char* label, std::string level = {}) {
        if (!n || !n.attribute(attr)) return;
        const std::string raw = n.attribute(attr).value();
        if (number_literal(raw)) out.push_back({place_of(n) + "@" + attr, group, std::move(level), label});
        else if (literal_tokens(raw).size() == 1) out.push_back({place_of(n) + "@" + attr + "~0", group, std::move(level), label});
    };
    auto by_level = [&](const char* library, const char* group) {
        auto it = cues.find(library);
        if (it == cues.end()) return;
        for (auto& x : it->second.select_nodes("actions/*[self::do_if or self::do_elseif][contains(@value, 'event.param.{2} == level.')]/set_value[@name='$Difficulty']")) {
            const std::string_view when = x.node().parent().attribute("value").value();
            add(x.node(), "exact", group, L("Factor"), std::string(when.substr(when.find("level."))));
        }
    };
    by_level("GetValue_Credits", "money");
    by_level("GetValue_Notoriety", "relation");
    auto named = [&](const char* cue, const char* path) {
        auto it = cues.find(cue);
        return it == cues.end() ? pugi::xml_node() : it->second.select_node(path).node();
    };
    auto base = named("Reward_Money", "actions/set_value[@name='$Value'][@min][@max][not(contains(@min, '$RelationBoost'))]");
    add(base, "min", "rules", L("Base sum, at least"));
    add(base, "max", "rules", L("Base sum, at most"));
    add(named("GetValue_Credits", "actions/set_value[@name='$MissionLevelIncrement']"), "exact", "rules", L("More money per mission level"));
    add(named("Apply_RewardMultiplier", "actions/do_elseif[contains(@value, 'signalleak')]/set_value[@name='$RewardMultiplier']"), "exact", "rules",
        L("Factor for offers from signal leaks"));
    add(named("Reward_Notoriety", "actions/set_value[@name='$Value']"), "exact", "rules", L("Base relation"));
    add(named("GetValue_Notoriety", "actions/set_value[@name='$MissionLevelIncrement']"), "exact", "rules", L("More relation per mission level"));
    return out;
}

}  // namespace

MissionStore::Rewards MissionStore::rewards(int lang) const {
    Rewards r;
    if (!game_->find(kRewardScript)) return r;
    auto doc = document(kRewardScript), base = document(kRewardScript, false);
    auto now = cues_of(*doc), game = cues_of(*base);
    Reader reader{texts_(lang), texts_(kEnglish)};
    for (auto& s : spots(*doc)) {
        auto p = parse_place(s.key);
        auto v = reader.at(find_place(now, *p), *p);
        if (!v) continue;
        v->key = s.key;
        v->label = s.label;
        v->min = 0;
        v->unit.clear();  // ("1.4f": a mark of the script's language, no measure)
        const std::string_view label = s.label;
        if (label.starts_with("Base sum")) v->unit = "Cr";
        // (added to 1 for each level: Value * (1 + (level - 1) * increment))
        v->percent = label.ends_with("per mission level");
        if (v->type == MissionValueType::Integer) v->type = MissionValueType::Number;
        // (the same place in the game's own file, as long as its list of cases is the same)
        for (auto& g : spots(*base))
            if (g.key == s.key && g.group == s.group && g.level == s.level)
                if (auto old = reader.at(find_place(game, *p), *p)) {
                    v->has_game = true;
                    v->game_text = old->text;
                }
        r.values.push_back({s.group, s.level, std::move(*v)});
    }
    for (auto& [path, vf] : game_->files()) {
        if (!vf.base || !path.ends_with(".xml") || !(path.starts_with("md/gm") || has(path, "/md/gm"))) continue;
        if (!scan(path).mission) continue;
        auto n = share_node(*document(path));
        if (!n) continue;
        auto share = *share_of(n.attribute("exact").value());
        RewardShare s;
        s.mission = summary(path, scan(path), lang);
        s.costs_refunded = has(share.rest, "$ResourceCost");
        s.value.key = "share:" + path;
        s.value.label = L("Share of the reward");
        s.value.type = MissionValueType::Number;
        s.value.text = percent_text(share.percent);
        s.value.unit = "%";
        s.value.min = 1;
        s.value.max = 10000;
        if (auto old = share_node(*document(path, false))) {
            s.value.has_game = true;
            s.value.game_text = percent_text(share_of(old.attribute("exact").value())->percent);
        }
        r.shares.push_back(std::move(s));
    }
    return r;
}

EditedFiles MissionStore::revert_rewards(int lang) const {
    std::vector<MissionChange> shares;
    for (auto& s : rewards(lang).shares)
        if (s.value.has_game && s.value.text != s.value.game_text) shares.push_back({s.value.key, s.value.game_text, {}});
    auto files = edit_rewards(shares, lang);
    if (touched(kRewardScript)) files[kRewardScript] = clone(*document(kRewardScript, false));
    return files;
}

EditedFiles MissionStore::edit_rewards(const std::vector<MissionChange>& changes, int lang) const {
    if (project_.empty()) throw Error("no project is open");
    EditedFiles files;
    DocumentSource source = [this](const std::string& p, bool with_project) { return document(p, with_project); };
    std::vector<MissionChange> numbers;
    std::set<std::string> known;
    for (auto& s : spots(*document(kRewardScript))) known.insert(s.key);
    for (auto& c : changes) {
        if (!c.key.starts_with("share:")) {
            if (!known.contains(c.key)) throw Error(c.key + " is no number of the rewards");
            numbers.push_back(c);
            continue;
        }
        const std::string path = c.key.substr(6);
        if (!is_mission(path)) throw Error(path + " is no mission script");
        auto n = share_node(editable_document(files, source, path));
        auto value = number_literal(c.text);
        double p = 0;
        if (value) std::from_chars(value->number.data(), value->number.data() + value->number.size(), p);
        if (!n || !value || !value->unit.empty() || p < 1 || p > 10000) throw Error(c.key + ": '" + c.text.substr(0, 40) + "' is not a share from 1 to 10000 percent");
        auto now = *share_of(n.attribute("exact").value());
        if (c.was && *c.was != percent_text(now.percent)) throw Error(c.key + ": was changed in the meantime");
        if (percent_text(p) == percent_text(now.percent)) {
            files.erase(path);
            continue;
        }
        // back to the game's: its own way of writing it; else as story_boron.xml does it for money (whole numbers only:
        // the game cannot multiply a sum with 1.5)
        std::string next = std::string(kSum) + (p == 100 ? "" : " * " + std::to_string(std::lround(p)) + " / 100") + now.rest;
        if (auto old = share_node(*document(path, false)))
            if (percent_text(share_of(old.attribute("exact").value())->percent) == percent_text(p)) next = old.attribute("exact").value();
        n.attribute("exact").set_value(next.c_str());
    }
    if (!numbers.empty()) change(files, kRewardScript, numbers, lang);
    return files;
}

}  // namespace x4
