#include "update_install.h"

#include <windows.h>

#include <format>
#include <set>
#include <vector>

namespace fs = std::filesystem;

namespace x4host {
namespace {

constexpr const wchar_t* kReplaced = L".x4kit-replaced-";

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

}  // namespace

void remove_replaced(const fs::path& app) {
    std::error_code ec;
    std::vector<fs::path> old;
    for (auto it = fs::directory_iterator(app, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->is_directory(ec) && it->path().filename().wstring().starts_with(kReplaced)) old.push_back(it->path());
    for (auto& p : old) fs::remove_all(p, ec);
}

std::string install_update(const fs::path& staged, const fs::path& app) {
    std::error_code ec;
    const auto files = files_below(staged, ec);
    if (ec || files.empty()) return "the unpacked update could not be read";
    remove_replaced(app);
    fs::path backup;
    for (int n = 1; n < 100 && (backup.empty() || fs::exists(backup, ec)); ++n) backup = app / (kReplaced + std::to_wstring(n));

    std::vector<fs::path> moved, written;
    std::string error;
    auto failed = [&](const fs::path& rel, const char* what) {
        const auto code = GetLastError();  // (before anything else resets it)
        error = std::format("{} {} (error {})", utf8(rel), what, code);
        return false;
    };
    auto aside = [&](const fs::path& rel) {
        if (!fs::exists(app / rel, ec)) return true;
        fs::create_directories((backup / rel).parent_path(), ec);
        if (!MoveFileExW((app / rel).c_str(), (backup / rel).c_str(), MOVEFILE_REPLACE_EXISTING)) return failed(rel, "could not be moved aside");
        moved.push_back(rel);
        return true;
    };
    auto put = [&](const fs::path& rel) {
        fs::create_directories((app / rel).parent_path(), ec);
        written.push_back(rel);  // (also a copy cut short has to go again)
        return CopyFileW((staged / rel).c_str(), (app / rel).c_str(), FALSE) || failed(rel, "could not be written");
    };
    const std::set<fs::path> fresh(files.begin(), files.end());
    for (auto& rel : files_below(app / "web", ec))  // (their names change with every build: they would pile up)
        if (error.empty() && !fresh.contains("web" / rel)) aside("web" / rel);
    for (auto& rel : files)
        if (!error.empty() || !aside(rel) || !put(rel)) break;
    if (error.empty()) return {};
    for (auto& rel : written) DeleteFileW((app / rel).c_str());
    for (auto& rel : moved) MoveFileExW((backup / rel).c_str(), (app / rel).c_str(), MOVEFILE_REPLACE_EXISTING);
    remove_replaced(app);
    return error;
}

}  // namespace x4host
