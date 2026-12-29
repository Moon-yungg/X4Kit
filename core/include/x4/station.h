#pragma once
// A station's construction plan (libraries/constructionplans.xml): the modules it is built of, each with its place and the
// joint it hangs at. docs/MODELS.md, "Station plans"
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <pugixml.hpp>

#include "x4/model.h"

namespace x4 {

// where a plan's <entry> stands and how it is turned: <rotation yaw pitch roll> in degrees wins over <quaternion>
Transform plan_place(const pugi::xml_node& entry);

// Puts a <plan> into the shape all plans of the game have: entries numbered 1 to n, each after the one it hangs at
// (<predecessor>). A module whose neighbour went stands by itself, and one that hangs in a ring is let go at its first
void settle_plan(pugi::xml_node plan);

// --- the plans the player drew in the game's own planner ---

using KnownMacro = std::function<bool(std::string_view)>;  // whether the game and its mods as they are loaded now have a macro

struct SavedPlan {
    std::string id, name;
    std::size_t modules = 0;
    std::vector<std::string> missing;     // macros of modules that are not in the game and its mods as they are loaded now
    std::vector<std::string> extensions;  // names of the mods the plan says it needs
};
std::vector<std::filesystem::path> saved_plan_files();  // constructionplans.xml of the user's folder, and exported ones
std::vector<SavedPlan> read_saved_plans(const std::filesystem::path& file, const KnownMacro& known);
// one of them with its <entry> elements alone, settled, less modules and equipment nobody knows. Throws Error when it is not there or nothing is left
std::unique_ptr<pugi::xml_document> known_part_of_plan(const pugi::xml_document& file, std::string_view id, const KnownMacro& known);

}  // namespace x4
