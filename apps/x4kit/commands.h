#pragma once
// commands that live outside main.cpp; main parses the command line and hands them what it parsed
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "x4/entity.h"
#include "x4/gamefs.h"

struct CommandLine {
    std::vector<std::string> pos;            // [0] is the command
    std::map<std::string, std::string> opt;  // --name value / --flag ""; a repeated option's values each end in '\n'
    std::vector<std::filesystem::path> projects;  // --project
    std::function<std::unique_ptr<x4::GameFs>()> with_project;  // the game with them, where `fs` is the one without
    bool has(const std::string& k) const { return opt.contains(k); }
    std::string get(const std::string& k, std::string def = {}) const {
        auto it = opt.find(k);
        return it == opt.end() ? def : it->second;
    }
};

int cmd_character(const CommandLine& a, x4::GameFs& fs);  // character.cpp
int cmd_motion(const CommandLine& a, x4::GameFs& fs);     // motion.cpp
int ani_rewrite(const x4::GameFs& fs, const std::string& filter);
int xmf_rewrite(const x4::GameFs& fs, const std::string& filter);  // ship.cpp
int cmd_scene(const CommandLine& a);
int cmd_ship(const CommandLine& a, const x4::GameFsOptions& options);
int xmf_frames(const x4::GameFs& fs, const std::string& filter);
int jcs_check(const x4::GameFs& fs, const std::string& filter);
int cmd_music(const CommandLine& a, x4::GameFs& fs);      // voice.cpp
int cmd_voice(const CommandLine& a, x4::GameFs& fs);      // voice.cpp
int cmd_mission(const CommandLine& a, const x4::GameFsOptions& options);  // mission.cpp
int cmd_ui(const CommandLine& a, const x4::EntityStore& store, const x4::GameFs& base);  // ui.cpp
int cmd_mcp(const CommandLine& a, const x4::GameFsOptions& options);  // mcp.cpp
int cmd_script(const CommandLine& a, const x4::GameFsOptions& options);  // script.cpp
