#pragma once
// The game's virtual file system: base catalogs, then every active extension's catalogs and loose files, and the
// merge that turns a base XML file plus every extension's <diff> into the document the game sees.
// docs/formats/extensions.md (layering) and docs/formats/xml_diff.md (merge)
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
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
std::filesystem::path find_steam_folder();  // the installed Steam (registry; on Linux its usual folders), empty when there is none
std::vector<std::filesystem::path> steam_library_folders();  // every library of every Steam here (on Linux the system's, Flatpak's, Snap's)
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

// Every virtual file by its normalized path, in order. The game has half a million of them, so a view with an open mod
// is a few changed files lying over the shared table of the view without it.
class FileTable {
public:
    using Map = std::map<std::string, VirtualFile>;

    class const_iterator {
    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = Map::value_type;
        using difference_type = std::ptrdiff_t;
        using pointer = const value_type*;
        using reference = const value_type&;
        const_iterator() = default;
        reference operator*() const { return from_over_ ? *over_ : *under_; }
        pointer operator->() const { return &**this; }
        const_iterator& operator++();
        const_iterator operator++(int) { auto old = *this; ++*this; return old; }
        bool operator==(const const_iterator& o) const { return under_ == o.under_ && over_ == o.over_; }

    private:
        friend class FileTable;
        const_iterator(const FileTable& t, Map::const_iterator under, Map::const_iterator over);
        void settle();  // which of the two comes next; one path in both: the upper
        Map::const_iterator under_, under_end_, over_, over_end_;
        bool from_over_ = false;
    };

    FileTable() : under_(std::make_shared<Map>()) {}
    explicit FileTable(Map all) : under_(std::make_shared<const Map>(std::move(all))) {}
    const_iterator begin() const { return {*this, under_->begin(), over_.begin()}; }
    const_iterator end() const { return {*this, under_->end(), over_.end()}; }
    const_iterator lower_bound(const std::string& path) const { return {*this, under_->lower_bound(path), over_.lower_bound(path)}; }
    const_iterator find(const std::string& path) const;
    const VirtualFile& at(const std::string& path) const;  // throws std::out_of_range
    bool contains(const std::string& path) const { return over_.contains(path) || under_->contains(path); }
    std::size_t size() const { return under_->size() + added_; }

    VirtualFile& edit(const std::string& path);  // the file to change in this view alone; a new one is empty

private:
    std::shared_ptr<const Map> under_;
    Map over_;
    std::size_t added_ = 0;  // those of over_ that under_ does not have
};

class GameFs {
public:
    // `without`: the same game without the open project (options.extension_folders); what the two share is taken from it
    // instead of being read and kept a second time
    static std::unique_ptr<GameFs> open(const GameFsOptions& options, const GameFs* without = nullptr);

    const std::filesystem::path& game_folder() const { return game_; }
    std::string game_version() const;  // version.dat, e.g. "800"
    const std::vector<Extension>& extensions() const { return all_; }     // every one found
    const std::vector<Extension>& load_order() const { return active_; }  // the active ones, in load order
    const LeftOutMap& left_out() const { return left_out_; }  // switched on, and yet not loaded by the game: not in load_order(), but for the open project
    const std::vector<BadFolder>& bad_folders() const { return bad_; }  // in the extensions folders, and yet no extension to the game
    const std::vector<std::string>& warnings() const { return warnings_; }
    std::size_t catalog_count() const;
    std::size_t tombstones() const { return tombstones_; }  // base files deleted by a later 0-byte entry

    const FileTable& files() const { return files_; }
    // any spelling; normalized here. Also by the path an extension's index may give a file of its own that lies at
    // another's or the base game's path (`second_`)
    const VirtualFile* find(std::string_view path) const;
    // whether there is an XML file to open by this path. `find` also answers where only patches are: the game without a project still has the ones
    // other mods bring for the project's own files
    bool opens(std::string_view path) const;
    std::vector<std::uint8_t> read(const FileRef& f) const;

