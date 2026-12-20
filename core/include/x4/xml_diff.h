#pragma once
// Generates an X4 <diff> patch that turns one XML document into another: the authoring half of the patch engine.
// The editor lets a modder change the effective (merged) game file; this writes the minimal, robust patch for it.
// docs/formats/xml_diff.md, section "Generating patches"
#include <cstddef>
#include <string>
#include <vector>

#include "x4/xml.h"

namespace x4 {

struct DiffOptions {
    // attributes that identify an element among its same-named siblings, in order of preference; a selector uses the
    // first one that is unique there (`/wares/ware[@id='energycells']`), so other mods' insertions do not break it
    std::vector<std::string> key_attributes = {"id",    "name",  "macro", "ware",     "ref",       "method",
                                               "race",  "faction", "class", "group",  "language",  "tag",
                                               "connection", "component", "sector", "cluster", "zone"};
    // start a selector at the nearest keyed element that is unique in the whole document (`//ware[@id='x']/price`)
    bool short_selectors = false;
    // replace an element whole when patching it would need more ops than this (0: never; most compatible)
    std::size_t replace_threshold = 0;
};

struct DiffResult {
    XmlDoc diff;  // <diff> root; no ops when the documents are equal
    std::size_t ops = 0;
};

// Throws Error when the root elements differ (ship the whole file instead) or, as a guard against bugs, when the
// generated patch does not reproduce `modified` from `original` with the patch engine.
DiffResult make_diff(const pugi::xml_document& original, const pugi::xml_document& modified,
                     const DiffOptions& options = {});

}  // namespace x4
