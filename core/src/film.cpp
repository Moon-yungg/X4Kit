#include "x4/film.h"

#include <map>

#include "x4/catalog.h"
#include "x4/error.h"

namespace x4 {

XmlDoc film_library(const GameFs& fs) {
    std::map<std::string, std::string> names;
    if (fs.find("libraries/gamestarts.xml")) {
        const auto starts = fs.merge_xml("libraries/gamestarts.xml").doc;
        for (auto s : starts->document_element().children("gamestart"))
            if (std::string ref = s.child("cutscene").attribute("ref").value(); !ref.empty()) names.emplace(ref, s.attribute("name").value());
    }
    XmlDoc out = std::make_unique<pugi::xml_document>();
    auto root = out->append_child("films");
    std::map<std::string, bool> known;
    const auto folder = [&](const std::string& prefix) {
        const auto& files = fs.files();
        for (auto it = files.lower_bound(prefix); it != files.end() && it->first.starts_with(prefix); ++it) {
            const std::string_view file = std::string_view(it->first).substr(prefix.size());
            if (!file.ends_with(".xml") || file.find('/') != file.npos) continue;
            try {
                const auto scene = fs.merge_xml(it->first).doc;
                const std::string video = scene->select_node("//shot/video/@name").attribute().value();
                std::string key = scene->select_node("//director/@key").attribute().value();
                if (key.empty()) key = file.substr(0, file.size() - 4);
                if (video.empty() || !known.emplace(key, true).second) continue;
                auto film = root.append_child("film");
                film.append_attribute("id") = key.c_str();
                film.append_attribute("video") = video.c_str();
                if (auto n = names.find(key); n != names.end()) film.append_attribute("name") = n->second.c_str();
            } catch (const Error&) {
                // a scene that does not read is no film to choose
            }
        }
    };
    folder("cutscenes/");
    for (auto& e : fs.load_order()) folder(normalize_path("extensions/" + e.dir + "/cutscenes/"));
    return out;
}

std::filesystem::path film_file(const GameFs& fs, std::string_view video) {
    const auto path = normalize_path(video) + ".mkv";
    if (path.find("..") != path.npos || path.find(':') != path.npos) return {};
    if (auto* f = fs.find(path); f && f->base && !f->base->loose.empty()) return f->base->loose;
    // (the game's own films lie beside its catalogs, where GameFs does not look)
    if (!path.starts_with("videos/") && !path.starts_with("extensions/")) return {};
    std::error_code ec;
    const auto file = fs.game_folder() / std::filesystem::path(std::u8string(path.begin(), path.end()));
    return std::filesystem::is_regular_file(file, ec) ? file : std::filesystem::path();
}

}  // namespace x4