    // the document the game sees at `path`: its base with every extension's patch applied in load order
    // `overlaps`: trace every op and report where extensions change the same parts (slower: a path per op)
    MergeResult merge_xml(std::string_view path, NonDiffMode mode = NonDiffMode::Append, bool overlaps = false) const;
    // The file to edit the open project from: its patch comes last, whatever the game's order, and nobody else's patch is on a file of
    // its own. In the game's order the changes of a mod that loads later would read as the project's, and saving would write them into it
    std::unique_ptr<pugi::xml_document> merge_for_edit(std::string_view path) const;
    // ... and as it is without the patches of some extensions
    std::unique_ptr<pugi::xml_document> merge_without(std::string_view path, const std::function<bool(const std::string& owner)>& left_out) const;

    // `extensions/<folder>/<rest>`: that extension's file at <rest>, a path of the base game or of another extension, by the
    // long name its index may give it (docs/formats/extensions.md, "Virtual paths")
    // An extension without a file for a language has its t/0001.xml read there (14ce190: the one or the other, never both): it is among the
    // patches of that t/0001-lNNN.xml, by its own path. Whether `f` is such a one
    bool is_project(const std::string& id) const { return projects_.contains(normalize_path(id)); }
    static bool any_language(const FileRef& f) { return f.path.starts_with("extensions/") && f.path.ends_with("/t/0001.xml"); }
    std::optional<FileRef> own_file(std::string_view path) const;
    // the document at such a path, with the patches other extensions have for it; throws Error when there is none
    MergeResult merge_own(std::string_view path, NonDiffMode mode = NonDiffMode::Append, bool overlaps = false) const;
    // The files at a path without a base that the game never opens: patches for nothing, and all that lies at
    // extensions/<other>/<a path of the game>. None of them are an extension's new files, whole XML or anything else, which it
    // opens by their long name, and patches for such a file: `named` says whether an index names the path (asked only where
    // that decides it)
    std::vector<FileRef> lost_patches(const VirtualFile& vf, const std::function<bool()>& named) const;

    // an extension's file for a merge; null when the game cannot load it: it skips this one file and merges the others
    // (X4.exe 9.00, 123b6e0). `why` then says what is wrong
    XmlDoc patch_document(const FileRef& p, std::string& why) const;

private:
    struct Layer {
        std::string owner;
        std::string dir;  // Extension::dir: its own files are extensions/<dir>/...
        std::vector<std::shared_ptr<const Catalog>> ext, subst;
        std::map<std::string, std::filesystem::path> loose, subst_loose;  // (only until the index is built)
        bool project = false;  // open in the editor: its loose files are the work and win over catalogs beside them
    };
    static Layer read_layer(const Extension& e, bool project, int version);
    static std::map<std::string, FileRef> own_files(const Layer& l);
    void build_index();
    bool lay_over(const GameFs& without);  // false: the two differ in more than the project

    std::filesystem::path game_;
    std::vector<std::shared_ptr<const Catalog>> base_;
    std::vector<Extension> all_, active_;
    std::vector<Layer> layers_;  // parallel to active_
    std::vector<std::string> warnings_;
    LeftOutMap left_out_;
    std::vector<BadFolder> bad_;
    FileTable files_;
    // extensions/<dir>/<path> -> that extension's own file at <path>, where <path> is the base's or below another
    // extension (XUP: extensions/xup_dlc_mini_01/extensions/ego_dlc_mini_01/assets/...). Models, textures and other
    // binary files only: whole XML files go by read_index_file. Not in files(): each is there once already
    std::map<std::string, VirtualFile> second_;
    MergeResult merge_over(const FileRef& base, const std::string& at, const std::vector<FileRef>& patches, NonDiffMode mode, bool overlaps) const;
    void add_second(const Layer& l, const FileRef& own);
    std::size_t tombstones_ = 0;
    std::set<std::string> projects_;  // ids from extension_folders (normalized)
};

// the game with the one open project (options.extension_folders) and without it, as the stores want both; no project:
// the same view twice
struct GameViews {
    std::shared_ptr<const GameFs> with, without;
    std::string project;  // its id
};
GameViews open_views(const GameFsOptions& options);

}  // namespace x4
