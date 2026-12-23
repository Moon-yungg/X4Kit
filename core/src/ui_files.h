#pragma once
// What the files made for a mod's interface have in common (ui_menu.cpp, ui_panel.cpp): names, Lua literals, the mark
// that tells a made file from a changed one, ui.xml, and the words of a note as texts of the mod
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>

#include "project_text.h"

namespace x4 {

bool word(std::string_view s, bool upper);
bool simple_id(std::string_view s);
std::string name_part(std::string_view s);
std::string number(double v);
std::string read_file(const std::filesystem::path& p);
std::string md5_of(std::string_view s);
std::string marked(const std::string& body, std::string_view open, std::string_view close);
bool untouched(const std::string& file);
std::string lua_quoted(std::string_view s);
std::string lua_text(const std::string& raw);
std::string addon_file(const std::filesystem::path& project, std::string_view mod, std::string_view file, bool with);
void drop_texts(EditedFiles& files, const DocumentSource& documents, const std::filesystem::path& project, const std::set<std::string>& gone);

// Plain words of `now` become texts of the mod; one that had its place in `before` (null: a new note) keeps it, so
// translations stay. `each(note, f)` calls f(place, text&) for every text
template <class Note, class Each>
EditedFiles words_to_texts(const EntityStore& store, Note& now, const Note* before, int lang, Each each) {
    std::map<std::string, std::string> had;
    std::set<std::string> used;
    if (before) each(*before, [&](const std::string& at, const std::string& s) { if (parse_text_ref(s)) had.emplace(at, s); });
    each(now, [&](const std::string&, const std::string& s) { if (parse_text_ref(s)) used.insert(s); });
    EditedFiles texts;
    const DocumentSource documents = [&](const std::string& path, bool with) { return store.document(path, with); };
    each(now, [&](const std::string& at, std::string& s) {
        if (s.empty() || parse_text_ref(s)) return;
        const auto it = had.find(at);
        const std::string ref = it != had.end() && !used.contains(it->second) ? it->second : std::string();
        s = !ref.empty() && store.readable(ref, lang, true) == s ? ref : write_project_text(texts, documents, store.project(), ref, escape_text(s), lang);
        used.insert(s);
    });
    return texts;
}

}  // namespace x4
