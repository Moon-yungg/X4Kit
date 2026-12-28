#pragma once
// Generates an X4 <diff> patch that turns one XML document into another: the authoring half of the patch engine.
// The editor lets a modder change the effective (merged) game file; this writes the minimal, robust patch for it.
// docs/formats/xml_diff.md, section "Generating patches"
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "x4/xml.h"

namespace x4 {

// lists whose order the game does not use: entries are looked up by id (wares, jobs, factions)
const std::vector<std::string>& default_unordered_lists();

struct DiffOptions {
    // attributes that identify an element among its same-named siblings, in order of preference; a selector uses the
    // first one that is unique there (`/wares/ware[@id='energycells']`), so other mods' insertions do not break it
    std::vector<std::string> key_attributes = default_key_attributes();
    // start a selector at the nearest keyed element that is unique in the whole document (`//ware[@id='x']/price`)
    bool short_selectors = false;
    // replace an element whole when patching it would need more ops than this (0: never; most compatible)
    std::size_t replace_threshold = 0;
    // the same for single elements, by their path (`/macros/macro/properties/models`): what is mostly another one had
    // better not name each old child, which another mod may have changed before
    std::vector<std::pair<std::string, std::size_t>> replace_over;
    // new entries of a list whose order the game ignores go in by plain append to the list (`<add sel="/wares">`)
    // instead of `pos="after"` a neighbour, and moved entries are not re-inserted. The self-check then compares those
    // entries in any order (and in any order to their parent's other children); everything else stays ordered.
    bool append_new = false;
    // with append_new: new entries put before every other entry of an unordered list go in with pos="prepend"
    // (libraries/icons.xml, where the first entry of a name counts)
    bool front_first = false;
    // elements without a key that changed only in values stay the same element: where a run of them stands between equal
    // neighbours on both sides, with the same shape, they pair by position and only their attributes are patched. For
    // scripts (md, aiscripts): one number inside the third of five <do_if> is one op, not the block removed and re-added.
    bool pair_in_place = false;
    // such lists as `/parent/path/child`: element names from the root, no predicates (`/wares/ware`; /wares also
    // holds a <production> element, which keeps its place)
    std::vector<std::string> unordered_lists = default_unordered_lists();
};

struct DiffResult {
    XmlDoc diff;  // <diff> root; no ops when the documents are equal
    std::size_t ops = 0;
    // location steps by position (`set_value[3]`) in all selectors, and ops with at least one: the steps another
    // mod's insertion can shift (scripts/re/diff/README.md measures them over the DLCs)
    std::size_t positional_steps = 0, positional_ops = 0;
    // `neighbour/following-sibling::name[1]` steps: positions counted from a stable neighbour, not the list start
    std::size_t relative_steps = 0;
};

// positional steps (`name[3]`) in an XPath selector, not counting predicates in string literals or nested ones;
// sibling-axis steps (`following-sibling::x[1]`) are added to `relative` instead
std::size_t count_positional_steps(std::string_view xpath, std::size_t* relative = nullptr);

// Throws Error when the root elements differ (ship the whole file instead) or, as a guard against bugs, when the
// generated patch does not reproduce `modified` from `original` with the patch engine.
DiffResult make_diff(const pugi::xml_document& original, const pugi::xml_document& modified,
                     const DiffOptions& options = {});

}  // namespace x4
