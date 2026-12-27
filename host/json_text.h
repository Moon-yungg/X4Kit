#pragma once
// JSON on its way out of the program (page, pipe, MCP client, settings.json). Names come from files of other people, whose
// bytes need not be UTF-8 (a content.xml saved as ANSI); plain dump() throws on them
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "x4/message.h"

namespace x4host {

inline std::string dump_json(const nlohmann::json& j, int indent = -1) { return j.dump(indent, ' ', false, nlohmann::json::error_handler_t::replace); }

// what went wrong as the page says it: the sentence with its values, and what it is about (a field's key, a name) when known
inline nlohmann::json error_json(const x4::MessageError& e) {
    nlohmann::json out = {{"text", e.message.text}, {"args", e.message.args}};
    if (!e.about.empty()) out["about"] = e.about;
    return out;
}
inline nlohmann::json message_json(const x4::Message& m) { return {{"text", m.text}, {"args", m.args}}; }
inline nlohmann::json messages_json(const std::vector<x4::Message>& list) {
    nlohmann::json out = nlohmann::json::array();
    for (auto& m : list) out.push_back(message_json(m));
    return out;
}

}  // namespace x4host
