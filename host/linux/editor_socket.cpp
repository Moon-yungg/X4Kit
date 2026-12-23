// editor_pipe.h on Linux: a socket in the user's runtime folder instead of a named pipe; the lines are the same
#include "editor_pipe.h"

#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <format>
#include <list>
#include <mutex>
#include <optional>

#include <cerrno>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "json_text.h"
#include "settings.h"
#include "x4/error.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr std::size_t kMaxLine = 64 * 1024 * 1024;
constexpr std::size_t kMaxClients = 8;

struct Descriptor {
    int fd = -1;
    explicit Descriptor(int v = -1) : fd(v) {}
    ~Descriptor() { if (fd >= 0) close(fd); }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
};

// one per user and data folder: a test's editor (--data) is not taken for the user's
sockaddr_un socket_address() {
    std::uint64_t h = 1469598103934665603ull;
    const auto place = std::filesystem::absolute(data_folder()).lexically_normal();
    for (char c : place.native()) h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    // (the runtime folder is the user's alone; without one X4Kit's own folder has to do)
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const auto folder = runtime && *runtime == '/' ? std::filesystem::path(runtime) : data_folder();
    const auto path = (folder / std::format("x4kit-{:016x}.sock", h)).native();
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.size() >= sizeof a.sun_path) throw x4::Error("the path of X4Kit's socket is too long");
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    return a;
}

bool same_user(int fd) {
    ucred who{};
    socklen_t n = sizeof who;
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &who, &n) == 0 && who.uid == getuid();
}

int connected() {
    const auto a = socket_address();
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd >= 0 && connect(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) == 0 && same_user(fd)) return fd;
    if (fd >= 0) close(fd);
    return -1;
}

// false once `stop` is set (-1: never) or the other side is gone
bool ready(int fd, int stop, short what) {
    for (;;) {
        pollfd both[] = {{fd, what, 0}, {stop, POLLIN, 0}};
        const int n = poll(both, stop >= 0 ? 2 : 1, -1);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 || (stop >= 0 && both[1].revents)) return false;
        return (both[0].revents & (what | POLLHUP | POLLERR)) != 0;
    }
}

bool write_line(int fd, int stop, std::string line) {
    line += '\n';
    for (std::size_t at = 0; at < line.size();) {
        if (!ready(fd, stop, POLLOUT)) return false;
        const auto n = send(fd, line.data() + at, line.size() - at, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n > 0) at += static_cast<std::size_t>(n);
        else if (errno != EINTR && errno != EAGAIN) return false;
    }
    return true;
}

// the next line; `rest` keeps what came after it
bool read_line(int fd, int stop, std::string& rest, std::string& line) {
    std::size_t looked = 0;
    for (;;) {
        if (const auto end = rest.find('\n', looked); end != rest.npos) {
            line = rest.substr(0, end);
            rest.erase(0, end + 1);
            return true;
        }
        looked = rest.size();
        if (rest.size() > kMaxLine || !ready(fd, stop, POLLIN)) return false;
        char buffer[64 * 1024];
        const auto n = recv(fd, buffer, sizeof buffer, MSG_DONTWAIT);
        if (n > 0) rest.append(buffer, static_cast<std::size_t>(n));
        else if (n == 0 || (errno != EINTR && errno != EAGAIN)) return false;
    }
}

class EditorLink final : public McpLink {
public:
    explicit EditorLink(int fd) : socket_(fd) {}
    bool in_editor() const override { return true; }
    json call(const std::string& method, const json& params) override {
        const auto id = ++last_;
        std::string line;
        if (!write_line(socket_.fd, -1, dump_json({{"id", id}, {"method", method}, {"params", params}})) || !read_line(socket_.fd, -1, rest_, line))
            throw x4::Error("X4Kit was closed. Call x4_connect to go on without it, or once it is open again.");
        auto reply = json::parse(line);
        if (reply.contains("message")) throw x4::Error(reply.at("message").get<std::string>());
        return reply.value("result", json());
    }

private:
    Descriptor socket_;
    std::uint64_t last_ = 0;
    std::string rest_;
};

