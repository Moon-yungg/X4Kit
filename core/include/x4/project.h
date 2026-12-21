#pragma once
// X4Kit projects: an extension in source form (content.xml + files at their game paths), built into the layout the
// game loads (ext_01.cat/.dat, subst_01.cat/.dat, loose UI files). docs/PROJECTS.md
#include <filesystem>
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

struct PackResult {
    std::filesystem::path folder;
    std::size_t ext = 0, subst = 0, loose = 0;
};

// Builds `project` into <out>/<id>/. Every XML file must parse. A folder already there is replaced only when an
// earlier pack made it (marker file), never otherwise. Throws Error.
PackResult pack_project(const std::filesystem::path& project, const std::filesystem::path& out);

// Copies a folder built by pack_project into <extensions_dir>/<id>/ and returns the files written. An existing folder
// there is replaced only when it carries pack's marker (an earlier install), never a folder made otherwise.
std::vector<std::filesystem::path> install_extension(const std::filesystem::path& built,
                                                     const std::filesystem::path& extensions_dir);

// Removes <extensions_dir>/<id>/ when pack's marker shows X4Kit put it there; throws Error otherwise.
void uninstall_extension(const std::filesystem::path& extensions_dir, const std::string& id);

}  // namespace x4
