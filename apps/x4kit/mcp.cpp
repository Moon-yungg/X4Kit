// x4kit-cli mcp: X4Kit for AI programs over stdin and stdout (host/mcp.h). docs/MCP.md
#include <condition_variable>
#include <iostream>
#include <mutex>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <objbase.h>
#endif

#include "backend.h"
#include "commands.h"
#include "editor_pipe.h"
#include "mcp.h"
#include "settings.h"
#include "x4/error.h"

namespace {

using nlohmann::json;

// a backend of its own: the editor's data side without its window
class OwnLink final : public x4host::McpLink {
public:
    explicit OwnLink(const x4::GameFsOptions& options) : backend_([](std::string) {}, options) { backend_.start(); }
    bool in_editor() const override { return false; }
    json call(const std::string& method, const json& params) override {
        std::mutex mutex;
        std::condition_variable come;
        std::optional<json> reply;
        backend_.submit({{"method", method}, {"params", params}}, [&](json r) {
            std::lock_guard lock(mutex);
            reply = std::move(r);
            come.notify_all();
        });
        std::unique_lock lock(mutex);
        come.wait(lock, [&] { return reply.has_value(); });
        if (reply->contains("message")) throw x4::Error(reply->at("message").get<std::string>());
        return reply->value("result", json());
    }

private:
    x4host::Backend backend_;
};

}  // namespace

int cmd_mcp(const CommandLine& a, const x4::GameFsOptions& options) {
#ifdef _WIN32
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
    if (a.has("data")) x4host::set_data_folder(x4::utf8_path(a.get("data")));
    x4host::keep_settings();
    if (a.has("tools")) {
        for (auto& t : x4host::mcp_tools()) std::cout << t.at("name").get<std::string>() << "\t" << t.at("description").get<std::string>() << "\n";
        return 0;
    }
    // stdout belongs to the protocol: a line of UTF-8 per message, "\n" alone at its end
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    const bool own_project = !options.extension_folders.empty();  // --project: this mod, not the one in the window
    x4host::McpServer server([&](const std::string& to) -> std::unique_ptr<x4host::McpLink> {
        if (to != "alone" && !(to.empty() && (own_project || a.has("alone")))) {
            if (auto link = x4host::open_editor_link()) return link;
            if (to == "editor") throw x4::Error("X4Kit is not open.");
        }
        return std::make_unique<OwnLink>(options);
    });
    for (std::string line; std::getline(std::cin, line);) {
        if (line.find_first_not_of(" \t\r") == line.npos) continue;
        if (const auto reply = server.handle_line(line); !reply.empty()) std::cout << reply << "\n" << std::flush;
    }
    return 0;
}
