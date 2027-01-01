#include "x4/film.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <optional>

#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/message.h"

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

namespace {

using Bytes = std::span<const std::uint8_t>;

std::uint64_t big(Bytes b, std::size_t at, int size) {
    if (at > b.size() || b.size() - at < static_cast<std::size_t>(size)) throw Error("film: the file ends too early");
    std::uint64_t v = 0;
    for (int i = 0; i < size; ++i) v = v << 8 | b[at + i];
    return v;
}

// --- MP4: boxes of a length, four letters and what they hold
template <class F>
void boxes(Bytes b, F&& f) {
    for (std::size_t at = 0; b.size() - at >= 8;) {
        std::uint64_t size = big(b, at, 4), head = 8;
        const std::string_view name(reinterpret_cast<const char*>(b.data()) + at + 4, 4);
        if (size == 1) size = big(b, at + 8, 8), head = 16;
        else if (size == 0) size = b.size() - at;
        if (size < head || size > b.size() - at) return;  // (cut off: what came before counts)
        f(name, b.subspan(at + head, size - head));
        at += size;
    }
}
Bytes box(Bytes in, std::initializer_list<std::string_view> way) {
    for (auto want : way) {
        std::optional<Bytes> found;
        boxes(in, [&](std::string_view name, Bytes inner) { if (name == want && !found) found = inner; });
        if (!found) return {};
        in = *found;
    }
    return in;
}

FilmFacts read_mp4(Bytes file) {
    FilmFacts out;
    out.mp4 = true;
    int tracks = 0;
    boxes(box(file, {"moov"}), [&](std::string_view name, Bytes track) {
        if (name != "trak" || ++tracks > 100) return;
        const auto media = box(track, {"mdia"}), handler = box(media, {"hdlr"}), kinds = box(media, {"minf", "stbl", "stsd"});
        if (handler.size() < 12 || kinds.size() < 16) return;
        const std::string_view type(reinterpret_cast<const char*>(handler.data()) + 8, 4);
        boxes(kinds.subspan(8), [&](std::string_view codec, Bytes entry) {
            if (type == "vide" && out.picture.empty()) {
                out.picture = codec == "avc1" || codec == "avc3" ? "h264" : codec;
                if (entry.size() < 78) return;
                out.width = static_cast<int>(big(entry, 24, 2)), out.height = static_cast<int>(big(entry, 26, 2));
                if (const auto c = box(entry.subspan(78), {"avcC"}); c.size() > 1) out.profile = c[1];
            } else if (type == "soun" && out.sound.empty()) {
                out.sound = codec == "mp4a" ? "aac" : codec;
            }
        });
    });
    return out;
}

// --- Matroska: elements of an id, a length and what they hold
struct Element {
    std::uint32_t id = 0;
    Bytes inner;
};
// a number whose first byte says by its leading zeros how long it is
std::optional<std::uint64_t> varying(Bytes b, std::size_t& at, bool keep_mark, bool* unknown = nullptr) {
    if (at >= b.size() || !b[at]) return std::nullopt;
    int size = 1;
    while (!(b[at] & (0x80 >> (size - 1)))) ++size;
    if (b.size() - at < static_cast<std::size_t>(size)) return std::nullopt;
    std::uint64_t v = big(b, at, size);
    const std::uint64_t mark = std::uint64_t(1) << (7 * size);
    if (unknown) *unknown = (v & (mark - 1)) == mark - 1;
    at += size;
    return keep_mark ? v : v & (mark - 1);
}
template <class F>
void elements(Bytes b, F&& f) {
    for (std::size_t at = 0; at < b.size();) {
        bool open = false;
        const auto id = varying(b, at, true);
        const auto size = id ? varying(b, at, false, &open) : std::nullopt;
        if (!size) return;
        const auto rest = b.size() - at;  // (a length left open or cut off: as far as the file goes)
        const auto take = open || *size > rest ? rest : static_cast<std::size_t>(*size);
        if (!f(Element{static_cast<std::uint32_t>(*id), b.subspan(at, take)})) return;
        at += take;
    }
}

FilmFacts read_mkv(Bytes file) {
    FilmFacts out;
    const auto number = [](Bytes b) { return b.size() > 4 ? 0 : static_cast<int>(big(b, 0, static_cast<int>(b.size())) & 0x7fffffff); };
    elements(file, [&](const Element& top) {
        if (top.id != 0x18538067) return true;  // Segment
        elements(top.inner, [&](const Element& part) {
            if (part.id != 0x1654AE6B) return true;  // Tracks
            elements(part.inner, [&](const Element& track) {
                if (track.id != 0xAE) return true;
                int type = 0, width = 0, height = 0, profile = 0;
                std::string codec;
                elements(track.inner, [&](const Element& e) {
                    if (e.id == 0x83) type = number(e.inner);
                    else if (e.id == 0x86) codec.assign(reinterpret_cast<const char*>(e.inner.data()), std::min<std::size_t>(e.inner.size(), 40));
                    else if (e.id == 0x63A2 && e.inner.size() > 1) profile = e.inner[1];
                    else if (e.id == 0xE0)
                        elements(e.inner, [&](const Element& v) {
                            if (v.id == 0xB0) width = number(v.inner);
                            else if (v.id == 0xBA) height = number(v.inner);
                            return true;
                        });
                    return true;
                });
                if (type == 1 && out.picture.empty()) {
                    out.picture = codec == "V_MPEG4/ISO/AVC" ? "h264" : codec, out.width = width, out.height = height;
                    if (out.picture == "h264") out.profile = profile;
                } else if (type == 2 && out.sound.empty()) {
                    out.sound = codec.starts_with("A_AAC") ? "aac" : codec;
                }
                return true;
            });
            return false;
        });
        return false;
    });
    return out;
}

constexpr std::string_view kFilms = "videos/";

std::string own_folder(const EntityStore& store) { return "extensions/" + normalize_path(store.project_dir()) + "/"; }

}  // namespace

