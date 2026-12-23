// x4kit-host: the editor's native side on Linux, behind the window of linux/main.cjs (docs/EDITOR.md, "Linux"). It has no
// window of its own: the page's messages come in on stdin, one JSON object a line, as WebView2 hands them to HostWindow
// on Windows. What belongs to the window (dialogs, icons, the camera, updates) main.cjs answers itself.
// Out on stdout, each after a line that gives its length:
//   J <bytes>\n<JSON>             a message for the page, or {"type":"host",...} for the window:
//                                 "film" {number, path}, "screenshot" {token}
//   B <number> <bytes>\n<bytes>   bytes the page fetches once from https://films.x4kit.local/bytes/<number>
// In beside the page's messages: {"type":"hostReply","token":n,"result":...|"message":"..."}
//   --game, --project, --data, --test-bench, --automation: as X4Kit.exe has them (host/main.cpp)
#include <algorithm>
#include <cstdio>
#include <deque>
#include <format>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

#include "backend.h"
#include "editor_pipe.h"
#include "gametest.h"
#include "json_text.h"
#include "settings.h"
#include "x4/catalog.h"

namespace {

using nlohmann::json;

class Out {
public:
    // (whatever prints to stdout by mistake must not get between the messages)
    Out() : fd_(fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3)) { dup2(STDERR_FILENO, STDOUT_FILENO); }
    void message(const std::string& text) { send(std::format("J {}\n", text.size()), text.data(), text.size()); }
    void bytes(std::uint64_t number, const std::vector<std::uint8_t>& b) { send(std::format("B {} {}\n", number, b.size()), reinterpret_cast<const char*>(b.data()), b.size()); }

private:
    void send(const std::string& head, const char* data, std::size_t size) {
        std::lock_guard lock(mutex_);
        put(head.data(), head.size());
        put(data, size);
    }
    void put(const char* data, std::size_t size) {
        while (size) {
            const auto n = write(fd_, data, size);
            if (n > 0) data += n, size -= static_cast<std::size_t>(n);
            else if (errno != EINTR) return;  // (the window is gone: stdin ends as well)
        }
    }
    std::mutex mutex_;
    int fd_;
};

class Host {
public:
    explicit Host(x4::GameFsOptions options) : backend_(std::make_unique<x4host::Backend>([this](std::string msg) { out_.message(msg); }, std::move(options))) {
        backend_->show_film = [this](const std::filesystem::path& file) {
            std::lock_guard lock(mutex_);
            const auto at = static_cast<std::size_t>(std::find(films_.begin(), films_.end(), file) - films_.begin());
            if (at == films_.size()) {
                films_.push_back(file);
                out_.message(x4host::dump_json({{"type", "host"}, {"name", "film"}, {"number", at}, {"path", file.string()}}));
            }
            return std::format("https://{}/{}.mkv", x4host::kFilmHost, at);
        };
        backend_->lend = [this](std::vector<std::uint8_t> bytes) {
            const auto number = ++last_lent_;
            out_.bytes(number, bytes);  // (before the answer that names them)
            return std::format("https://{}/bytes/{}", x4host::kFilmHost, number);
        };
        backend_->start();
        pipe_ = std::make_unique<x4host::EditorPipe>([this](const std::string& method, const json& params, std::function<void(json)> reply) { ask(method, params, std::move(reply)); });
    }
    ~Host() {
        pipe_.reset();
        backend_.reset();
    }

    void on_message(const std::string& text) {
        auto msg = json::parse(text, nullptr, false);
        if (!msg.is_object()) return;
        const auto type = msg.value("type", std::string());
        if (type == "request") backend_->submit(msg);
        else if (type == "mcpReply" || type == "hostReply") {
            std::function<void(json)> reply;
            {
                std::lock_guard lock(mutex_);
                if (auto asked = asked_.extract(msg.value("token", std::uint64_t{0}))) reply = std::move(asked.mapped());
            }
            msg.erase("token");
            if (reply) reply(std::move(msg));
        }
    }

private:
    // a request of an AI program (editor_pipe.h), as HostWindow::ask
    void ask(const std::string& method, const json& params, std::function<void(json)> reply) {
        if (!backend_->mcp_allowed()) return reply({{"message", "The user has switched off work by AI programs in X4Kit's settings. x4_connect with to = alone works without the window."}});
        if (method.starts_with("editor.")) {
            std::uint64_t token = 0;
            {
                std::lock_guard lock(mutex_);
                asked_[token = ++last_asked_] = std::move(reply);
            }
            if (method == "editor.screenshot") return out_.message(x4host::dump_json({{"type", "host"}, {"name", "screenshot"}, {"token", token}}));
            return out_.message(x4host::dump_json({{"type", "event"}, {"name", "mcp"}, {"data", {{"token", token}, {"method", method}, {"params", params}}}}));
        }
        const auto& known = x4host::mcp_methods();
        const auto m = std::find_if(known.begin(), known.end(), [&](auto& k) { return method == k.name; });
        if (m == known.end()) return reply({{"message", "no request " + method}});  // (dialogs and the camera belong to the user)
        out_.message(x4host::dump_json({{"type", "event"}, {"name", "mcp"}, {"data", {{"method", method}, {"writes", m->writes}}}}));
        backend_->submit({{"method", method}, {"params", params}}, std::move(reply));
    }

    Out out_;
    std::mutex mutex_;  // guards films_, asked_, last_asked_
    std::vector<std::filesystem::path> films_;
    std::map<std::uint64_t, std::function<void(json)>> asked_;
    std::uint64_t last_asked_ = 0;
    std::atomic<std::uint64_t> last_lent_{0};
    std::unique_ptr<x4host::Backend> backend_;
    std::unique_ptr<x4host::EditorPipe> pipe_;
};

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);
    x4::GameFsOptions options;
    for (int i = 1; i + 1 < argc; ++i) {
        const std::string_view a = argv[i];
        if (a == "--game") options.game = argv[++i];
        else if (a == "--project") options.extension_folders.emplace_back(argv[++i]);
        else if (a == "--data") x4host::set_data_folder(argv[++i]);
        else if (a == "--test-bench") x4host::set_test_bench(argv[++i]);
        else if (a == "--automation") x4host::keep_game_off(), ++i;
    }
    try {
        Host host(options);
        std::ios::sync_with_stdio(false);
        for (std::string line; std::getline(std::cin, line);) {
            try {
                host.on_message(line);
            } catch (const std::exception& e) {  // (a message that is not as the page writes them)
                std::fprintf(stderr, "x4kit-host: %s\n", e.what());
            }
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "x4kit-host: %s\n", e.what());
        return 1;
    }
    return 0;  // (stdin ended: the window is closed)
}
