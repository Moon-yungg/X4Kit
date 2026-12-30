#include "x4/media.h"

#include <algorithm>
#include <charconv>
#include <map>
#include <set>

#include "x4/error.h"

namespace x4 {

namespace {

constexpr std::uint64_t kLargestText = 64'000'000;  // a file that names others; larger ones are none

const char* kind_of(std::string_view path) {
    const auto dot = path.rfind('.');
    if (dot == path.npos) return nullptr;
    const auto ext = path.substr(dot + 1);
    for (auto e : {"dds", "png", "jpg", "jpeg", "tga", "bmp"})
        if (ext == e) return "picture";
    if (ext == "gz") return path.find("textures/") != path.npos || path.find("/gui/") != path.npos || path.find("/fx/") != path.npos ? "picture" : nullptr;
    if (ext == "ogg" || ext == "wav") return "sound";
    if (ext == "mkv" || ext == "webm" || ext == "mp4") return "film";
    return nullptr;
}

// how files name each other: backslashes, any capitals, with or without the ending and the mod's own folder
std::string stem_of(std::string_view name, const std::string& own) {
    auto path = normalize_path(name);
    if (path.starts_with(own)) path.erase(0, own.size());
    const auto dot = path.rfind('.');
    if (dot != path.npos && path.find('/', dot) == path.npos) path.resize(dot);
    return path;
}

std::string utf8(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}

bool of(const FileRef& f, const Extension& project) { return f.owner == project.id; }

}  // namespace

std::vector<MediaFile> project_media(const GameFs& with, const GameFs& without, const Extension& project) {
    const std::string own = "extensions/" + normalize_path(project.dir) + "/", by_id = "extensions/" + normalize_path(project.id) + "/";
    std::vector<MediaFile> out;
    std::map<std::string, std::set<std::string>> named;  // stem -> the files naming it
    for (auto& [path, vf] : with.files()) {
        if (vf.base && of(*vf.base, project))
            if (const char* kind = kind_of(path)) {
                MediaFile m{kind, vf.path, vf.base->size, false, 0, {}};
                const auto* game = without.find(path);
                m.replaces = game && game->base;
                // voice-l044/page/id.ogg
                if (const auto at = path.find("voice-l"); at != path.npos && (at == 0 || path[at - 1] == '/')) std::from_chars(path.data() + at + 7, path.data() + path.size(), m.voice);
                out.push_back(std::move(m));
            }
        auto read = [&](const FileRef& f) {
            if (!of(f, project) || f.size > kLargestText || !(path.ends_with(".xml") || path.ends_with(".lua") || path.ends_with(".xpl") || path.ends_with(".html") || path.ends_with(".css") || path.ends_with(".js"))) return;
            const auto bytes = with.read(f);
            const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            for (std::size_t from = 0; from < text.size();) {
                const auto to = std::min(text.find_first_of("\"'<>\n", from), text.size());
                if (const auto word = text.substr(from, to - from); word.size() > 3 && word.size() < 400 && word.find_first_of("/\\") != word.npos) named[stem_of(word, own)].insert(vf.path);
                from = to + 1;
            }
        };
        if (vf.base) read(*vf.base);
        for (auto& p : vf.patches) read(p);
    }
    for (auto& m : out)
        for (auto& prefix : {own, by_id})
            if (const auto it = named.find(stem_of(m.path, prefix)); it != named.end()) {
                m.used_by.assign(it->second.begin(), it->second.end());
                break;
            }
    std::ranges::stable_sort(out, {}, [](auto& m) { return m.path; });
    return out;
}

void remove_media(const GameFs& with, const GameFs& without, const Extension& project, std::string_view path) {
    const auto all = project_media(with, without, project);
    if (std::ranges::none_of(all, [&](auto& m) { return m.path == path; })) throw Error("the mod has no such picture, recording or film: " + std::string(path.substr(0, 300)));
    const auto file = with.find(path)->base->loose;
    if (file.empty()) throw Error("it lies in a catalog of the mod: unpack the mod first");
    std::error_code ec;
    if (!std::filesystem::remove(file, ec) || ec) throw Error("could not remove " + utf8(file) + (ec ? ": " + ec.message() : ""));
    for (auto dir = file.parent_path(); dir != project.folder && dir.has_relative_path() && std::filesystem::is_empty(dir, ec) && !ec; dir = dir.parent_path())
        if (!std::filesystem::remove(dir, ec)) break;
}

}  // namespace x4
