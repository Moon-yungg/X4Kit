#pragma once
// How parse_xml reads, for a reader that needs pugixml's own error (script_text.cpp): both must keep and drop the same
#include <pugixml.hpp>

namespace x4 {

constexpr unsigned kXmlFlags = pugi::parse_default | pugi::parse_declaration | pugi::parse_comments | pugi::parse_ws_pcdata_single |
                               pugi::parse_pi | pugi::parse_doctype;

// after reading with kXmlFlags: text that is only layout goes, and processing instructions below the root
void drop_layout(pugi::xml_document& doc);

}  // namespace x4
