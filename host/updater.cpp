#include "updater.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <optional>
#include <utility>

#include "update_install.h"
#include "x4/catalog.h"
#include "x4/error.h"

#ifndef X4KIT_BUILD_NUMBER
#define X4KIT_BUILD_NUMBER 0
#endif

namespace fs = std::filesystem;
using nlohmann::json;

namespace x4host {
namespace {

constexpr const char* L(const char* sentence) { return sentence; }  // translated by the page

constexpr long long kEvery = 6 * 3600;  // seconds between two looks of its own accord
constexpr const wchar_t* kFailedNote = L"update-failed.txt";  // why the last install was undone, for the X4Kit started next

struct Prepared {
    fs::path staged, exe;
};
std::optional<Prepared> g_prepared;

long long now() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

fs::path exe_path() {
    std::wstring path(32768, 0);
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

// one for all windows, in it one for each: a second X4Kit must not clear away what the first has just unpacked
fs::path common_folder() {
    std::error_code ec;
    return fs::temp_directory_path(ec) / L"X4Kit-update";
}
fs::path work_folder() { return common_folder() / std::to_wstring(GetCurrentProcessId()); }

void remove_left_behind() {
    std::error_code ec;
    std::vector<fs::path> old;
    for (auto it = fs::directory_iterator(common_folder(), ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        const auto pid = wcstoul(it->path().filename().c_str(), nullptr, 10);
        HANDLE owner = pid ? OpenProcess(SYNCHRONIZE, FALSE, pid) : nullptr;
        const bool gone = pid && (!owner || WaitForSingleObject(owner, 0) == WAIT_OBJECT_0);
        if (owner) CloseHandle(owner);
        if (gone) old.push_back(it->path());
    }
    for (auto& p : old) fs::remove_all(p, ec);
}

// X4KIT_UPDATE_FEED=file:///...: tests of the whole way, without the network
std::string test_feed() {
    char text[1024];
    const auto n = GetEnvironmentVariableA("X4KIT_UPDATE_FEED", text, sizeof text);
    return n && n < sizeof text && std::string_view(text).starts_with("file:///") ? text : "";
}

BuildInfo installed() { return {X4KIT_VERSION, X4KIT_BUILD_NUMBER ? X4KIT_BUILD_NUMBER : test_feed().empty() ? 0u : 1u}; }

struct Handle {
    HINTERNET h;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    operator HINTERNET() const { return h; }
};

// GET an https address (file:/// in tests); `chunk` returning false stops. The HTTP status, 0: no answer or cut off,
// and `error` says why. Redirects never lead away from https (WinHTTP's rule)
int get(const std::string& url, const std::function<bool(const char*, std::size_t)>& chunk, std::string& error) {
    std::vector<char> buffer(64 * 1024);
    if (url.starts_with("file:///") && !test_feed().empty()) {
        std::ifstream in(x4::utf8_path(url.substr(8)), std::ios::binary);
        if (!in) return 404;
        while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) || in.gcount())
            if (!chunk(buffer.data(), static_cast<std::size_t>(in.gcount()))) break;
        return 200;
    }
    const std::wstring w(url.begin(), url.end());  // (is_release_address: ASCII in practice, anything else just fails)
    wchar_t host[256], path[2048];
    URL_COMPONENTS parts{sizeof parts};
    parts.lpszHostName = host, parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path, parts.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS) return error = "not an https address", 0;
    auto broke = [&] { return error = std::format("WinHTTP error {}", GetLastError()), 0; };
    // (the program's name only: GitHub wants one, and it says nothing about the user)
    Handle session{WinHttpOpen(L"X4Kit", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session) return broke();
    WinHttpSetTimeouts(session, 10000, 10000, 10000, 15000);  // (between packets; closing the window waits for one at most)
    Handle connection{WinHttpConnect(session, host, parts.nPort, 0)};
    if (!connection) return broke();
    Handle request{WinHttpOpenRequest(connection, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH)};
    if (!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr)) return broke();
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    while (status == 200) {
        DWORD n = 0;
        if (!WinHttpReadData(request, buffer.data(), static_cast<DWORD>(buffer.size()), &n)) return broke();
        if (!n || !chunk(buffer.data(), n)) break;
    }
    return static_cast<int>(status);
}

class Sha256 {
public:
    Sha256() { BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash_, nullptr, 0, nullptr, 0, 0); }
    ~Sha256() {
        if (hash_) BCryptDestroyHash(hash_);
    }
    void add(const char* data, std::size_t size) {
        if (hash_) BCryptHashData(hash_, reinterpret_cast<PUCHAR>(const_cast<char*>(data)), static_cast<ULONG>(size), 0);
    }
    std::string hex() {
        unsigned char digest[32];
        if (!hash_ || BCryptFinishHash(hash_, digest, sizeof digest, 0) != 0) return {};
        std::string out;
        for (auto b : digest) out += std::format("{:02x}", b);
        return out;
    }

private:
    BCRYPT_HASH_HANDLE hash_ = nullptr;
};

