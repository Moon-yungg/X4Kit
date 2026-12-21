// Face shapes: what the shapes of other programs are called, and what the game's heads call the same movement
// (x4/character.h, docs/CHARACTERS.md "Face shapes")
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

#include "x4/character.h"

namespace x4 {
namespace {

std::string lower(std::string_view v) {
    std::string s(v);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// letters and digits, without what a program puts before every name: "Fcl_MTH_A" -> "mtha", "vrc.v_aa" -> "visemeaa"
std::string plain(std::string_view name) {
    std::string s;
    for (char c : name)
        if (std::isalnum(static_cast<unsigned char>(c))) s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (std::string_view p : {"blendshape1", "blendshape", "fcl", "facs"})
        if (s.size() > p.size() && s.starts_with(p)) s.erase(0, p.size());
    if (s.starts_with("vrcv")) s = "viseme" + s.substr(4);
    return s;
}

// A movement and the ways to make it of a model's shapes: the first whose parts are all there. "x*": left and right
// together. The names are ARKit's 52, Oculus' visemes, VRM 0 and 1, VRoid Studio's; the parts of the mixed ones are
// judged by eye, not measured
struct Piece {
    const char* shape;
    float amount = 1;
};
using Ways = std::vector<std::vector<Piece>>;

const std::map<std::string, Ways>& movements() {
    static const std::map<std::string, Ways> table{
        {"blink", {{{"blink"}}, {{"eyeblink*"}}, {{"blink*"}}, {{"eyeclose"}}, {{"eyesclosed"}}, {{"eyeclosed"}}, {{"eyeclose*"}}}},
        {"smile", {{{"smile"}}, {{"happy"}}, {{"joy"}}, {{"alljoy"}}, {{"mouthsmile"}}, {{"mouthsmile*"}}, {{"fun"}}, {{"allfun"}}, {{"relaxed"}}}},
        {"sad", {{{"sadness"}}, {{"sad"}}, {{"sorrow"}}, {{"allsorrow"}}, {{"mouthfrown*"}, {"browinnerup", 0.8f}}}},
        {"anger", {{{"anger"}}, {{"angry"}}, {{"allangry"}}, {{"browdown*"}, {"nosesneer*", 0.5f}, {"mouthfrown*", 0.3f}}}},
        {"fear", {{{"fear"}}, {{"surprised"}}, {{"surprise"}}, {{"allsurprised"}}, {{"browinnerup"}, {"eyewide*"}, {"mouthstretch*", 0.4f}, {"jawopen", 0.15f}}}},
        {"focus", {{{"focus"}}, {{"browdown*", 0.5f}, {"eyesquint*", 0.6f}}}},
        {"confidence", {{{"confidence"}}, {{"mouthsmile*", 0.4f}, {"eyesquint*", 0.3f}}}},
        {"frown", {{{"mouthfrown*"}}}},
        {"squint", {{{"eyesquint*"}}}},
        {"sneer", {{{"nosesneer*"}}}},
        {"outer brow up", {{{"browouterup*"}}}},
        {"inner brow up", {{{"browinnerup"}}, {{"browinnerup*"}}}},
        {"brow down", {{{"browdown*"}}}},
        {"upper lip up", {{{"mouthupperup*"}}}},
        {"lower lip down", {{{"mouthlowerdown*"}}}},
        {"open mouth", {{{"jawopen"}}, {{"mouthopen"}}}},
        {"narrow", {{{"mouthpucker"}}}},
        {"wide", {{{"mouthstretch*"}}}},
        {"eyes open", {{{"eyewide*"}}}},
        {"press", {{{"mouthpress*"}}, {{"mouthclose"}}}},
        // speech, by the game's sound sets
        {"sound 2", {{{"visemepp"}}, {{"mouthpress*", 0.7f}, {"mouthrollupper", 0.3f}, {"mouthrolllower", 0.3f}}, {{"mouthclose"}}}},
        {"sound 4", {{{"visemeaa"}}, {{"aa"}}, {{"a"}}, {{"mtha"}}, {{"jawopen", 0.7f}}, {{"mouthopen", 0.7f}}}},
        {"sound 8", {{{"visemee"}}, {{"ih"}}, {{"i"}}, {{"mthi"}}, {{"jawopen", 0.25f}, {"mouthstretch*", 0.4f}}}},
        {"sound 16", {{{"visemeo"}}, {{"oh"}}, {{"o"}}, {{"mtho"}}, {{"jawopen", 0.5f}, {"mouthfunnel", 0.5f}}}},
        {"sound 32", {{{"visemenn"}}, {{"visemedd"}}, {{"jawopen", 0.12f}, {"mouthupperup*", 0.2f}}, {{"i", 0.5f}}, {{"ih", 0.5f}}, {{"mthi", 0.5f}}}},
        {"sound 64", {{{"visemei"}}, {{"ee"}}, {{"e"}}, {{"mthe"}}, {{"mouthsmile*", 0.5f}, {"jawopen", 0.1f}}}},
        {"sound 128", {{{"visemeu"}}, {{"ou"}}, {{"u"}}, {{"mthu"}}, {{"mouthpucker", 0.9f}}}},
        {"sound 256", {{{"visemeff"}}, {{"mouthrolllower", 0.8f}, {"mouthupperup*", 0.2f}}, {{"u", 0.4f}}, {{"ou", 0.4f}}, {{"mthu", 0.4f}}}},
        {"sound 512", {{{"visemenn"}}, {{"visemedd"}}, {{"jawopen", 0.2f}}, {{"aa", 0.3f}}, {{"a", 0.3f}}, {{"mtha", 0.3f}}}},
        {"sound 1024", {{{"visemeu"}}, {{"ou"}}, {{"u"}}, {{"mthu"}}, {{"mouthpucker"}}}},
        {"sound 2048", {{{"visemerr"}}, {{"mouthfunnel", 0.5f}, {"jawopen", 0.1f}}, {{"oh", 0.5f}}, {{"o", 0.5f}}, {{"mtho", 0.5f}}}},
    };
    return table;
}

// which movement a shape of a game head is; empty for the shapes that make a face (noses, chins: <facemods>), which no
// other program has. `side`: 0, 'l', 'r'
std::string movement_of(const GameShape& g, char& side) {
    side = 0;
    if (g.phonemes && !(g.phonemes & (g.phonemes - 1))) return "sound " + std::to_string(g.phonemes);
    const std::string s = lower(g.name);
    const auto tail = s.substr(s.rfind('.') + 1);
    if (tail.find("emote") == tail.npos) {
        for (std::string_view w : {"blink", "smile", "anger", "fear"})
            if (tail == "mt_" + std::string(w)) return std::string(w);
        return tail == "mt_sadness" || tail == "mt_sad" ? "sad" : "";
    }
    auto has = [&](std::string_view w) { return tail.find(w) != tail.npos; };
    if (has("_lf_")) side = 'l';
    if (has("_rt_")) side = 'r';
    if (has("blink")) return "blink";
    if (has("smile") || has("smirk")) return "smile";
    if (has("sad_mouth") || has("frown")) return "frown";
    if (has("sad")) return "sad";
    if (has("anger")) return "anger";
    if (has("fear")) return "fear";
    if (has("focus")) return "focus";
    if (has("confidence")) return "confidence";
    if (has("squint") || has("low_lid_up")) return "squint";
    if (has("sneer") || has("wince")) return "sneer";
    if (has("up_lip_up")) return "upper lip up";
    if (has("low_lip_down")) return "lower lip down";
    if (has("outer_brow") || has("outerbrow") || has("brow_up")) return "outer brow up";
    if (has("brow") && (has("down") || has("_dn_") || has("mean"))) return "brow down";
    if (has("brow") && has("up")) return "inner brow up";
    if (has("open_mouth")) return "open mouth";
    if (has("open_eyes") || has("augen_auf")) return "eyes open";
    if (has("narrow")) return "narrow";
    if (has("wide")) return "wide";
    if (has("mmmmh")) return "press";
    if (has("ffffh")) return "sound 256";
    return {};
}

}  // namespace

std::vector<GameShape> game_shapes(const XacActor& head) {
    std::vector<GameShape> out;
    std::set<std::string> seen;
    for (auto& m : head.morphs)
        for (auto& t : m.targets)
            if (seen.insert(t.name).second) out.push_back({t.name, t.min, t.max, t.phonemes});
    return out;
}

std::vector<ShapeMatch> match_shapes(const std::vector<std::string>& model, const std::vector<GameShape>& game, std::vector<std::size_t>& unused) {
    std::vector<ShapeMatch> out;
    std::map<std::string, std::size_t> by_name, by_plain;
    for (std::size_t i = 0; i < model.size(); ++i) {
        by_name.emplace(lower(model[i]), i);
        by_plain.emplace(plain(model[i]), i);
    }
    std::vector<char> used(model.size(), 0), made(game.size(), 0);
    for (std::size_t g = 0; g < game.size(); ++g)
        if (auto it = by_name.find(lower(game[g].name)); it != by_name.end()) {
            out.push_back({game[g], {{it->second, 1.0f}}, true});
            used[it->second] = made[g] = 1;
        }
    // names as the game's heads have them ("arm.emote_blink") on a skeleton whose own head has others: they stay
    for (std::size_t i = 0; i < model.size(); ++i) {
        const std::string s = lower(model[i]);
        const auto dot = s.find('.');
        if (used[i] || dot == s.npos) continue;
        const auto tail = s.substr(dot + 1);
        static constexpr std::string_view starts[] = {"mt_", "phon_", "emote_", "deform_", "def_", "arf_"};
        if (std::none_of(std::begin(starts), std::end(starts), [&](std::string_view p) { return tail.starts_with(p); })) continue;
        GameShape g{model[i], 0, 1, 0};
        char side = 0;
        if (tail.starts_with("mt_") && movement_of(g, side).empty()) g.min = -1;  // (a slider of <facemods>)
        out.push_back({std::move(g), {{i, 1.0f}}, true});
        used[i] = 1;
    }
    auto find = [&](const std::string& name) -> std::optional<std::size_t> {
        auto it = by_plain.find(name);
        return it == by_plain.end() ? std::nullopt : std::optional(it->second);
    };
    for (std::size_t g = 0; g < game.size(); ++g) {
        if (made[g]) continue;
        char side = 0;
        const auto movement = movements().find(movement_of(game[g], side));
        if (movement == movements().end()) continue;
        for (auto& way : movement->second) {
            std::vector<std::pair<std::size_t, float>> from;
            bool whole = true;
            for (auto& piece : way) {
                std::string name = piece.shape;
                const bool both = name.back() == '*';
                if (both) name.pop_back();
                bool found = false;
                if (!both) {
                    if (side) break;  // (nothing that moves one half)
                    if (auto i = find(name)) from.push_back({*i, piece.amount}), found = true;
                } else {
                    for (auto [l, r] : {std::pair("left", "right"), std::pair("l", "r")}) {
                        const auto a = find(name + l), b = find(name + r);
                        if (!a || !b) continue;
                        if (side != 'r') from.push_back({*a, piece.amount});
                        if (side != 'l') from.push_back({*b, piece.amount});
                        found = true;
                        break;
                    }
                }
                if (!found && (&piece == way.data() || piece.amount > 0.5f)) {  // (a smaller part may be missing)
                    whole = false;
                    break;
                }
            }
            if (!whole || from.empty()) continue;
            for (auto& f : from) used[f.first] = 1;
            out.push_back({game[g], std::move(from), false});
            break;
        }
    }
    unused.clear();
    for (std::size_t i = 0; i < model.size(); ++i)
        if (!used[i]) unused.push_back(i);
    return out;
}

}  // namespace x4
