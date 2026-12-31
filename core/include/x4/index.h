#pragma once
// The game's name -> file index (index/macros.xml, index/components.xml, merged) and the macro reader built on it.
// Matching rules and their evidence: docs/formats/index.md
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

#include "x4/text.h"
#include "x4/xml.h"

namespace x4 {

class GameFs;

enum class IndexKind { Macros, Components };

const char* to_string(IndexKind k);       // "macros" / "components"
std::string index_path(IndexKind k);      // "index/macros.xml"

struct IndexEntry {
    std::string name;    // as written (may hold '*': a pattern)
    std::string value;   // as written ("assets\units\...\ship_x_macro")
    std::string path;    // normalize_path(value) + ".xml" unless it ends in .xml; still holds the value's '*'
    std::string owner;   // extension that added or last changed the entry; empty for the base game
    std::size_t order = 0;    // position in the merged index
    bool wildcard = false;    // name holds '*'
    bool exists = false;      // path is a file in the VFS; for a value with '*': some file matches it
};

// a name as the game would look it up: which entry, and the file it points to
struct IndexMatch {
    const IndexEntry* entry = nullptr;
    std::string path;     // entry->path with the value's '*' replaced by what the name's '*' matched
    bool exists = false;  // per the file check (false when none is set)
};

struct IndexDuplicate {
    std::string key;                    // the lower-cased name
    std::vector<const IndexEntry*> entries;  // in index order; the last is the one lookups use
    bool same_path = false;             // every entry points to the same file (normalized)
};

struct IndexReport {
    std::vector<const IndexEntry*> dangling;    // the file does not exist
    std::vector<IndexDuplicate> duplicates;     // names given more than once (case-insensitive)
    std::size_t entries = 0, wildcards = 0, skipped = 0;
};

class IndexTable {
public:
    // every <entry name value> of an <index> document, appended after what is there; entries without a name or
    // value are skipped and counted. `owner` is recorded on each.
    void add(const pugi::xml_node& index_root, std::string_view owner);
    void add(std::string_view name, std::string_view value, std::string_view owner);  // one entry (skips empties)

    // as X4.exe does it (docs/formats/index.md): names compare case-insensitively; an exact name wins over every
    // pattern; a pattern is a beginning and a '*' at the end, the longest one wins; of entries with the same name the
    // last one wins. nullopt when nothing matches.
    std::optional<IndexMatch> resolve(std::string_view name) const;

    const std::vector<IndexEntry>& entries() const { return entries_; }
    std::size_t skipped() const { return skipped_; }
    // whether an entry leads to this file (normalized): a mod keeps its macros in the folder it likes, not only in ".../macros/"
    bool leads_to(std::string_view path) const { return paths_.contains(path); }
    // names (exact entries only) containing `text`, case-insensitive, in index order; the last of duplicates
    std::vector<const IndexEntry*> find(std::string_view text) const;
    IndexReport report() const;

    // whether a virtual path is a file (`any_match`: whether any file matches a path holding '*'); resolve asks it,
    // and each entry's `exists` is set from it, now and for entries added later
    void set_file_check(std::function<bool(std::string_view)> exists,
                        std::function<bool(std::string_view)> any_match = {});

private:
    void check(IndexEntry& e) const;

    std::vector<IndexEntry> entries_;
    std::map<std::string, std::vector<std::size_t>> by_key_;  // lower-cased name -> entries, index order
    std::vector<std::size_t> patterns_;
    std::set<std::string, std::less<>> paths_;
    std::size_t skipped_ = 0;
    std::function<bool(std::string_view)> exists_, any_match_;
};

class AssetIndex {
public:
    // the merged index files of fs, step by step as GameFs::merge_xml merges them (so each entry knows which
    // extension added it); files are checked against fs. Throws Error when the base index is missing or malformed.
    // The file check keeps a reference to fs: keep fs alive while the index resolves names.
    static AssetIndex load(const GameFs& fs);

    IndexTable macros, components;
    std::size_t merge_errors = 0;  // diff ops in index patches that failed
    IndexTable& table(IndexKind k) { return k == IndexKind::Macros ? macros : components; }
    const IndexTable& table(IndexKind k) const { return k == IndexKind::Macros ? macros : components; }
};

// where an index path is read from: the VFS file at `path` (merged with its patches); else, for
// `extensions/<id>/<rest>`, extension <id>'s own whole file at the base path <rest>, which the VFS lists only as a
// patch of the base file (the DLCs ship cluster_sm3_background_macro so; docs/formats/index.md)
bool index_file_exists(const GameFs& fs, std::string_view path);

// whether a file is neither the game's nor a DLC's. Egosoft keeps to its folders and names ("/units/", "/macros/ship_...", "bridge_...");
// a mod need not, so what is told by them is looked at more closely in a mod's files
bool of_a_mod(const GameFs& fs, std::string_view path);
// that file's document; throws Error when there is none. `origin` gets where it came from ("ego_dlc_split/ext_01.cat")
XmlDoc read_index_file(const GameFs& fs, std::string_view path, std::string* origin = nullptr);

// '*' matches any run of characters (also none), everything else itself, ASCII case folded; linear in practice
// (no backtracking blow-up). `star` gets what the first '*' matched.
bool index_glob(std::string_view pattern, std::string_view name, std::string* star = nullptr);

struct MacroConnection {
    std::string ref;         // <connection ref="con_cockpit_01">
    std::string macro;       // its <macro ref="cockpit_gen_virtual_01_macro">, empty when none
    std::string connection;  // that macro's connection="ship"
};

struct MacroInfo {
    std::string name;
    std::string cls;            // class="ship_m"
    std::string component;      // <component ref="ship_bor_m_corvette_01">
    std::string ident_name;     // <properties><identification name="{20101,51001}"> as written
    std::string ident_basename;
    std::string ident_description;
    std::vector<MacroConnection> connections;  // <connections><connection>, in file order
};

// the <macro> named `name` (case-insensitive) under the root of a macro file (<macros>, or a lone <macro> root);
// nullopt when the document has none
std::optional<MacroInfo> read_macro(const pugi::xml_document& doc, std::string_view name);
MacroInfo read_macro(const pugi::xml_node& macro);

// the <component name> element in a component file (<components>), case-insensitive; null node when absent
pugi::xml_node find_component(const pugi::xml_document& doc, std::string_view name);

// the macro as the game sees it: index lookup, merged macro file (with patches), read. `error` says why on nullopt.
struct ResolvedMacro {
    IndexMatch match;
    std::string origin;  // where the macro file was read: "01.cat", "ego_dlc_split/ext_01.cat"
    // the file the entry names lacks the macro; it was found in another file a pattern names (match.path is that
    // file, match.entry still the entry the name matched); research, docs/formats/index.md
    bool colocated = false;
    MacroInfo info;
    std::optional<IndexMatch> component;  // where info.component's file is, when the component index knows it
};
std::optional<ResolvedMacro> find_macro(const GameFs& fs, const AssetIndex& index, std::string_view name,
                                        std::string* error = nullptr);

// how many muzzles a gun has: the connections of its component tagged `laser`, a missile launcher's or turret's `rocket`,
// a bomb launcher's `bomb`; nullopt when its files cannot be read. The game lets at most that many barrels fire, but always
// one (docs/formats/flight.md)
std::optional<int> count_muzzles(const GameFs& fs, const AssetIndex& index, std::string_view macro);

// the readable name of a macro: identification name, else basename, resolved; empty when it has neither
std::string macro_display_name(const MacroInfo& m, const TextDb& db, const ResolveOptions& opt = {});

}  // namespace x4
