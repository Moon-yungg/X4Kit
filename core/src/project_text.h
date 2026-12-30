#pragma once
// Texts a project adds: on its own page of t/0001-lNNN.xml, so the game's texts and other mods' stay as they are.
// Shared by the entity store (names) and the mission store.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>

#include "x4/edited.h"
#include "x4/text.h"

namespace x4 {

// the merged document of a path, with the project or without it
using DocumentSource = std::function<std::shared_ptr<const pugi::xml_document>(const std::string& path, bool with_project)>;

// the merged document of a path, an empty one where the view has no such file (texts in a language the game lacks)
std::shared_ptr<const pugi::xml_document> document_or_empty(const DocumentSource& document, const std::string& path, bool with_project);

// the document of a path to edit: a copy of the game view's, made once per edit
pugi::xml_document& editable_document(EditedFiles& files, const DocumentSource& document, const std::string& path);

// A typed text as the game's files write it: line breaks as \n, control codes (colours) as \033, and parentheses and
// backslashes escaped, since unescaped parentheses are translator comments
std::string escape_text(std::string_view text);

// Writes `raw` (already escaped) in `lang` and, when English has no wording yet, in English; returns its "{page,id}".
// `current` a reference to one of the project's own texts: that text changes instead of a new one.
// `spoken`: a new text goes to the page of spoken ones.
// `game` (with the project): a new text then takes no number the project uses in any other language.
std::string write_project_text(EditedFiles& files, const DocumentSource& document, const std::string& project,
                               const std::string& current, const std::string& raw, int lang, const GameFs* game = nullptr, bool spoken = false);

// The same where something else names the text, too: `shared` gives the place a text of its own. That one keeps the old
// one's wording in the project's other languages; `current` stays as it is.
std::string change_project_text(EditedFiles& files, const DocumentSource& document, const GameFs& game, const std::string& project,
                                const std::string& current, const std::string& raw, int lang, bool shared);

// The page X4Kit writes the project's texts on, 0 when there is none yet: the one it made (named after the project, from
// 900000 on), else the first only the project has. So a page the author adds by hand does not hide the texts of the other.
std::uint32_t project_text_page(const DocumentSource& document, const std::string& project);

// Texts the game may speak stand on a page of their own with voice="yes": on such a page an object's name without a recording
// is silent, where the game would else say what kind of ship it is. Its number, whether it is there already or not
std::uint32_t project_voice_page(const DocumentSource& document, const std::string& project);

// Which texts the project names and how often: its XML files and patches, its Lua, and the notes of its menus and panels
// (read from the disk; what is made of them does not count again). `game`: with the project. `without`: sources to leave
// out, as paths of `game` ("md/x.xml", "extensions/my_mod/md/y.xml"), "menus", "panels" or "t" (texts that name texts).
// Comments name nothing.
using TextUses = std::map<TextKey, std::uint32_t>;
TextUses project_text_uses(const GameFs& game, const std::string& project, const std::set<std::string>& without = {});
// adds what a document names, for one that is not saved yet
void count_text_uses(const pugi::xml_node& root, TextUses& uses);

}  // namespace x4