// Windows' bsdtar reads zip and refuses absolute and ".." paths; its exit code, -1: it did not start. `to` is a folder
// beside `zip`
int unpack(const fs::path& zip, const fs::path& to) {
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    // (named from their own folder: tar reads its arguments in the system's code page, which %TEMP% need not fit into)
    auto line = std::format(L"\"{}\\tar.exe\" -xf \"{}\" -C \"{}\"", system, zip.filename().wstring(), to.filename().wstring());
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, zip.parent_path().c_str(), &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

// another window of this very X4Kit: it would lose the page's files under its feet. One in another folder does not matter
bool another_window_of(const fs::path& exe) {
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"X4KitHostWindow", nullptr)) != nullptr;) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId()) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        std::wstring path(32768, 0);
        DWORD length = static_cast<DWORD>(path.size());
        const bool known = process && QueryFullProcessImageNameW(process, 0, path.data(), &length);
        if (process) CloseHandle(process);
        path.resize(known ? length : 0);
        std::error_code ec;
        if (known && fs::equivalent(path, exe, ec)) return true;
    }
    return false;
}

const char* name_of(UpdateService::State s) {
    using S = UpdateService::State;
    switch (s) {
        case S::Idle: return "idle";
        case S::Checking: return "checking";
        case S::UpToDate: return "upToDate";
        case S::OwnBuild: return "ownBuild";
        case S::Available: return "available";
        case S::Downloading: return "downloading";
        case S::Ready: return "ready";
        case S::Failed: return "failed";
    }
    return "idle";
}

}  // namespace

UpdateService::UpdateService(std::function<void(json)> changed, std::function<long long()> last, std::function<void(long long)> keep)
    : changed_(std::move(changed)), last_(std::move(last)), keep_(std::move(keep)) {
    const auto note = common_folder() / kFailedNote;
    if (std::ifstream in(note, std::ios::binary); in) {
        detail_.assign(std::istreambuf_iterator<char>(in), {});
        detail_.resize(std::min<std::size_t>(detail_.size(), 500));
        error_ = L("The last update could not be installed. X4Kit kept the version you had.");
        state_ = State::Failed;
    }
    // an install that was cut short: undone before the page is loaded from half of it (a look at one folder otherwise)
    if (const auto repaired = repair_install(exe_path().parent_path()); repaired == Repair::Undone) {
        error_ = L("The last update could not be installed. X4Kit kept the version you had.");
        state_ = State::Failed;
    }
    work([note] {  // what the update before left behind
        std::error_code ec;
        fs::remove(note, ec);
        remove_replaced(exe_path().parent_path());
        remove_left_behind();
    }, "");
    worker_ = std::thread([this] { run(); });
}

