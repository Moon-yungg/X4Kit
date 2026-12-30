#pragma once
// What an edit gives and how it gets into the project: documents by path, written as patches against the game.
// Apart from entity.h, which most of its users do not need
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "x4/files.h"
#include "x4/message.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"

namespace x4 {

class GameFs;
class EntityStore;

// edited documents of one or more changes, by virtual path; each becomes the project's patch for that path. A file of
// the project's own ("extensions/<id>/...", a duplicated ship's macro) is written whole; a null document deletes it
using EditedFiles = std::map<std::string, XmlDoc>;

// Writes each edited document as the project's patch against the game without it. Every patch is made before the first
// is written, so a failure leaves the project as it was; a patch without operations is removed from the project.
struct WrittenPatch {
    std::string path;
    std::size_t ops = 0;  // 0: nothing differs from the game any more
};
DiffOptions project_diff_options(std::string_view path);  // how the patch of this file is made
// The patch the project gets for one game file: the mod's patch there as it is, with only the operations of this edit
// added (a replace of a value the mod set already takes the new value in place); the whole difference to the game
// when there is none yet. Over a patch that is there it never writes the whole difference: when the additions would
// not give `edited` (operations that miss in this game may still miss), it throws Error and nothing is written.
// Empty `text`: nothing differs from the game any more. A mod's patches stay the author's: comments, order, `if`;
// a patch X4Kit wrote itself (byte for byte what it would write now) is written anew as a whole. A whole file of the
// mod's (<index> instead of <diff>), which the game appends, becomes the patch that says the same, the author's text in it as it was.
// Texts of a mod that has them in one t/0001.xml go there: a file for one language beside it would hide it (GameFs::any_language)
struct ProjectPatch {
    std::string text;
    std::size_t ops = 0;   // of the whole patch
    std::size_t added = 0; // by this edit
    bool whole = false;
    std::string fresh;               // the operations this edit writes, as they stand in `text`
    std::vector<std::string> taken;  // operations of the mod's patch that this edit takes out or rewrites, as written
    std::string file;                // where it belongs in the project
};
// the bytes of one operation of a patch parsed from `text` (offsets from that parse): from its '<' to the end of its
// element, with the rest of its line when `whole_line` and the line held nothing else; nullopt when they do not match
std::optional<std::pair<std::size_t, std::size_t>> patch_op_span(std::string_view text, pugi::xml_node op, bool whole_line);
ProjectPatch project_patch(const GameFs& base, const std::filesystem::path& project, const std::string& path,
                           const pugi::xml_document& edited);

// `more`: other files of the same edit (a model, its note), already written beside their places: they take effect together
std::vector<WrittenPatch> write_project_files(const GameFs& base, const std::filesystem::path& project, const EditedFiles& files,
                                              FileSet* more = nullptr);

// one change the project makes, in words the page can print
struct ProjectChange {
    std::string kind, id, name;     // the entity; empty kind: a file no kind describes
    std::string path;               // the patched file
    std::string field, label;       // the field's key and label; empty: the whole entity or an unknown place
    std::string action;             // "changed", "added", "removed"; "missing": it patches a file the game lacks;
                                    // "broken": it is no XML (`after` says where)
    std::string before, after;      // readable values for a changed field (a choice or yes/no: a catalog key)
    std::string target;             // the node, for the advanced view
    std::string where;              // of a mission: which step
};

}  // namespace x4
