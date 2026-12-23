#pragma once
// X4Kit's own updates: the release feed (latest.json, written by scripts/deploy.py beside X4Kit.zip) and whether it
// offers something newer than the running build. Pure logic; the download is host/updater.cpp. As CDKit's
// (core/src/update_check.cpp there). docs/RELEASING.md
#include <cstdint>
#include <string>
#include <string_view>

namespace x4host {

struct BuildInfo {
    std::string version;      // "0.9.0", CMake's project version
    std::uint64_t build = 0;  // the release's running number; 0: a build of one's own, which never updates itself
};

struct UpdateOffer {
    BuildInfo build;
    std::string published;  // ISO 8601
    std::string url;        // the zip
    std::string page;       // the release's page, or empty
    std::string sha256;     // lower-case hex of the zip
    std::uint64_t size = 0;
    std::string notes;
};

// where releases come from: a feed pointing anywhere else is refused
inline constexpr std::string_view kReleases = "https://github.com/Moon-yungg/X4Kit-Releases/releases/";

int compare_versions(std::string_view a, std::string_view b);  // "0.10.1" > "0.9"; a missing part counts as 0

// a release behind the offered one; a lower version with a higher number is a feed set back, no update
bool is_update(const BuildInfo& installed, const BuildInfo& offered);

// throws x4::Error on anything off. `test`: a feed from a local file, whose zip may be one, too
UpdateOffer parse_update_feed(std::string_view text, bool test = false);

}  // namespace x4host
