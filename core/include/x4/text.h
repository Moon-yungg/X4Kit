#pragma once
// Language texts: t/0001-lNNN.xml as the game sees it (merged), lookup {page,id} -> text, and the resolver that turns
// a raw text or a game-data value like name="{20101,10101}" into what the player reads. docs/formats/text.md
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <pugixml.hpp>

#include "x4/xml.h"

namespace x4 {

class GameFs;

constexpr int kEnglish = 44;  // the fallback language: the source language of the texts (docs/formats/text.md)

struct TextKey {
    std::uint32_t page = 0;
    std::uint32_t id = 0;
    auto operator<=>(const TextKey&) const = default;
};

class TextDb {
public:
    // the merged t/0001-lNNN.xml (base, DLC/mod diff patches, whole files appended); throws Error when the game
    // has no file for `lang`
    static TextDb load(const GameFs& fs, int lang);
    static std::string path_for(int lang);  // "t/0001-l049.xml"
    // the language ids the game has text files for (t/0001-lNNN.xml), ascending
    static std::vector<int> languages(const GameFs& fs);

    // every <page>/<t> of a <language> document; a later page or t with the same ids replaces the earlier text
    // (pages appended by extensions land after the base's). Ids outside 0..2^32-1 are skipped and counted.
    void add(const pugi::xml_document& doc);

    const std::string* raw(TextKey k) const;
    bool voiced(std::uint32_t page) const { return voiced_.contains(page); }  // <page voice="yes">: spoken lines
    int language() const { return language_; }  // <language id>, 0 when unknown
    std::size_t size() const { return texts_.size(); }
    std::size_t skipped() const { return skipped_; }
    std::size_t merge_errors() const { return merge_errors_; }  // patch ops that failed while loading (load())
    const std::map<TextKey, std::string>& texts() const { return texts_; }

private:
    std::map<TextKey, std::string> texts_;
    std::set<std::uint32_t> voiced_;
    int language_ = 0;
    std::size_t skipped_ = 0;
    std::size_t merge_errors_ = 0;
};

struct ResolveOptions {
    const TextDb* fallback = nullptr;      // asked when the primary has no text (English by convention)
    int max_depth = 16;                    // nested references deeper than this stay as written
    std::size_t max_length = 1u << 20;     // the result is cut here (a reference bomb cannot blow up memory)
    bool strip_comments = true;            // drop unescaped (...) as the game does
    bool decode_escapes = true;            // \n \( \) \NNN \- ... to the characters they stand for
    bool gender_forms = true;              // "[mp:Herold|fp:Heroldin]" to one of them; false: as written, for editing
    bool female = false;                   // which one: for a woman (player, speaker ... alike) or a man
};

// what the game shows for a missing text: "=ReadText<page>-<id>=" (the format string in X4.exe; research)
std::string missing_text(TextKey k);
// what a mod's text file brings by itself, a patch or a whole file: <language> with its pages
XmlDoc texts_alone(const pugi::xml_document& file);

// whether a text has forms by gender ("[mp:Herold|fp:Heroldin]")
bool has_gender_forms(std::string_view raw);

// parses "{page,id}" (spaces allowed after the comma); nullopt for anything else
std::optional<TextKey> parse_text_ref(std::string_view s);

// resolves one raw text: references {page,id} and {,id} (same page as `context_page`) recursively, comments,
// escapes; {1} and other non-references stay. A missing reference becomes missing_text().
std::string resolve_text(const TextDb& db, std::string_view raw, std::uint32_t context_page = 0,
                         const ResolveOptions& opt = {});

// the resolved text of {page,id}: from db, else opt.fallback, else missing_text()
std::string text(const TextDb& db, TextKey k, const ResolveOptions& opt = {});

// A resolved text without the game's markup, as names are read: ESC "#AARRGGBB#" (colour), ESC "[icon]", ESC and one letter.
std::string plain_text(std::string_view resolved);

// UTF-8 as searches compare it: lower case in Latin and Cyrillic, every Turkish i as one, no soft hyphens (folded.ts does the same in the page)
std::string folded(std::string_view utf8);

}  // namespace x4
