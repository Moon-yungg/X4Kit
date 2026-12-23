#include "editor_pipe.h"

#include <windows.h>
#include <sddl.h>

#include <condition_variable>
#include <format>
#include <list>
#include <mutex>
#include <optional>

#include "json_text.h"
#include "settings.h"
#include "x4/error.h"

namespace x4host {

using nlohmann::json;

namespace {

constexpr std::size_t kMaxLine = 64 * 1024 * 1024;
constexpr DWORD kBuffer = 64 * 1024;

struct Handle {
    HANDLE h = nullptr;
    explicit Handle(HANDLE v = nullptr) : h(v == INVALID_HANDLE_VALUE ? nullptr : v) {}
    ~Handle() { if (h) CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

std::wstring user_sid() {
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) throw x4::Error("cannot read this user's id");
    Handle token(raw);
    DWORD n = 0;
    GetTokenInformation(token.h, TokenUser, nullptr, 0, &n);
    std::vector<unsigned char> buffer(n);
    LPWSTR text = nullptr;
    if (!GetTokenInformation(token.h, TokenUser, buffer.data(), n, &n) || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text))
        throw x4::Error("cannot read this user's id");
    std::wstring sid = text;
    LocalFree(text);
    return sid;
}

// one name per user and data folder: a test's editor (--data) is not taken for the user's
std::wstring pipe_name() {
    auto folder = data_folder().lexically_normal().wstring();
    CharLowerBuffW(folder.data(), static_cast<DWORD>(folder.size()));
    std::uint64_t h = 1469598103934665603ull;
    for (wchar_t c : folder) h = (h ^ static_cast<std::uint16_t>(c == L'/' ? L'\\' : c)) * 1099511628211ull;
    return std::format(L"\\\\.\\pipe\\X4Kit-{}-{:016x}", user_sid(), h);
}

// overlapped read or write that ends when `stop` is set; the bytes moved, 0 at the end
DWORD move_bytes(HANDLE pipe, HANDLE stop, bool write, void* data, DWORD size) {
    Handle done(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    OVERLAPPED o{};
    o.hEvent = done.h;
    DWORD n = 0;
    const BOOL now = write ? WriteFile(pipe, data, size, nullptr, &o) : ReadFile(pipe, data, size, nullptr, &o);
    if (!now && GetLastError() != ERROR_IO_PENDING) return 0;
    HANDLE both[] = {done.h, stop};
    if (WaitForMultipleObjects(stop ? 2 : 1, both, FALSE, INFINITE) != WAIT_OBJECT_0) CancelIoEx(pipe, &o);
    return GetOverlappedResult(pipe, &o, &n, TRUE) ? n : 0;
}

bool write_line(HANDLE pipe, HANDLE stop, std::string line) {
    line += '\n';
    for (std::size_t at = 0; at < line.size();) {
        const DWORD n = move_bytes(pipe, stop, true, line.data() + at, static_cast<DWORD>(std::min<std::size_t>(line.size() - at, kBuffer)));
        if (!n) return false;
        at += n;
    }
    return true;
}

// the next line; `rest` keeps what came after it
bool read_line(HANDLE pipe, HANDLE stop, std::string& rest, std::string& line) {
    std::size_t looked = 0;
    for (;;) {
        if (const auto end = rest.find('\n', looked); end != rest.npos) {
            line = rest.substr(0, end);
            rest.erase(0, end + 1);
            return true;
        }
        looked = rest.size();
        if (rest.size() > kMaxLine) return false;
        char buffer[kBuffer];
        const DWORD n = move_bytes(pipe, stop, false, buffer, kBuffer);
        if (!n) return false;
        rest.append(buffer, n);
    }
}

class EditorLink final : public McpLink {
public:
    explicit EditorLink(HANDLE pipe) : pipe_(pipe) {}
    bool in_editor() const override { return true; }
    json call(const std::string& method, const json& params) override {
        const auto id = ++last_;
        std::string line;
        if (!write_line(pipe_.h, nullptr, dump_json({{"id", id}, {"method", method}, {"params", params}})) ||
            !read_line(pipe_.h, nullptr, rest_, line))
            throw x4::Error("X4Kit was closed. Call x4_connect to go on without it, or once it is open again.");
        auto reply = json::parse(line);
        if (reply.contains("message")) throw x4::Error(reply.at("message").get<std::string>());
        return reply.value("result", json());
    }

private:
    Handle pipe_;
    std::uint64_t last_ = 0;
    std::string rest_;
};

}  // namespace

EditorPipe::EditorPipe(Ask ask) : ask_(std::move(ask)), stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
    listener_ = std::thread([this] { listen(); });
}

EditorPipe::~EditorPipe() {
    SetEvent(stop_);
    if (listener_.joinable()) listener_.join();
    CloseHandle(stop_);
}

void EditorPipe::listen() {
    struct Client {
        std::thread thread;
        std::atomic<bool> over = false;
    };
    std::list<Client> clients;
    try {
        const auto name = pipe_name();
        const auto rules = std::format(L"D:P(A;;GA;;;{})", user_sid());
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(rules.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) return;
        SECURITY_ATTRIBUTES rights{sizeof rights, descriptor, FALSE};
        while (WaitForSingleObject(stop_, 0) != WAIT_OBJECT_0) {
            std::erase_if(clients, [](Client& c) { return c.over && (c.thread.join(), true); });
            const bool first = clients.empty();  // then the pipe must be ours alone: one that another window has is not joined
            HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                           PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 8, kBuffer, kBuffer, 0, &rights);
            if (pipe == INVALID_HANDLE_VALUE) {
                // another window of X4Kit has it, or eight clients are here: looked at again later
                if (WaitForSingleObject(stop_, 2000) == WAIT_OBJECT_0) break;
                continue;
            }
            Handle come(CreateEventW(nullptr, TRUE, FALSE, nullptr));
            OVERLAPPED o{};
            o.hEvent = come.h;
            bool here = ConnectNamedPipe(pipe, &o) || GetLastError() == ERROR_PIPE_CONNECTED;
            if (!here && GetLastError() == ERROR_IO_PENDING) {
                HANDLE both[] = {come.h, stop_};
                DWORD n = 0;
                if (WaitForMultipleObjects(2, both, FALSE, INFINITE) != WAIT_OBJECT_0) CancelIoEx(pipe, &o);
                here = GetOverlappedResult(pipe, &o, &n, TRUE);
            }
            if (!here) {
                CloseHandle(pipe);
                continue;
            }
            auto& c = clients.emplace_back();
            c.thread = std::thread([this, pipe, &c] {
                try {
                    serve(pipe);
                } catch (...) {  // (out of memory: this client is gone, nobody else)
                }
                c.over = true;
            });
        }
        LocalFree(descriptor);
    } catch (const std::exception&) {
        // (no pipe: the editor works without it, the MCP server works alone)
    }
    for (auto& c : clients) c.thread.join();
}

void EditorPipe::serve(void* pipe) {
    Handle own(pipe);
    std::string rest, line;
    // one request after the other; the answer comes from a worker or the window, unless the editor closes
    struct Answer {
        std::mutex mutex;
        std::condition_variable come;
        std::optional<json> reply;
    };
    while (read_line(pipe, stop_, rest, line)) {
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
            while (!answer->come.wait_for(lock, std::chrono::milliseconds(200), [&] { return answer->reply.has_value(); }))
                if (WaitForSingleObject(stop_, 0) == WAIT_OBJECT_0) return;
            out = std::move(*answer->reply);
        } catch (const std::exception& e) {
            out = {{"message", e.what()}};
        }
        out.erase("type");
        out["id"] = id;
        if (!write_line(pipe, stop_, dump_json(out))) break;
    }
}

std::unique_ptr<McpLink> open_editor_link() {
    const auto name = pipe_name();
    for (int i = 0; i < 20; ++i) {
        HANDLE h = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (h != INVALID_HANDLE_VALUE) return std::make_unique<EditorLink>(h);
        if (GetLastError() != ERROR_PIPE_BUSY) return nullptr;
        WaitNamedPipeW(name.c_str(), 250);
    }
    return nullptr;
}

}  // namespace x4host
