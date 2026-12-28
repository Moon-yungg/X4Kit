#pragma once
// X4Kit projects: an extension in source form (content.xml + files at their game paths), built into the layout the
// game loads (ext_01.cat/.dat, subst_01.cat/.dat, loose UI files). docs/PROJECTS.md
#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "x4/catalog.h"

namespace x4 {

struct ProjectFiles {
    std::vector<CatalogInput> ext;    // into ext_01.cat
    std::vector<CatalogInput> subst;  // subst/<path> -> subst_01.cat at <path>
    std::vector<CatalogInput> loose;  // copied as files: ui.xml and ui/ (the game loads UI Lua from loose files)
};

// sorts a project's files into the three groups; dot files/folders and content.xml are left out
ProjectFiles scan_project(const std::filesystem::path& project);

struct NewProject {
    std::string id, name, description, author, version = "100", game_version;
    std::vector<std::string> optional_dependencies;  // loaded first if present (the DLCs)
};

// writes <dir>/content.xml; throws Error when one exists already
void create_project(const std::filesystem::path& dir, const NewProject& p);

// Makes the project load after another extension: an optional dependency in its content.xml, which works without that
// extension, too. False when it says so already
bool load_after(const std::filesystem::path& project, const std::string& id);

// The collision shapes (.jcs) a project brings. 9.00 reads another layout than 8.00 and crashes on the wrong one
// (docs/formats/jcs.md)
struct ProjectShapes {
    std::size_t count = 0;
    std::vector<std::filesystem::path> other;  // those this game version cannot read
};
ProjectShapes project_shapes(const std::filesystem::path& project, int game_version);
// The same of any mod, as it is installed, too: read from its catalogs, by the names the game knows them by
struct ModShapes {
    std::size_t count = 0;
    std::vector<std::string> v8, v9;  // those of 8.00 and of 9.00; the rest are shapes X4Kit does not know
    std::set<std::string> unused;  // of v8: no part of the mod's components that can be hit asks for them, so the game never opens them
};
ModShapes mod_shapes(const std::filesystem::path& folder);
// writes those anew for this game version, all or none; returns how many
std::size_t convert_shapes(const std::filesystem::path& project, int game_version);

struct PackResult {
    std::filesystem::path folder;
    std::size_t ext = 0, subst = 0, loose = 0;
    std::size_t shapes = 0;  // collision shapes in it
};

// Builds `project` into <out>/<id>/. Every XML file must parse. A folder already there is replaced only when an
// earlier pack made it (marker file), never otherwise. `game_version` (800, 900): the X4 it is for; collision shapes go into
// it in that version's layout and content.xml asks for that X4, the project keeps its own; 0: as they are. Throws Error.
PackResult pack_project(const std::filesystem::path& project, const std::filesystem::path& out, int game_version = 0);

// The same build as one file to hand on (Nexus, a forum, a friend): <out>/<folder>-<version>.zip with the mod's folder in
// it, to be unpacked into X4's extensions folder. X4Kit's own notes stay out. Never replaces a file: "... (2).zip". With
// `game_version` and collision shapes in the mod the name says which X4 it is for: "...-X4-9.00.zip"
struct ZipResult {
    std::filesystem::path file;
    std::size_t files = 0;
    std::uint64_t bytes = 0;  // of the ZIP
};
ZipResult zip_project(const std::filesystem::path& project, const std::filesystem::path& out, int game_version = 0);

struct UnpackResult {
    std::size_t ext = 0, subst = 0, loose = 0;  // files written
    std::uint64_t bytes = 0;
    std::vector<std::string> notes;  // what the source form cannot keep as it was
};

// The whole mod into `<parent>/<its folder's name>`, to work on there while the first stays as it is; returns that folder. The name stays, since
// a mod's index may name its files by it (the X4 Sector Creator's does). Folders like .git stay behind. Throws Error where something is already
std::filesystem::path copy_project(const std::filesystem::path& project, const std::filesystem::path& parent);

// The source form of a packed extension (ext_NN.cat, subst_NN.cat, loose files beside them), as a project that
// pack_project builds again: every file byte for byte at its path, a later catalog winning as in the game; subst files
// under subst/. `out` must not exist or be empty. `progress(done, total)` in bytes; throws Error, also when the drive
// has too little room. docs/PROJECTS.md "Packed mods"
UnpackResult unpack_extension(const std::filesystem::path& packed, const std::filesystem::path& out,
                              const std::function<void(std::uint64_t, std::uint64_t)>& progress = {});
// whether a folder holds a packed extension (its files in catalogs) rather than a project
bool is_packed_extension(const std::filesystem::path& folder);
// throws MessageError for a packed one. To be asked before anything is written into a mod: the game reads its catalogs first, so
// that a loose patch beside them does nothing
void require_unpacked(const std::filesystem::path& project);

// Copies a folder built by pack_project into <extensions_dir>/<id>/ and returns the files written. An existing folder
// there is replaced only when it carries pack's marker (an earlier install), never a folder made otherwise.
std::vector<std::filesystem::path> install_extension(const std::filesystem::path& built,
                                                     const std::filesystem::path& extensions_dir);

// Removes <extensions_dir>/<id>/ when pack's marker shows X4Kit put it there; throws Error otherwise.
void uninstall_extension(const std::filesystem::path& extensions_dir, const std::string& id);

}  // namespace x4
