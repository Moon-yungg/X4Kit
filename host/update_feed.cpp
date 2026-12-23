#include "update_feed.h"

#include <algorithm>
#include <vector>

#include <nlohmann/json.hpp>

#include "x4/error.h"

namespace x4host {
namespace {

std::vector<std::uint64_t> parts_of(std::string_view v) {
    std::vector<std::uint64_t> parts{0};
    for (char c : v.substr(0, v.find_first_of("-+"))) {
        if (c == '.') parts.push_back(0);
        else if (c >= '0' && c <= '9') parts.back() = std::min<std::uint64_t>(parts.back() * 10 + static_cast<unsigned>(c - '0'), 1'000'000'000);
    }
    return parts;
}

std::string text_of(const nlohmann::json& feed, const char* key) {
    auto it = feed.find(key);
    return it != feed.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::uint64_t number_of(const nlohmann::json& feed, const char* key) {
    auto it = feed.find(key);
    return it != feed.end() && it->is_number_unsigned() ? it->get<std::uint64_t>() : 0;
}

bool is_release_address(std::string_view url) {
    return url.starts_with(kReleases) && url.size() < 1024 && url.find("..") == url.npos &&
           std::ranges::none_of(url, [](char c) { return static_cast<unsigned char>(c) <= ' ' || c == '\\'; });
}

}  // namespace

int compare_versions(std::string_view a, std::string_view b) {
    auto x = parts_of(a), y = parts_of(b);
    x.resize(std::max(x.size(), y.size()));
    y.resize(x.size());
    return x < y ? -1 : x == y ? 0 : 1;
}

bool is_update(const BuildInfo& installed, const BuildInfo& offered) {
    if (!installed.build || !offered.build) return false;
    const int version = compare_versions(offered.version, installed.version);
    return version > 0 || (version == 0 && offered.build > installed.build);
}

UpdateOffer parse_update_feed(std::string_view text, bool test) {
    if (text.size() > 256 * 1024) throw x4::Error("update feed: too large");
    const auto feed = nlohmann::json::parse(text, nullptr, false);
    if (!feed.is_object()) throw x4::Error("update feed: not a JSON object");
    UpdateOffer o;
    o.build = {text_of(feed, "version"), number_of(feed, "build")};
    if (o.build.version.empty() || o.build.version.size() > 32 || !o.build.build) throw x4::Error("update feed: no version");
    o.url = text_of(feed, "url");
    if (!is_release_address(o.url) && !(test && o.url.starts_with("file:///"))) throw x4::Error("update feed: the download is not one of X4Kit's releases");
    o.page = text_of(feed, "page");
    if (!is_release_address(o.page)) o.page.clear();
    o.sha256 = text_of(feed, "sha256");
    for (char& c : o.sha256)
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    if (o.sha256.size() != 64 || o.sha256.find_first_not_of("0123456789abcdef") != std::string::npos) throw x4::Error("update feed: bad sha256");
    o.size = number_of(feed, "size");
    if (!o.size || o.size > (1ull << 30)) throw x4::Error("update feed: bad size");  // (a release is about 50 MB)
    o.published = text_of(feed, "published").substr(0, 40);
    o.notes = text_of(feed, "notes");
    if (o.notes.size() > 16 * 1024) throw x4::Error("update feed: the notes are too long");
    return o;
}

}  // namespace x4host
