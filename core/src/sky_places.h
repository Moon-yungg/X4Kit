#pragma once
// What the map knows of skies (map_edit.cpp), for sky.cpp
#include <set>
#include <string>
#include <string_view>

#include "x4/entity.h"

namespace x4 {

std::string game_sky(const EntityStore& store, std::string_view cluster);       // the one it has without the project; empty: the project made the cluster
std::string sky_component(const EntityStore& store, std::string_view cluster);  // that it shows; empty: no cluster, or none
std::string cluster_name(const EntityStore& store, std::string_view cluster);   // as written: "{20003,10001}"
// the project's clusters with this sky without the planets, and their sectors without the worlds, whose parts are not among `parts` (lower case)
EditedFiles planets_gone(const EntityStore& store, std::string_view sky, const std::set<std::string>& parts);

}  // namespace x4
