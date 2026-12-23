#pragma once
// The game's virtual file system: base catalogs, then every active extension's catalogs and loose files, and the
// merge that turns a base XML file plus every extension's <diff> into the document the game sees.
// docs/formats/extensions.md (layering) and docs/formats/xml_diff.md (merge)
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "x4/catalog.h"
#include "x4/extension.h"
#include "x4/xml.h"
#include "x4/xml_patch.h"

namespace x4 {

// the X4 folder: X4KIT_GAME, else the Steam libraries (app 392160); empty when not found
std::filesystem::path find_game_folder();
// the X4 folder a player means by `p`: itself, one inside it or above it (a Steam library, "common", "extensions", X4.exe);
// empty: there is none
std::filesystem::path game_folder_near(const std::filesystem::path& p);
bool is_game_folder(const std::filesystem::path& folder);  // holds 01.cat and version.dat

// <library>/steamapps/workshop/content/392160 of every Steam library (libraryfolders.vdf) that has one; `steam`: the
// Steam folder, empty for the installed one (registry)
std::vector<std::filesystem::path> find_workshop_folders(const std::filesystem::path& steam = {});

// the Steam Workshop items in one content/392160 folder: every numeric item folder with a content.xml at its root,
// as extension ws_<item> (the id the game gives them, docs/formats/extensions.md "Steam Workshop")
std::vector<Extension> scan_workshop(const std::filesystem::path& dir, std::vector<std::string>& warnings);

enum class Source { GameCatalog, ExtCatalog, SubstCatalog, Loose, SubstLoose };

struct FileRef {
    std::string path;   // virtual path (normalized)
    std::string owner;  // extension id, empty for the base game
    Source source = Source::GameCatalog;
    const Catalog* catalog = nullptr;
    const CatalogEntry* entry = nullptr;
    std::filesystem::path loose;  // for Source::Loose / SubstLoose
    std::uint64_t size = 0;
    std::string origin() const;   // "01.cat", "ego_dlc_boron/ext_01.cat", "mymod/libraries/wares.xml"
};

struct VirtualFile {
    std::string path;
    std::optional<FileRef> base;     // what the game loads before patches (base catalog, owning extension or subst)
    std::vector<FileRef> patches;    // extension files at the same path, in load order
};

enum class ExtensionSelect { Manifest, All, None, List };

struct GameFsOptions {
    std::filesystem::path game;                             // empty: find_game_folder()
    std::vector<std::filesystem::path> extension_dirs;      // extra folders holding extensions (a project's output)
    ExtensionSelect select = ExtensionSelect::Manifest;     // Manifest: content.xml enabled flag
    std::vector<std::string> extension_ids;                 // for ExtensionSelect::List
    std::vector<std::filesystem::path> extension_folders;   // single extensions, always active (an open project);
                                                            // they win over an installed copy with the same id
    std::vector<std::string> exclude_ids;                   // never active (the project while authoring its patches)
    std::filesystem::path user_folder;  // Documents\Egosoft\X4\<id>: its content.xml (the player's enable choices)
                                        // overrides content.xml `enabled` under ExtensionSelect::Manifest
    // X4Kit's own on/off per extension id, over the player's choice and content.xml (the editor's setting "extensions");
    // the game itself does not see it
    std::map<std::string, bool> overrides;
    bool workshop = false;              // scan the Steam Workshop items (find_workshop_folders); after every other
                                        // source, so a synced or local copy with the same id wins
    std::filesystem::path steam;        // Steam folder for the workshop scan; empty: the installed Steam
};

// what merge_xml does with an extension's whole (non-<diff>) XML file at a path the base already has; how the game
// treats these is open (docs/formats/extensions.md, "Non-diff files at base paths")
enum class NonDiffMode { Append, Ignore };

struct MergeStep {
    FileRef file;
    bool replaced = false;  // a whole file (subst, or a non-diff file in the owner's place) rather than a patch
    bool appended = false;  // a non-diff file at a path the base has: its root's children were appended (NonDiffMode)
    bool ignored = false;   // a non-diff file at a path the base has, left out (NonDiffMode::Ignore or another root)
    PatchReport report;
};

// two extensions changing the same part of a file; the later one is what the game sees (docs/formats/xml_diff.md,
// "Overlaps")
struct Overlap {
    enum class Kind {
        SameAttribute,  // both changed one attribute: the later value wins
        SameNode,       // both replaced or removed one element/text: the later wins
        Overrides,      // the later replaced or removed an element the earlier had changed inside (or added into)
        BuildsOn,       // the later changed inside an element the earlier had replaced: depends on the earlier
    } kind;
    std::string target;  // the later op's target
    std::string earlier, later;          // extension ids
    std::string earlier_sel, later_sel;  // the two ops' selectors
};

const char* to_string(Overlap::Kind k);

struct MergeResult {
    XmlDoc doc;
    std::vector<MergeStep> steps;
    std::vector<Overlap> overlaps;  // filled when merge_xml is asked for them
    std::size_t errors() const;
};

class GameFs {
public:
    static std::unique_ptr<GameFs> open(const GameFsOptions& options);

    const std::filesystem::path& game_folder() const { return game_; }
    std::string game_version() const;  // version.dat, e.g. "800"
    const std::vector<Extension>& extensions() const { return all_; }     // every one found
    const std::vector<Extension>& load_order() const { return active_; }  // the active ones, in load order
    const std::vector<std::string>& warnings() const { return warnings_; }
    std::size_t catalog_count() const;
    std::size_t tombstones() const { return tombstones_; }  // base files deleted by a later 0-byte entry

    const std::map<std::string, VirtualFile>& files() const { return files_; }
    const VirtualFile* find(std::string_view path) const;  // any spelling; normalized here
    std::vector<std::uint8_t> read(const FileRef& f) const;

    // the document the game sees at `path`: its base with every extension's patch applied in load order
    // `overlaps`: trace every op and report where extensions change the same parts (slower: a path per op)
    MergeResult merge_xml(std::string_view path, NonDiffMode mode = NonDiffMode::Append, bool overlaps = false) const;

private:
    struct Layer {
        Layer() = default;
        Layer(Layer&&) = default;
        Layer(const Layer&) = delete;  // move-only (catalogs are owned); lets vector move instead of copy
        std::string owner;
        std::string dir;  // Extension::dir: its own files are extensions/<dir>/...
        std::vector<std::unique_ptr<Catalog>> ext, subst;
        std::map<std::string, std::filesystem::path> loose, subst_loose;
    };
    void build_index();

    std::filesystem::path game_;
    std::vector<std::unique_ptr<Catalog>> base_;
    std::vector<Extension> all_, active_;
    std::vector<Layer> layers_;  // parallel to active_
    std::vector<std::string> warnings_;
    std::map<std::string, VirtualFile> files_;
    std::size_t tombstones_ = 0;
    std::set<std::string> projects_;  // ids from extension_folders (normalized)
};

}  // namespace x4
