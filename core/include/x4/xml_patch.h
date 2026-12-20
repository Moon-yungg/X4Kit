#pragma once
// X4's XML diff patches: RFC 5261 add / replace / remove with XPath selectors, plus the game's own `if` and `silent`.
// docs/formats/xml_diff.md
#include <cstddef>
#include <string>
#include <vector>

#include <pugixml.hpp>

namespace x4 {

enum class OpKind { Add, Replace, Remove, Unknown };
enum class OpStatus {
    Applied,
    SkippedByIf,  // the op's `if` XPath was false: not an error, the patch asked for it
    NotFound,     // `sel` matched nothing (an error unless silent)
    Ambiguous,    // `sel` matched more than one node (RFC 5261 requires exactly one)
    Invalid,      // malformed op, bad XPath, or an op that does not fit the selected node
};

struct OpResult {
    std::size_t index = 0;  // position among the <diff>'s ops, 0-based
    OpKind kind = OpKind::Unknown;
    std::string sel;
    OpStatus status = OpStatus::Invalid;
    bool silent = false;
    std::string message;
    std::ptrdiff_t offset = -1;  // character offset of the op in the diff source (pugixml offset_debug)
};

struct PatchReport {
    std::vector<OpResult> ops;
    std::size_t count(OpStatus s) const;
    std::size_t errors() const;  // what the game would log: everything but Applied, SkippedByIf and silent NotFound
};

const char* to_string(OpKind k);
const char* to_string(OpStatus s);

// true when the document's root is <diff> (a patch, not a whole file)
bool is_diff_document(const pugi::xml_document& doc);

// applies the ops of `diff_root` (a <diff> element) to `target` in document order; never throws for a bad op, the
// report says what happened to each
PatchReport apply_diff(pugi::xml_document& target, const pugi::xml_node& diff_root);

}  // namespace x4
