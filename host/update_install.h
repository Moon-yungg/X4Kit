#pragma once
// An unpacked release put over X4Kit's folder (host/updater.cpp); no window, so that the unit tests can run it
#include <filesystem>
#include <string>

namespace x4host {

// `staged` copied over `app`. Each file it replaces first moves into a folder beside it (Windows lets a running exe and
// its DLLs be renamed, not overwritten), as do the page's files (web/) the release has no more. On the first failure all
// of it is undone. "" or what failed. A note in that folder says that it is under way.
std::string install_update(const std::filesystem::path& staged, const std::filesystem::path& app);

// undoes an install that was cut short (power gone, process ended). Failed: some files are still in their folder alone, or
// another X4Kit installs at this moment
enum class Repair { Nothing, Undone, Failed };
Repair repair_install(const std::filesystem::path& app);

// the folders the replaced files went to, but none of an install that did not finish; one whose x4kit-cli still runs (an
// AI program's) stays until the next time
void remove_replaced(const std::filesystem::path& app);

}  // namespace x4host