FilmFacts read_film(Bytes file) {
    FilmFacts out;
    if (file.size() > 12 && !std::memcmp(file.data() + 4, "ftyp", 4)) out = read_mp4(file);
    else if (file.size() > 4 && big(file, 0, 4) == 0x1A45DFA3) out = read_mkv(file);
    if (out.picture.empty()) throw MessageError({L("That is no video X4Kit can read: take an .mp4 or .mkv."), {}});
    return out;
}

UiPictureFiles add_film(const EntityStore& store, std::string_view id, Bytes file) {
    if (store.project().empty()) throw Error("no project is open");
    if (id.empty() || id.size() > 100 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != id.npos) throw Error("a film's id has only a-z, 0-9 and _");
    const auto facts = read_film(file);
    // (Baseline, Main, High: 8 bits and 4:2:0, as the game's own)
    const bool plain = !facts.profile || facts.profile == 66 || facts.profile == 77 || facts.profile == 100;
    if (facts.picture != "h264" || !plain) throw MessageError({L("The game cannot show this video: its picture has to be H.264 with 8 bits, this one is %1."), {facts.picture == "h264" ? "H.264, 10 bit / 4:2:2" : facts.picture}});
    if (!facts.sound.empty() && facts.sound != "aac") throw MessageError({L("The sound of the video has to be AAC, this one is %1."), {facts.sound}});
    if (store.document(std::string(kFilmLibrary))->document_element().find_child_by_attribute("film", "id", std::string(id).c_str())) throw MessageError({L("There is a film of that name already."), {}});
    const auto folder = own_folder(store);
    const std::string scene = folder + "cutscenes/" + std::string(id) + ".xml";
    if (store.game().find(scene) || store.game().find(folder + std::string(kFilms) + std::string(id) + ".mkv")) throw MessageError({L("There is a film of that name already."), {}});
    UiPictureFiles out;
    out.file = std::string(kFilms) + std::string(id) + ".mkv";
    out.bytes.assign(file.begin(), file.end());
    // (as the scenes of the game's own starts are written)
    auto doc = std::make_unique<pugi::xml_document>();
    auto root = doc->append_child("cutscene");
    auto director = root.append_child("director");
    director.append_attribute("key") = std::string(id).c_str();
    auto around = root.append_child("environments");
    auto zone = around.append_child("environment_implicit");
    zone.append_attribute("name") = "scenezone", zone.append_attribute("zone") = "tzoneCluster_black2_Sector01_Zone_macro";
    auto group = around.append_child("object_group");
    group.append_attribute("name") = "testgroup";
    group.append_child("reference").append_attribute("object") = "playership";
    auto sequence = root.append_child("presentation").append_child("actions").append_child("sequence");
    sequence.append_attribute("name") = "DynamicSequence", sequence.append_attribute("start") = "0";
    auto shot = sequence.append_child("shot");
    shot.append_attribute("name") = "Movie1", shot.append_attribute("environment") = "scenezone", shot.append_attribute("duration") = "auto";
    shot.append_child("video").append_attribute("name") = ("extensions/" + store.project_dir() + "/" + std::string(kFilms) + std::string(id)).c_str();
    auto camera = shot.append_child("camera_follow");
    camera.append_attribute("reference") = "playership", camera.append_attribute("orient_to") = "object", camera.append_attribute("interpolation") = "smooth";
    out.documents[scene] = std::move(doc);
    return out;
}

bool own_film(const EntityStore& store, std::string_view file) {
    const auto path = normalize_path(file);
    if (store.project().empty() || !path.starts_with(kFilms) || !path.ends_with(".mkv")) return false;
    const auto id = path.substr(kFilms.size(), path.size() - kFilms.size() - 4);
    const auto* scene = store.game().find(own_folder(store) + "cutscenes/" + id + ".xml");
    if (!scene || !scene->base || scene->base->loose.empty()) return false;
    const auto doc = store.document(scene->path);
    return normalize_path(doc->select_node("//shot/video/@name").attribute().value()) == own_folder(store) + path.substr(0, path.size() - 4);
}

UiPictureFiles remove_film(const EntityStore& store, std::string_view file) {
    if (!own_film(store, file)) throw Error("the mod has no such film: " + std::string(file.substr(0, 200)));
    UiPictureFiles out;
    const auto path = normalize_path(file);
    out.file = path;
    out.documents[own_folder(store) + "cutscenes/" + path.substr(kFilms.size(), path.size() - kFilms.size() - 4) + ".xml"] = nullptr;
    return out;
}

}  // namespace x4
