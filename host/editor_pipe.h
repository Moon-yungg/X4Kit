#pragma once
// The open editor's door for x4kit-cli's MCP server: a named pipe only this Windows user can open (Linux: a socket,
// linux/editor_socket.cpp), one JSON object a line.
//   client -> editor: {"id":n,"method":"...","params":{...}}     editor -> client: {"id":n,"result":...} | {"id":n,"message":"..."}
// An AI program thus works in the mod the user sees, and the page follows (the game is read again after each change).
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "mcp.h"

namespace x4host {

class EditorPipe {
public:
    // `ask` answers through its callback, from any thread, at most once; it is not called any more after the destructor
    using Ask = std::function<void(const std::string& method, const nlohmann::json& params, std::function<void(nlohmann::json)> reply)>;
    explicit EditorPipe(Ask ask);
    ~EditorPipe();

private:
    void listen();
    void serve(void* pipe);
    Ask ask_;
    void* stop_ = nullptr;
    std::thread listener_;
};

std::unique_ptr<McpLink> open_editor_link();  // null: no editor of this user (and data folder) is open

}  // namespace x4host
