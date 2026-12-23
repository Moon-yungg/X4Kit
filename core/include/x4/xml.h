#pragma once
// XML helpers shared by the patch engine, the diff generator and the tools
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

namespace x4 {

using XmlDoc = std::unique_ptr<pugi::xml_document>;

// Elements deeper than this are refused: what walks a document calls itself per level, and a file made to be nested a
// thousand times would end the program. The game's own files and the mods seen go to 40.
constexpr std::size_t kMaxXmlDepth = 256;

// parses X4 XML (BOM or none, comments kept); throws Error naming `name`, line and column on malformed input
XmlDoc parse_xml(std::span<const std::uint8_t> bytes, std::string_view name);
XmlDoc parse_xml(std::string_view text, std::string_view name);
XmlDoc load_xml_file(const std::filesystem::path& path);
XmlDoc clone(const pugi::xml_document& doc);

// Text of nothing but spaces is dropped when XML is read again (a tag list emptied to " "): such text below `n` becomes
// CDATA, which is kept. Text beside child elements stays, it says nothing
void keep_spaces(pugi::xml_node n);
// two-space indent, utf-8 declaration; the form X4 and its tools write. Text of spaces only as keep_spaces has it
std::string to_string(const pugi::xml_document& doc);
std::string to_string(const pugi::xml_node& node);
void save_xml(const pugi::xml_document& doc, const std::filesystem::path& path);

// semantic equality as the game reads it: element names, attribute sets (order ignored), text, element order;
// comments, processing instructions and whitespace-only text are ignored. `where` gets the first difference.
bool xml_equal(const pugi::xml_node& a, const pugi::xml_node& b, std::string* where = nullptr);

// the element's own significant text: its pcdata/cdata children joined, or empty when it also has element children
// (text in a container carries no data in X4); `text_nodes` counts the text children either way
std::string direct_text(const pugi::xml_node& n, int* text_nodes = nullptr);

// xmlns / xmlns:* declarations: not attributes to XPath (a patch cannot select them) and not game data
inline bool is_namespace_decl(const pugi::xml_attribute& a) {
    std::string_view n = a.name();
    return n == "xmlns" || n.starts_with("xmlns:");
}

// attributes that identify an element among its same-named siblings, in order of preference
const std::vector<std::string>& default_key_attributes();

// an XPath string literal for v ('v' or "v"); empty when v holds both quote kinds
std::string xpath_quote(std::string_view v);

// one location step that identifies n among its siblings: `ware[@id='x']` (first key attribute unique there), else
// the name alone when single, else `name[k]`
std::string path_step(const pugi::xml_node& n, const std::vector<std::string>& keys = default_key_attributes());

// a step that names n without a position where its attributes allow it, as X4 modders write MD/AI selectors: a key
// attribute as path_step, else the name alone when single, else the first attribute, then pair of attributes, whose
// values are unique among the same-named siblings (`do_elseif[@value='$Page == 3']`, `model[@type='props']`,
// `set_value[@name='$x'][@exact='1']`), else `name[k]`. Values that are long, multi-line or hold both quote kinds are
// not used: such a selector would be unreadable or would not survive the trip through an attribute. When n itself
// has nothing unique, a direct neighbour that has names it: `prev/following-sibling::name[1]` (or `preceding-`).
// The result may hold a '/' (two location steps); it is still one piece of a path.
std::string anchor_step(const pugi::xml_node& n, const std::vector<std::string>& keys = default_key_attributes());

// absolute XPath of an element from such steps (`/wares/ware[@id='x']/price`); the root step has no predicate
std::string node_path(const pugi::xml_node& n, const std::vector<std::string>& keys = default_key_attributes());

// 1-based line and column of a character offset in `text`
std::pair<std::size_t, std::size_t> line_col(std::string_view text, std::ptrdiff_t offset);

}  // namespace x4
