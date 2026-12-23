#pragma once
// Extensions (DLCs and mods): content.xml manifests and the load order the game derives from their dependencies.
// docs/formats/extensions.md
#include <filesystem>
#include <string>
#include <vector>

namespace x4 {

struct Dependency {
    std::string id;       // empty: a game version requirement (`<dependency version="800"/>`)
    std::string version;
    bool optional = false;
    std::string name;
};

struct Extension {
    std::string id;  // content.xml id; the folder name when absent
    // the folder name the game knows it by: its files are extensions/<dir>/..., whatever the id (a published mod may
    // say id="SW Interworlds" in the folder starwarsmod_m1). A project keeps the published name in `.x4kit-folder`.
    std::string dir;
    std::string name, description, author, version, date;
    bool enabled = true;  // the manifest default; the player's choice in the game's extension menu is not read here
    bool save = false;    // savegames depend on it
    std::vector<Dependency> dependencies;
    std::filesystem::path folder;
    std::string workshop;  // Steam Workshop item number when the id is ws_<number>; empty for every other extension
};

Extension parse_extension(const std::filesystem::path& folder);  // throws Error on a missing or malformed content.xml

// every folder with a content.xml directly under `dir`; folders that fail to parse are reported in `warnings`
std::vector<Extension> scan_extensions(const std::filesystem::path& dir, std::vector<std::string>& warnings);

// Orders `active` as the game does: Egosoft's DLCs first, then round by round the mods whose dependencies are loaded, each
// round by folder name (case-insensitive). An extension whose required dependency is not active is dropped with a warning;
// a cycle is reported and broken by folder name.
std::vector<Extension> load_order(std::vector<Extension> active, std::vector<std::string>& warnings);

}  // namespace x4
