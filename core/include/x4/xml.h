#pragma once
// XML helpers shared by the patch engine, the diff generator and the tools
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include <pugixml.hpp>

namespace x4 {

using XmlDoc = std::unique_ptr<pugi::xml_document>;

// parses X4 XML (BOM or none, comments kept); throws Error naming `name`, line and column on malformed input
XmlDoc parse_xml(std::span<const std::uint8_t> bytes, std::string_view name);
XmlDoc parse_xml(std::string_view text, std::string_view name);
XmlDoc load_xml_file(const std::filesystem::path& path);
XmlDoc clone(const pugi::xml_document& doc);

// two-space indent, utf-8 declaration; the form X4 and its tools write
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

// 1-based line and column of a character offset in `text`
std::pair<std::size_t, std::size_t> line_col(std::string_view text, std::ptrdiff_t offset);

}  // namespace x4
