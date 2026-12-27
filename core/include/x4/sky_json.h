#pragma once
// Skies as JSON: what the editor's page, an AI client and `x4kit-cli sky` speak. Colours "#rrggbb", places in metres,
// turns as quaternions x y z w
#include <nlohmann/json_fwd.hpp>

#include "x4/sky.h"

namespace x4 {

nlohmann::json sky_summary_json(const EntityStore& store, const SkySummary& s, int lang);  // {id, title, own, like, clusters: [{id, name}]}
nlohmann::json sky_json(const EntityStore& store, const Sky& s, int lang);                  // the same with {parts, lights, stars}
// {title, places: {part: {at, turn, scale}}, removed: [part], looks: {part: {hue, saturation, brightness, color}}, pictures: {part: file},
// lights: {name: {color, intensity, at, lens}}, no_stars}; throws Error. `now`: what a light keeps that is not named
SkyChanges sky_changes(const nlohmann::json& j, const Sky& now);
// {kind: parts | planet | picture | backdrop | model, from, parts, name, at, turn, radius, picture, glow, relief, model: files, atmosphere}
SkyAddition sky_addition(const nlohmann::json& j);

}  // namespace x4
