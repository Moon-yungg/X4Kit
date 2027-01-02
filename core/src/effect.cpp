#include "x4/effect.h"

#include <algorithm>
#include <functional>

#include <pugixml.hpp>

namespace x4 {

std::vector<EffectLayer> effect_layers(const GameFs& fs, std::string_view effect) {
    constexpr const char* kFile = "libraries/effects.xml";
    if (!fs.find(kFile)) return {};
    const auto merged = fs.merge_xml(kFile);
    return effect_layers(merged.doc->document_element(), effect);
}

std::vector<EffectLayer> effect_layers(const pugi::xml_node& effects, std::string_view effect) {
    constexpr double kEndless = 5;  // (-1 or none: until whoever began it ends it)
    constexpr std::size_t kMost = 64;  // (the game's largest has 30; effects may name each other in a ring)
    std::vector<EffectLayer> out;
    const auto seconds = [](const pugi::xml_node& n, const char* what) { return std::clamp(n.attribute(what).as_double(), 0.0, 600.0); };
    std::function<void(std::string_view, double, int)> add = [&](std::string_view name, double at, int depth) {
        if (depth > 6 || name.empty()) return;
        const auto e = effects.find_child([&](const pugi::xml_node& n) { return name == n.attribute("name").value(); });
        for (auto r : e.child("references").children("reference")) add(r.attribute("effect").value(), at + seconds(r, "delay"), depth + 1);
        for (auto x : e.child("elements").children("element")) {
            if (out.size() >= kMost) return;
            const double from = at + seconds(x, "delay");
            if (const std::string macro = x.attribute("ref").value(); !macro.empty())
                out.push_back({macro, from, x.attribute("duration").as_double(-1) < 0 ? kEndless : seconds(x, "duration"), seconds(x, "fadeout"),
                               std::clamp((x.attribute("minscale").as_double(1) + x.attribute("maxscale").as_double(1)) / 2, 0.001, 1000.0), std::clamp(x.attribute("chance").as_double(100), 0.0, 100.0)});
            add(x.attribute("forkeffect").value(), from, depth + 1);
        }
    };
    add(effect, 0, 0);
    return out;
}

}  // namespace x4
