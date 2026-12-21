#pragma once
// What a project changes, all kinds together: the one list "My mod" and `x4kit-cli entity --changes` show
#include <filesystem>
#include <string>
#include <vector>

#include "x4/entity.h"

namespace x4 {

class MissionStore;

std::vector<ProjectChange> with_mission_changes(const MissionStore& store, std::vector<ProjectChange> changes, int lang);

// An NPC of one's own is one entry ("mycharacter") instead of its files, macro and materials; an NPC of the game
// ("character") tells which groups it joined or left and which parts were exchanged. Lists of ids stand comma separated
std::vector<ProjectChange> with_character_changes(const EntityStore& store, const std::filesystem::path& project, const std::string& mod,
                                                  std::vector<ProjectChange> changes);

// `project`: its folder, `mod`: its id
std::vector<ProjectChange> project_summary(const EntityStore& store, const MissionStore& missions, const std::filesystem::path& project,
                                           const std::string& mod, int lang);

}  // namespace x4
