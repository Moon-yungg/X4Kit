#pragma once
// Texts a project adds: on its own page of t/0001-lNNN.xml, so the game's texts and other mods' stay as they are.
// Shared by the entity store (names) and the mission store.
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "x4/entity.h"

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
std::string write_project_text(EditedFiles& files, const DocumentSource& document, const std::string& project,
                               const std::string& current, const std::string& raw, int lang);

}  // namespace x4
