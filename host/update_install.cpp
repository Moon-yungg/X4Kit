#include "update_install.h"

#include <windows.h>

#include <algorithm>
#include <format>
#include <set>
#include <vector>

#include "x4/catalog.h"

namespace fs = std::filesystem;

namespace x4host {
namespace {

constexpr const wchar_t* kReplaced = L".x4kit-replaced-";
// in the folder of the replaced files while an install or its undoing is under way: what it touches. Still there without
// a process holding it: X4Kit or the computer stopped in the middle, and that folder has the only copy of some files
constexpr const wchar_t* kUnfinished = L".x4kit-unfinished";
constexpr const wchar_t* kFresh = L".x4kit-new";  // after the name of a new file until it takes its place

std::string utf8(const fs::path& p) {
    auto u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

std::vector<fs::path> files_below(const fs::path& root, std::error_code& ec) {
    std::vector<fs::path> out;
    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (!it->is_symlink(ec) && it->is_regular_file(ec)) out.push_back(it->path().lexically_relative(root));
    return out;
}

std::vector<fs::path> replaced_folders(const fs::path& app) {
    std::error_code ec;
    std::vector<fs::path> out;
    for (auto it = fs::directory_iterator(app, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->is_directory(ec) && it->path().filename().wstring().starts_with(kReplaced)) out.push_back(it->path());
    return out;
}

struct Step {
    char what;  // '+' a file the version before did not have, '=' one it had, '-' one only it had
    fs::path file;
};

// the note itself; nobody else can open it as long as this lives
class Note {
public:
    Note(const fs::path& folder, bool create)
        : h_(CreateFileW((folder / kUnfinished).c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, create ? CREATE_NEW : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~Note() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    }
    Note(const Note&) = delete;
    Note& operator=(const Note&) = delete;
    explicit operator bool() const { return h_ != INVALID_HANDLE_VALUE; }
    bool write(const std::vector<Step>& steps) {
        std::string text;
        for (auto& s : steps) text += s.what + utf8(s.file) + "\n";
        DWORD n = 0;
        return WriteFile(h_, text.data(), static_cast<DWORD>(text.size()), &n, nullptr) && n == text.size() && FlushFileBuffers(h_);
    }
    std::vector<Step> read() {
        std::string text;
        char buffer[4096];
        for (DWORD n = 0; ReadFile(h_, buffer, sizeof buffer, &n, nullptr) && n && text.size() < 16 * 1024 * 1024;) text.append(buffer, n);
        std::vector<Step> out;
        for (std::size_t at = 0, end; (end = text.find('\n', at)) != text.npos; at = end + 1) {
            const auto file = end > at + 1 ? x4::utf8_path(text.substr(at + 1, end - at - 1)) : fs::path();
            // (written by X4Kit; all the same nothing outside its folder)
            const bool inside = !file.empty() && file.is_relative() && !file.has_root_name() && std::none_of(file.begin(), file.end(), [](auto& p) { return p == L".."; });
            if (inside && std::string_view("+=-").contains(text[at])) out.push_back({text[at], file});
        }
        return out;
    }
    void done() {  // everything is in its place: gone with the handle
        FILE_DISPOSITION_INFO gone{TRUE};
        SetFileInformationByHandle(h_, FileDispositionInfo, &gone, sizeof gone);
    }

private:
    HANDLE h_;
};

bool move(const fs::path& from, const fs::path& to) {
    for (int i = 0;; ++i) {
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        const auto code = GetLastError();
        if (i == 5 || (code != ERROR_SHARING_VIOLATION && code != ERROR_ACCESS_DENIED)) return SetLastError(code), false;
        Sleep(100);  // (a virus scanner looks at what was just written)
    }
}

fs::path fresh_name(const fs::path& file) { return file.native() + kFresh; }

// back to before; false: some of it is still in `backup` alone
bool undo(const fs::path& app, const fs::path& backup, const std::vector<Step>& steps) {
    std::error_code ec;
    bool all = true;
    for (auto& s : steps) {
        DeleteFileW(fresh_name(app / s.file).c_str());
        if (s.what == '+') DeleteFileW((app / s.file).c_str());
        else if (fs::exists(backup / s.file, ec) || ec) {
            fs::create_directories((app / s.file).parent_path(), ec);
            all = move(backup / s.file, app / s.file) && all;
        }
    }
    return all;
}

}  // namespace

void remove_replaced(const fs::path& app) {
    std::error_code ec;
    for (auto& p : replaced_folders(app))
        if (!fs::exists(p / kUnfinished, ec) && !ec) fs::remove_all(p, ec);
}

Repair repair_install(const fs::path& app) {
    std::error_code ec;
    auto out = Repair::Nothing;
    for (auto& folder : replaced_folders(app)) {
        if (!fs::exists(folder / kUnfinished, ec)) continue;
        Note note(folder, false);
        if (!note) return Repair::Failed;  // another X4Kit is at it this moment
        const auto steps = note.read();
        // the last one is X4Kit.exe: with it in place only the note was still to be removed
        const bool whole = !steps.empty() && steps.back().what == '=' && fs::exists(folder / steps.back().file, ec) && fs::exists(app / steps.back().file, ec);
        if (!whole) {
            if (!undo(app, folder, steps)) return Repair::Failed;
            out = Repair::Undone;
        }
        note.done();
    }
    return out;
}

std::string install_update(const fs::path& staged, const fs::path& app) {
    std::error_code ec;
    auto files = files_below(staged, ec);
    if (ec || files.empty()) return "the unpacked update could not be read";
    if (repair_install(app) == Repair::Failed) return "an earlier update was cut short and could not be undone";
    remove_replaced(app);
    // X4Kit.exe last: cut short before, the old one still starts and puts things right
    std::stable_partition(files.begin(), files.end(), [](auto& f) { return f != L"X4Kit.exe"; });
    std::vector<Step> steps;
    const std::set<fs::path> fresh(files.begin(), files.end());
    for (auto& rel : files_below(app / "web", ec))  // (their names change with every build: they would pile up)
        if (!fresh.contains("web" / rel)) steps.push_back({'-', "web" / rel});
    for (auto& rel : files) steps.push_back({fs::exists(app / rel, ec) ? '=' : '+', rel});

    fs::path backup;
    for (int n = 1; backup.empty() || fs::exists(backup, ec); ++n) backup = app / (kReplaced + std::to_wstring(n));
    if (!fs::create_directory(backup, ec)) return std::format("{} could not be made ({})", utf8(backup.filename()), ec.value());
    std::string error;
    {
        Note note(backup, true);
        auto failed = [&](const fs::path& rel, const char* what) {
            const auto code = GetLastError();  // (before anything else resets it)
            error = std::format("{} {} (error {})", utf8(rel), what, code);
            return false;
        };
        const auto run = [&] {
            if (!note || !note.write(steps)) return failed(backup.filename(), "could not be written");
            for (auto& s : steps) {  // everything beside its place first: a full disk shows before anything has moved
                if (s.what == '-') continue;
                fs::create_directories((app / s.file).parent_path(), ec);
                if (!CopyFileW((staged / s.file).c_str(), fresh_name(app / s.file).c_str(), FALSE)) return failed(s.file, "could not be written");
            }
            for (auto& s : steps) {
                if (s.what != '+') {
                    fs::create_directories((backup / s.file).parent_path(), ec);
                    if (!move(app / s.file, backup / s.file)) return failed(s.file, "could not be moved aside");
                }
                if (s.what != '-' && !move(fresh_name(app / s.file), app / s.file)) return failed(s.file, "could not be put in its place");
            }
            return true;
        };
        const bool ok = run();
        if (!ok && !undo(app, backup, steps)) return error + "; not everything could be put back yet, the rest is in " + utf8(backup.filename());
        if (note) note.done();
        if (ok) return {};
    }
    remove_replaced(app);
    return error;
}

}  // namespace x4host
