#pragma once
// X4Kit as an MCP server (Model Context Protocol, JSON-RPC 2.0, one message a line): what the editor can do, for AI
// programs. The tools stand on the editor's own requests (backend.h), so both do the same thing in the same way.
// docs/MCP.md
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace x4host {

// a request of the backend or the window, as `x4_methods` lists them. mcp.test.ts holds the list against the code
struct McpMethod {
    const char* name;
    const char* params;  // as in docs/EDITOR.md
    const char* what;
    bool writes = false;  // changes the mod, a file or a setting
};
const std::vector<McpMethod>& mcp_methods();

// where the requests go: a backend of the server's own, or the open editor (editor_pipe.h)
class McpLink {
public:
    virtual ~McpLink() = default;
    virtual nlohmann::json call(const std::string& method, const nlohmann::json& params) = 0;  // throws what went wrong
    virtual bool in_editor() const = 0;
};

class McpServer {
public:
    // `connect`: "editor", "alone", or "" (the editor if it is open, else alone); throws when that cannot be
    explicit McpServer(std::function<std::unique_ptr<McpLink>(const std::string& to)> connect) : connect_(std::move(connect)) {}
    std::optional<nlohmann::json> handle(const nlohmann::json& message);  // nothing for a notification
    std::string handle_line(std::string_view line);                       // "" for a notification

private:
    nlohmann::json call_tool(const std::string& name, const nlohmann::json& args);
    McpLink& link();

    std::function<std::unique_ptr<McpLink>(const std::string&)> connect_;
    std::unique_ptr<McpLink> link_;
};

nlohmann::json mcp_tools();  // as tools/list gives them

// an entity's value as plain JSON: "text", {"text","display"} where the player reads something else, [{column: value}] for a
// list; and back, where numbers and booleans will do and null empties the field
nlohmann::json plain_value(const nlohmann::json& value);
nlohmann::json entity_value(const nlohmann::json& plain, int depth = 0);

}  // namespace x4host
