#include "x4/files.h"

#include <algorithm>
#include <atomic>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include <thread>
#endif

#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/message.h"

namespace x4 {
namespace {

std::string utf8_of(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

#ifndef _WIN32
// the few calls of Windows this file is written with, as Linux does them (the codes are errno's)
using DWORD = unsigned long;
constexpr DWORD ERROR_SHARING_VIOLATION = EBUSY, ERROR_LOCK_VIOLATION = ETXTBSY, ERROR_USER_MAPPED_FILE = ETXTBSY;
DWORD GetLastError() { return static_cast<DWORD>(errno); }
void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
#endif

std::string reason(DWORD code) {
    auto text = std::system_category().message(static_cast<int>(code));
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ' || text.back() == '.')) text.pop_back();
    return text;
}

bool in_use(DWORD code) {
#ifdef _WIN32
    if (code == ERROR_ACCESS_DENIED) return true;  // (a scanner's hold looks like this; on Linux it is a matter of rights and stays)
#endif
    return code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION || code == ERROR_USER_MAPPED_FILE;
}

// what holds a file for a moment (a virus scanner, a search index) lets go of it again: tried for about a second
template <class F>
DWORD patiently(F&& f) {
    DWORD code = 0;
    for (int i = 0; i < 12; ++i) {
        if (i) Sleep(static_cast<DWORD>(15 * i));
        if (f()) return 0;
        code = GetLastError();
        if (!in_use(code)) break;
    }
    return code;
}

[[noreturn]] void refuse(const std::filesystem::path& file, DWORD code) {
    if (code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION || code == ERROR_USER_MAPPED_FILE)
        throw MessageError({L("%1 is open in another program: close it there and try again."), {utf8_of(file)}});
    throw Error("cannot write " + utf8_of(file) + ": " + reason(code));
}

// a file that is there and could not be replaced: found out before anything is changed
void check_replaceable(const std::filesystem::path& file) {
#ifndef _WIN32
    struct stat s{};
    if (stat(file.c_str(), &s) != 0) return;
    if (S_ISDIR(s.st_mode)) throw Error("cannot write " + utf8_of(file) + ": a folder of that name is there");
    // (replacing asks only for rights to the folder: a file somebody protected would go all the same)
    if (!(s.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) || access(file.c_str(), W_OK) != 0)
        throw MessageError({L("%1 is write-protected: X4Kit does not change it."), {utf8_of(file)}});
#else
    const DWORD attributes = GetFileAttributesW(file.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return;
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) throw Error("cannot write " + utf8_of(file) + ": a folder of that name is there");
    if (attributes & FILE_ATTRIBUTE_READONLY)
        throw MessageError({L("%1 is write-protected: X4Kit does not change it."), {utf8_of(file)}});
    const DWORD code = patiently([&] {
        const HANDLE h = CreateFileW(file.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        CloseHandle(h);
        return true;
    });
    if (code) refuse(file, code);
#endif
}

#ifdef _WIN32
// the bytes into a new file, on the disk when it returns; 0 or the error
DWORD write_new(const std::filesystem::path& beside, const std::filesystem::path&, std::string_view bytes) {
    HANDLE h = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD code = 0;
    while (!bytes.empty() && !code) {
        DWORD wrote = 0;
        const auto part = static_cast<DWORD>(std::min<std::size_t>(bytes.size(), 1u << 26));
        if (!WriteFile(h, bytes.data(), part, &wrote, nullptr)) code = GetLastError();
        else if (!wrote) code = ERROR_DISK_FULL;
        bytes.remove_prefix(wrote);
    }
    if (!code && !FlushFileBuffers(h)) code = GetLastError();
    if (!CloseHandle(h) && !code) code = GetLastError();
    return code;
}
bool put_in_place(const std::filesystem::path& from, const std::filesystem::path& to) { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0; }
bool move_folder(const std::filesystem::path& from, const std::filesystem::path& to) { return MoveFileExW(from.c_str(), to.c_str(), 0) != 0; }
bool delete_file(const std::filesystem::path& file) { return DeleteFileW(file.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND; }
unsigned long process_id() { return GetCurrentProcessId(); }
#else
DWORD write_new(const std::filesystem::path& beside, const std::filesystem::path& instead_of, std::string_view bytes) {
    struct stat s{};
    const bool there = stat(instead_of.c_str(), &s) == 0;
    const int f = open(beside.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (f < 0) return GetLastError();
    DWORD code = 0;
    if (there) (void)!fchmod(f, s.st_mode & 07777);  // (the rights of the file it takes the place of)
    while (!bytes.empty() && !code) {
        const auto wrote = write(f, bytes.data(), std::min<std::size_t>(bytes.size(), 1u << 26));
        if (wrote > 0) bytes.remove_prefix(static_cast<std::size_t>(wrote));
        else if (wrote == 0) code = ENOSPC;
        else if (errno != EINTR) code = GetLastError();
    }
    if (!code && fsync(f) != 0) code = GetLastError();
    if (close(f) != 0 && !code) code = GetLastError();
    return code;
}
bool put_in_place(const std::filesystem::path& from, const std::filesystem::path& to) { return rename(from.c_str(), to.c_str()) == 0; }
bool move_folder(const std::filesystem::path& from, const std::filesystem::path& to) { return rename(from.c_str(), to.c_str()) == 0; }
bool delete_file(const std::filesystem::path& file) { return unlink(file.c_str()) == 0 || errno == ENOENT || errno == ENOTDIR; }
unsigned long process_id() { return static_cast<unsigned long>(getpid()); }
#endif

// a link is written through, not replaced by a file
std::filesystem::path target_of(const std::filesystem::path& file) {
    std::error_code ec;
    if (!std::filesystem::is_symlink(file, ec)) return file;
    auto to = std::filesystem::weakly_canonical(file, ec);
    return ec ? file : to;
}

std::string_view as_text(std::span<const std::uint8_t> b) { return {reinterpret_cast<const char*>(b.data()), b.size()}; }

}  // namespace

std::filesystem::path name_beside(const std::filesystem::path& path) {
    static std::atomic<unsigned> count = 0;
    return path.parent_path() / (".x4kit-" + std::to_string(process_id()) + "-" + std::to_string(++count));
}

FileSet::~FileSet() {
    std::error_code ec;
    for (auto& c : changes_)
        if (!c.beside.empty()) std::filesystem::remove(c.beside, ec);
    for (auto it = made_.rbegin(); it != made_.rend(); ++it) std::filesystem::remove(*it, ec);  // (only empty ones go)
}

void FileSet::write(const std::filesystem::path& to, std::string_view bytes) {
    const auto file = target_of(to);
    if (const auto folder = file.parent_path(); !folder.empty()) {
        std::error_code ec;
        std::vector<std::filesystem::path> missing;
        for (auto p = folder; !p.empty() && !std::filesystem::exists(p, ec) && p != p.parent_path(); p = p.parent_path()) missing.push_back(p);
        std::filesystem::create_directories(folder, ec);
        if (ec) throw Error("cannot make the folder " + utf8_of(folder) + ": " + reason(static_cast<DWORD>(ec.value())));
        made_.insert(made_.end(), missing.rbegin(), missing.rend());
    }
    check_replaceable(file);
    changes_.push_back({file, name_beside(file)});
    const auto& beside = changes_.back().beside;
    if (const DWORD code = write_new(beside, file, bytes)) refuse(file, code);
}

void FileSet::write(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) { write(file, as_text(bytes)); }

void FileSet::remove(const std::filesystem::path& file) {
    check_replaceable(file);
    changes_.push_back({file, {}});
}

void FileSet::commit() {
    for (auto& c : changes_) {
        if (c.beside.empty()) {
            const DWORD code = patiently([&] { return delete_file(c.file); });
            if (code) refuse(c.file, code);
            continue;
        }
        if (const DWORD code = patiently([&] { return put_in_place(c.beside, c.file); })) refuse(c.file, code);
        c.beside.clear();
    }
    changes_.clear();
    made_.clear();
}

void write_file(const std::filesystem::path& file, std::string_view bytes) {
    FileSet one;
    one.write(file, bytes);
    one.commit();
}

void write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) { write_file(file, as_text(bytes)); }

namespace {

// one part of a path: neither a way out nor a name Windows reads as something else ("nul", "a:b", "..  ")
bool plain_part(std::string_view s) {
    if (s.empty() || s.find_first_not_of(". ") == s.npos) return false;
    if (std::any_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 32 || c == ':' || c == '/' || c == '\\'; })) return false;
    std::string stem(s.substr(0, s.find('.')));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    for (auto& c : stem)
        if (c >= 'A' && c <= 'Z') c += 32;
    for (auto device : {"con", "prn", "aux", "nul", "conin$", "conout$"})
        if (stem == device) return false;
    return !(stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '1' && stem[3] <= '9');
}

}  // namespace

std::filesystem::path safe_relative(std::string_view text) {
    auto bad = [&] { return Error("bad path '" + std::string(text.substr(0, 200)) + "': it does not stay in its folder, or Windows cannot have such a file"); };
    if (text.empty() || text.front() == '/' || text.front() == '\\') throw bad();
    std::filesystem::path out;
    for (std::size_t i = 0; i <= text.size();) {
        const auto end = std::min(text.find_first_of("/\\", i), text.size());
        const auto part = text.substr(i, end - i);
        i = end + 1;
        if (part.empty() || part == ".") continue;
        if (!plain_part(part)) throw bad();
        out /= utf8_path(part);
    }
    if (out.empty()) throw bad();
    return out;
}

std::filesystem::path in_folder(const std::filesystem::path& folder, const std::filesystem::path& rel) {
#ifdef _WIN32
    return folder / rel;
#else
    std::error_code ec;
    if (std::filesystem::exists(folder / rel, ec)) return folder / rel;
    auto low = [](std::string s) {
        for (auto& c : s)
            if (c >= 'A' && c <= 'Z') c += 32;
        return s;
    };
    auto at = folder;
    for (auto part = rel.begin(); part != rel.end(); ++part) {
        auto next = at / *part;
        if (!std::filesystem::exists(next, ec)) {
            const auto want = low(part->native());
            for (auto it = std::filesystem::directory_iterator(at, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
                if (low(it->path().filename().native()) == want) {
                    next = it->path();
                    break;
                }
        }
        at = std::move(next);
    }
    return at;
#endif
}

bool is_folder_name(std::string_view s) {
    return s.size() <= 100 && plain_part(s) && s.find_first_of("<>\"|?*") == s.npos && s.back() != '.' && s.back() != ' ' && s.front() != ' ';
}

bool is_inside(const std::filesystem::path& inner, const std::filesystem::path& outer) {
    std::error_code ec;
    const auto o = std::filesystem::weakly_canonical(std::filesystem::absolute(outer, ec), ec);
#ifdef _WIN32
    auto low = [](std::wstring s) {
        CharLowerBuffW(s.data(), static_cast<DWORD>(s.size()));
        return s;
    };
#else
    auto low = [](const std::string& s) { return s; };  // ("Mod" and "mod" are two folders)
#endif
    const auto want = low((o.has_filename() ? o : o.parent_path()).native());
    for (auto p = std::filesystem::weakly_canonical(std::filesystem::absolute(inner, ec), ec);; p = p.parent_path()) {
        if (low(p.native()) == want) return true;
        if (p == p.parent_path()) return false;
    }
}

void replace_folder(const std::filesystem::path& made, const std::filesystem::path& dest) {
    auto move = [](const std::filesystem::path& from, const std::filesystem::path& to) {
        return patiently([&] { return move_folder(from, to); });
    };
    std::error_code ec;
    const bool there = std::filesystem::exists(dest, ec);
    const auto old = name_beside(dest);
    if (there)
        if (const DWORD code = move(dest, old)) {
            if (in_use(code)) throw MessageError({L("%1 is in use: close the game and every program that has a file of it open, then try again."), {utf8_of(dest)}});
            refuse(dest, code);
        }
    if (const DWORD code = move(made, dest)) {
        if (there) move(old, dest);
        refuse(dest, code);
    }
    if (there) std::filesystem::remove_all(old, ec);
}

std::vector<std::filesystem::path> files_below(const std::filesystem::path& folder, const std::function<bool(const std::filesystem::path&)>& skip) {
    std::vector<std::filesystem::path> out;
    std::filesystem::path at = folder;
    try {
        for (auto it = std::filesystem::recursive_directory_iterator(folder); it != std::filesystem::recursive_directory_iterator(); ++it) {
            at = it->path();
            if (skip && skip(at)) {
                if (it->is_directory()) it.disable_recursion_pending();
            } else if (it->is_regular_file()) out.push_back(at);
        }
    } catch (const std::filesystem::filesystem_error& e) {
        throw Error("cannot read " + utf8_of(at) + ": " + reason(static_cast<DWORD>(e.code().value())));
    }
    return out;
}

}  // namespace x4
