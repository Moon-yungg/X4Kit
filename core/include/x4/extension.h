#pragma once
// Extensions (DLCs and mods): content.xml manifests and the load order the game derives from their dependencies.
// docs/formats/extensions.md
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace x4 {

struct Dependency {
    std::string id;       // empty: a game version requirement (`<dependency version="800"/>`)
    std::string version;
    bool optional = false;
    std::string name;
    std::string max_version;  // the newest that will do; empty: any
};

struct Extension {
    std::string id;  // content.xml id; the folder name when absent
    // the folder name the game knows it by: its files are extensions/<dir>/..., whatever the id (a published mod may
    // say id="SW Interworlds" in the folder starwarsmod_m1). A project keeps the published name in `.x4kit-folder`; without that it is the one its own index names, else the id.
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
// Names beginning with ego_ are Egosoft's: the game loads such an id only from a folder of the same name, and nothing else from
// such a folder.
bool id_fits_folder(const Extension& extension);
// A folder that somebody took for an extension and that is none to the game: content.xml cannot be read, or lies one folder deeper
// (an archive unpacked into a folder of its own). `inner`: that deeper folder's name, empty for one that cannot be read
struct BadFolder {
    std::filesystem::path folder;
    std::string id, name;  // as content.xml says, where it can be read; else the folder's name
    std::string inner, error;
};
std::vector<Extension> scan_extensions(const std::filesystem::path& dir, std::vector<std::string>& warnings, std::vector<BadFolder>* bad = nullptr);

// Orders `active` as the game does: Egosoft's DLCs first, then the mods in passes over their folder names (compared in
// upper case), each as soon as its dependencies are loaded. An extension whose required dependency is not active, or that
// is part of a ring of dependencies or waits for one, is dropped with a warning; `left_out` says so by id. A version that
// does not fit, of an extension or of the game (`game_version`, 900 = 9.00; 0: not known), only gives a warning.
// Those in `keep` (ids as normalize_path gives them: the mod that is open) stay in all the same; `left_out` still says why
// the game drops them.
struct LeftOut {
    enum Why { Missing, Ring, Unreadable } why;
    std::string detail;  // Missing: the id it needs; Unreadable: the error
};
using LeftOutMap = std::map<std::string, LeftOut>;  // by Extension::id
std::vector<Extension> load_order(std::vector<Extension> active, std::vector<std::string>& warnings, LeftOutMap* left_out = nullptr,
                                  int game_version = 0, const std::set<std::string>& keep = {});

}  // namespace x4