UpdateService::~UpdateService() {
    cancel_ = true;
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
        jobs_.clear();
    }
    come_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void UpdateService::run() {
    for (;;) {
        std::pair<std::function<void()>, std::string> job;
        {
            std::unique_lock lock(mutex_);
            come_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        try {
            try {
                job.first();
            } catch (const std::exception& e) {
                if (!job.second.empty()) set(State::Failed, job.second, e.what());
            }
        } catch (...) {  // (out of memory)
        }
    }
}

json UpdateService::describe() {
    const auto me = installed();
    std::lock_guard lock(mutex_);
    return {{"state", name_of(state_)}, {"version", me.version}, {"build", me.build}, {"error", error_}, {"detail", detail_}, {"received", received_.load()},
            {"offer", {{"version", offer_.build.version}, {"build", offer_.build.build}, {"published", offer_.published}, {"size", offer_.size}, {"notes", offer_.notes}, {"page", offer_.page}}}};
}

void UpdateService::set(State s, std::string error, std::string detail) {
    {
        std::lock_guard lock(mutex_);
        state_ = s;
        error_ = std::move(error);
        detail_ = std::move(detail);
    }
    changed_(describe());
}

void UpdateService::work(std::function<void()> job, std::string failure) {
    {
        std::lock_guard lock(mutex_);
        jobs_.emplace_back(std::move(job), std::move(failure));
    }
    come_.notify_all();
}

json UpdateService::request(const std::string& method, const json& params) {
    State now_in;
    UpdateOffer offer;
    fs::path staged;
    {
        std::lock_guard lock(mutex_);
        now_in = state_, offer = offer_, staged = staged_;
    }
    if (method == "update.check") {
        if (now_in != State::Checking && now_in != State::Downloading && now_in != State::Ready) {
            const bool quiet = params.value("quiet", false);
            if (!quiet) set(State::Checking);
            bool looking;
            {
                std::lock_guard lock(mutex_);
                looking = std::exchange(looking_, true);
                loud_ = loud_ || !quiet;
            }
            if (!looking) work([this] { look(); }, L("GitHub's answer could not be read."));
        }
    } else if (method == "update.download") {
        if (now_in == State::Available) {
            cancel_ = false;
            received_ = 0;
            set(State::Downloading);
            work([this, offer] { download(offer); }, L("The update could not be saved. Is the disk full?"));
        }
    } else if (method == "update.cancel") {
        if (now_in == State::Downloading) cancel_ = true;
    } else if (method == "update.prepare") {  // the page closes the window next
        if (now_in != State::Ready) throw x4::Error("there is no update to install");
        if (another_window_of(exe_path())) return {{"refused", "windows"}};
        g_prepared = Prepared{staged, exe_path()};
    } else if (method != "update.state") {
        throw x4::Error("unknown method " + method);
    }
    return describe();
}

void UpdateService::look() {
    for (;;) {
        bool quiet;
        {
            std::lock_guard lock(mutex_);
            quiet = !std::exchange(loud_, false);
        }
        try {
            check(quiet);
        } catch (...) {
            std::lock_guard lock(mutex_);
            looking_ = false;
            throw;
        }
        std::lock_guard lock(mutex_);
        if (loud_) continue;  // asked for while it looked of its own accord: that one gives its answer aloud
        looking_ = false;
        return;
    }
}

void UpdateService::check(bool quiet) {
    const auto test = test_feed();
    if (quiet && (!installed().build || now() - last_() < kEvery)) return;
    // of its own accord: no answer is no news
    auto fail = [&](std::string error, std::string detail) {
        if (!quiet) set(State::Failed, std::move(error), std::move(detail));
    };
    std::string body, error;
    const int status = get(test.empty() ? std::string(kReleases) + "latest/download/latest.json" : test, [&](const char* data, std::size_t size) {
        body.append(data, size);
        return body.size() <= 256 * 1024 && !cancel_;
    }, error);
    if (status == 404) return fail(L("There is no release of X4Kit yet."), "");
    if (status != 200) return fail(L("GitHub could not be reached."), error.empty() ? std::format("HTTP {}", status) : error);
    UpdateOffer offer;
    try {
        offer = parse_update_feed(body, !test.empty());
    } catch (const std::exception& e) {
        return fail(L("GitHub's answer could not be read."), e.what());
    }
    keep_(now());
    {
        std::lock_guard lock(mutex_);
        if (loud_) return;  // (look() asks once more: no answer now that would be taken back)
        offer_ = offer;
    }
    set(!installed().build ? State::OwnBuild : is_update(installed(), offer.build) ? State::Available : State::UpToDate);
}

void UpdateService::download(const UpdateOffer& offer) {
    std::error_code ec;
    {  // a folder it may not write to (Program Files): better known before than after the download
        const auto probe = exe_path().parent_path() / L".x4kit-probe";
        if (!std::ofstream(probe, std::ios::binary)) return set(State::Failed, L("X4Kit may not write to its own folder. Download the release yourself and unpack it there."));
        fs::remove(probe, ec);
    }
    const auto work = work_folder(), zip = work / L"X4Kit.zip", files = work / L"files";
    fs::remove_all(work, ec);
    fs::create_directories(files, ec);
    Sha256 hash;
    std::string error;
    int status = 0;
    bool kept = false;
    {
        std::ofstream out(zip, std::ios::binary);
        std::uint64_t shown = 0;
        status = get(offer.url, [&](const char* data, std::size_t size) {
            if (cancel_ || received_ + size > offer.size) return false;  // (more than announced: not the file described)
            received_ += size;
            hash.add(data, size);
            out.write(data, static_cast<std::streamsize>(size));
            if (received_ - shown > offer.size / 100) shown = received_, changed_(describe());
            return static_cast<bool>(out);
        }, error);
        kept = static_cast<bool>(out.flush());
    }
    auto fail = [&](std::string sentence, std::string detail = {}) {
        fs::remove_all(work, ec);
        set(State::Failed, std::move(sentence), std::move(detail));
    };
    if (cancel_) {
        fs::remove_all(work, ec);
        return set(State::Available);
    }
    if (!kept) return fail(L("The update could not be saved. Is the disk full?"));
    if (status != 200 || received_ != offer.size) return fail(L("The download broke off."), error);
    if (hash.hex() != offer.sha256) return fail(L("The downloaded file is not the one announced. It was deleted."));
    if (const int code = unpack(zip, files); code != 0 || !fs::exists(files / L"X4Kit.exe", ec) || !fs::exists(files / L"web" / L"index.html", ec))
        return fail(L("The update could not be unpacked."), std::format("tar {}", code));
    fs::remove(zip, ec);
    {
        std::lock_guard lock(mutex_);
        staged_ = files;
    }
    set(State::Ready);
}

void UpdateService::install_prepared(const std::vector<std::wstring>& arguments) {
    if (!g_prepared) return;
    if (const auto error = install_update(g_prepared->staged, g_prepared->exe.parent_path()); !error.empty())
        std::ofstream(common_folder() / kFailedNote, std::ios::binary) << error;
    std::wstring line = L"\"" + g_prepared->exe.wstring() + L"\" --wait-for " + std::to_wstring(GetCurrentProcessId());
    for (auto& a : arguments) line += L" \"" + a + L"\"";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(g_prepared->exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

}  // namespace x4host
