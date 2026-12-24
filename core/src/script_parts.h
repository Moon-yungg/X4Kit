#pragma once
// Shared by script_text.cpp, script.cpp and script_edit.cpp
#include <string>
#include <string_view>
#include <vector>

#include "x4/script.h"
#include "x4/xml.h"

namespace x4::script {

// what an attribute names: the literals of its expression, and ids in quotes where the attribute says what they are
std::vector<ScriptLiteral> literals_of(std::string_view element, std::string_view attribute, std::string_view value);
bool names_cues(std::string_view attribute);  // attributes that hold a cue's name

// offsets of a text as lines and columns
struct Lines {
    explicit Lines(std::string_view text);
    ScriptPosition at(std::size_t offset) const;
    std::uint32_t units(std::size_t from, std::size_t to) const;  // UTF-16
    std::string_view text;
    std::vector<std::size_t> starts;

private:
    mutable std::size_t last_line_ = static_cast<std::size_t>(-1), last_offset_ = 0;
    mutable std::uint32_t last_units_ = 0;
};

// AI scripts and saved games (script_saves.cpp)
bool is_blocking(std::string_view action);  // it takes time: the script waits until it is done
// after `added` came into a script that was `saved` before: its version goes up, and what is new says since when
void keep_saves(pugi::xml_node added, const pugi::xml_document& saved);
std::vector<ScriptProblem> save_warnings(const pugi::xml_document& before, const pugi::xml_document& after, std::string_view text);

inline bool is_ai_root(const pugi::xml_node& root) { return std::string_view(root.name()) == "aiscript"; }

// the text as a document whose nodes know their offsets in it; null: `problem` says where it breaks
XmlDoc parse(std::string_view text, ScriptProblem& problem);

// ScriptNode::at -> the element; none: it is not there
pugi::xml_node element_at(const pugi::xml_document& doc, std::string_view at);

}  // namespace x4::script