int fd_of(void* p) { return static_cast<int>(reinterpret_cast<std::intptr_t>(p)); }
void* as_pointer(int fd) { return reinterpret_cast<void*>(static_cast<std::intptr_t>(fd)); }

}  // namespace

EditorPipe::EditorPipe(Ask ask) : ask_(std::move(ask)), stop_(as_pointer(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK))) {
    listener_ = std::thread([this] { listen(); });
}

EditorPipe::~EditorPipe() {
    eventfd_write(fd_of(stop_), 1);
    if (listener_.joinable()) listener_.join();
    close(fd_of(stop_));
}

void EditorPipe::listen() {
    struct Client {
        std::thread thread;
        std::atomic<bool> over = false;
    };
    std::list<Client> clients;
    const int stop = fd_of(stop_);
    const auto wait = [&](int ms) {
        pollfd p{stop, POLLIN, 0};
        return poll(&p, 1, ms) > 0;
    };
    try {
        std::error_code ec;
        std::filesystem::create_directories(data_folder(), ec);
        const auto a = socket_address();
        // (another window of X4Kit has it: looked at again later. One nobody answers at is left from a crash)
        for (Descriptor other(connected()); other.fd >= 0;) {
            if (wait(2000)) return;
            close(other.fd);
            other.fd = connected();
        }
        Descriptor door(socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
        unlink(a.sun_path);
        if (door.fd < 0 || bind(door.fd, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) return;
        chmod(a.sun_path, 0600);
        struct stat mine{};
        stat(a.sun_path, &mine);
        if (::listen(door.fd, static_cast<int>(kMaxClients)) == 0)
            while (ready(door.fd, stop, POLLIN)) {
                std::erase_if(clients, [](Client& c) { return c.over && (c.thread.join(), true); });
                const int come = accept4(door.fd, nullptr, nullptr, SOCK_CLOEXEC);
                if (come < 0) {
                    if (wait(100)) break;
                    continue;
                }
                if (!same_user(come) || clients.size() >= kMaxClients) {
                    close(come);
                    continue;
                }
                auto& c = clients.emplace_back();
                c.thread = std::thread([this, come, &c] {
                    try {
                        serve(as_pointer(come));
                    } catch (...) {  // (out of memory: this client is gone, nobody else)
                    }
                    c.over = true;
                });
            }
        struct stat now{};  // (a second window may have put its own there meanwhile)
        if (stat(a.sun_path, &now) == 0 && now.st_ino == mine.st_ino) unlink(a.sun_path);
    } catch (const std::exception&) {
        // (no socket: the editor works without it, the MCP server works alone)
    }
    for (auto& c : clients) c.thread.join();
}

void EditorPipe::serve(void* pipe) {
    Descriptor own(fd_of(pipe));
    const int stop = fd_of(stop_);
    std::string rest, line;
    // one request after the other; the answer comes from a worker or the window, unless the editor closes
    struct Answer {
        std::mutex mutex;
        std::condition_variable come;
        std::optional<json> reply;
    };
    while (read_line(own.fd, stop, rest, line)) {
        json out, id;
        try {
            const auto msg = json::parse(line);
            id = msg.value("id", json());
            auto answer = std::make_shared<Answer>();
            ask_(msg.at("method").get<std::string>(), msg.value("params", json::object()), [answer](json reply) {
                std::lock_guard lock(answer->mutex);
                answer->reply = std::move(reply);
                answer->come.notify_all();
            });
            std::unique_lock lock(answer->mutex);
            while (!answer->come.wait_for(lock, std::chrono::milliseconds(200), [&] { return answer->reply.has_value(); })) {
                pollfd p{stop, POLLIN, 0};
                if (poll(&p, 1, 0) > 0) return;
            }
            out = std::move(*answer->reply);
        } catch (const std::exception& e) {
            out = {{"message", e.what()}};
        }
        out.erase("type");
        out["id"] = id;
        if (!write_line(own.fd, stop, dump_json(out))) break;
    }
}

std::unique_ptr<McpLink> open_editor_link() {
    const int fd = connected();
    if (fd < 0) return nullptr;
    return std::make_unique<EditorLink>(fd);
}

}  // namespace x4host
