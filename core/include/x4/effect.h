#pragma once
// What libraries/effects.xml shows for an effect (a muzzle flash, a hit): models that come and go. Its sounds, shakes, sparks and
// lamps have none
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "x4/gamefs.h"

namespace x4 {

struct EffectLayer {
    std::string macro;
    double delay = 0, duration = 0, fadeout = 0;  // seconds, from the effect's beginning
    double scale = 1;                             // the middle of its smallest and largest
    double chance = 100;                          // percent
};
// with those of the effects it names, in the order of the file; empty: no such effect, or it names no model
std::vector<EffectLayer> effect_layers(const GameFs& fs, std::string_view effect);
std::vector<EffectLayer> effect_layers(const pugi::xml_node& effects, std::string_view effect);  // the root of libraries/effects.xml, as it may be edited

}  // namespace x4
