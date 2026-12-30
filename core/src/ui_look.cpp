// Colours of single places and pictures of the interface (docs/formats/ui.md)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>

#include "project_text.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/files.h"
#include "x4/icons.h"
#include "x4/sound_file.h"
#include "x4/ui.h"

namespace x4 {
namespace {

constexpr const char* kColours = "libraries/colors.xml";
constexpr const char* kIcons = "libraries/icons.xml";
constexpr const char* kFolder = "assets/textures/ui/x4kit/";  // in the project: pictures X4Kit made
constexpr std::uint32_t kMaxSide = 1024;

DocumentSource documents_of(const EntityStore& store) {
    return [&store](const std::string& path, bool with) { return store.document(path, with); };
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

bool simple_name(std::string_view s) {
    return !s.empty() && s.size() <= 100 && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

// icon names are matched without case; the first of a name counts (IconIndex)
pugi::xml_node icon_row(const pugi::xml_document& icons, std::string_view name) {
    const std::string key = lower(name);
    return icons.document_element().find_child([&](const pugi::xml_node& n) {
        return std::string_view(n.name()) == "icon" && lower(n.attribute("name").value()) == key;
    });
}

std::string own_file_of(std::string_view name) { return kFolder + lower(name) + ".gz"; }

// 32 bits uncompressed, one level, as the game's own small interface pictures are (docs/formats/texture.md, "Icons")
std::vector<std::uint8_t> interface_texture(const Image& img) {
    std::vector<std::uint8_t> dds;
    dds.reserve(128 + img.rgba.size());
    auto u32 = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) dds.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    };
    dds.insert(dds.end(), {'D', 'D', 'S', ' '});
    u32(124), u32(0x100f), u32(img.height), u32(img.width), u32(img.width * 4), u32(0), u32(1);
    for (int i = 0; i < 11; ++i) u32(0);
    u32(32), u32(0x41), u32(0), u32(32), u32(0xff0000), u32(0xff00), u32(0xff), u32(0xff000000);
    u32(0x1000), u32(0), u32(0), u32(0), u32(0);
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) dds.insert(dds.end(), {img.rgba[i + 2], img.rgba[i + 1], img.rgba[i], img.rgba[i + 3]});
    return gzip(dds);
}

// the whole picture inside width x height, the rest clear: the interface would stretch another shape
Image fitted(const Image& img, std::uint32_t width, std::uint32_t height) {
    const double scale = std::min(double(width) / img.width, double(height) / img.height);
    const auto w = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(img.width * scale)), 1, width);
    const auto h = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::lround(img.height * scale)), 1, height);
    const Image small = resample(img, w, h);
    Image out{width, height, std::vector<std::uint8_t>(std::size_t(width) * height * 4)};
    const std::size_t left = (width - w) / 2, top = (height - h) / 2;
    for (std::size_t y = 0; y < h; ++y)
        std::copy_n(small.rgba.begin() + static_cast<std::ptrdiff_t>(y * w * 4), w * 4,
                    out.rgba.begin() + static_cast<std::ptrdiff_t>(((top + y) * width + left) * 4));
    return out;
}

}  // namespace

// --- colours -------------------------------------------------------------------------------------------------------------

EditedFiles own_place_colour(const EntityStore& store, std::string_view place, const UiColour& c) {
    for (int v : {c.r, c.g, c.b, c.a})
        if (v < 0 || v > 255) throw Error("a colour's parts go from 0 to 255");
    if (!(c.glow >= 0 && c.glow <= 1)) throw Error("glow goes from 0 to 1");
    EditedFiles files;
    auto& doc = editable_document(files, documents_of(store), kColours);
    auto root = doc.document_element();
    auto colours = root.child("colors"), mappings = root.child("mappings");
    auto row = mappings.find_child_by_attribute("mapping", "id", std::string(place).c_str());
    if (!row) throw MessageError({L("The interface has no place %1."), {std::string(place)}});
    const std::string own = std::string(place) + "_own";
    auto colour = colours.find_child_by_attribute("color", "id", own.c_str());
    // (another place may have been given this colour since: then both keep it, which the page shows)
    if (!colour) {
        colour = colours.append_child("color");
        colour.append_attribute("id") = own.c_str();
    }
    auto set = [&](const char* name, const std::string& value) {
        auto a = colour.attribute(name);
        (a ? a : colour.append_attribute(name)).set_value(value.c_str());
    };
    set("r", std::to_string(c.r));
    set("g", std::to_string(c.g));
    set("b", std::to_string(c.b));
    set("a", std::to_string(c.a));
    char glow[16];
    std::snprintf(glow, sizeof glow, "%.4g", c.glow);
    if (c.glow > 0) set("glow", glow);
    else colour.remove_attribute("glow");
    row.attribute("ref").set_value(own.c_str());
    return files;
}

void release_colour(pugi::xml_document& colours, const pugi::xml_document& game, std::string_view colour) {
    const std::string id(colour);
    const auto before = game.document_element().child("mappings");
    if (game.document_element().child("colors").find_child_by_attribute("color", "id", id.c_str()))
        throw MessageError({L("%1 is a colour of the game: other mods may need it. Change it instead."), {id}});
    for (auto m : colours.document_element().child("mappings").children("mapping")) {
        if (id != m.attribute("ref").value()) continue;
        const auto old = before.find_child_by_attribute("mapping", "id", m.attribute("id").value());
        if (old) m.attribute("ref").set_value(old.attribute("ref").value());
    }
}

// --- pictures ------------------------------------------------------------------------------------------------------------

std::vector<UiPicture> ui_pictures(const EntityStore& store) {
    const auto now = store.document(kIcons), before = store.document(kIcons, false);
    const auto index = IconIndex::build(*now, [&](const std::string& p) { return store.exists(p); });
    const std::string own = "extensions/" + normalize_path(store.project_dir()) + "/" + kFolder;
    std::set<std::string> game_names;
    for (auto n : before->document_element().children("icon")) game_names.insert(lower(n.attribute("name").value()));
    std::map<std::string, UiPicture> out;
    auto add = [&](const std::string& name) {
        const std::string key = lower(name);
        if (out.contains(key)) return;
        const auto m = index.find(name);
        if (m.file.empty()) return;
        UiPicture p{.name = name, .file = m.file, .width = m.entry->width, .height = m.entry->height};
        if (!store.project().empty() && m.file.starts_with(own)) {
            const auto game = IconIndex::build(*before, [&](const std::string& f) { return store.base().find(f) != nullptr; }).find(name);
            (game.file.empty() ? p.added : p.replaced) = true;
        }
        out.emplace(key, std::move(p));
    };
    std::vector<const IconEntry*> patterns;
    for (auto& e : index.entries()) {
        if (e.wildcard) patterns.push_back(&e);
        else if (!e.texture.empty()) add(e.name);
    }
    // a pattern ("ship_*" -> assets/.../ships/*.tga) stands for every file in its folder
    struct Folder {
        std::string head, tail, before, after;
    };
    std::vector<Folder> folders;
    for (auto* e : patterns) {
        const std::string name = lower(e->name);
        std::string path = normalize_path(e->texture);
        path.resize(std::min(path.size(), path.rfind('.')));
        const auto star = path.find('*'), at = name.find('*');
        // ("*" alone would name every paint by its bare file name, and logos\*.* the player's own files)
        if (star == path.npos || name == "*") continue;
        folders.push_back({name.substr(0, at), name.substr(at + 1), path.substr(0, star), path.substr(star + 1)});
    }
    for (auto& [path, vf] : store.game().files()) {
        const bool gz = path.ends_with(".gz");
        if (!gz && !path.ends_with(".dds")) continue;
        const std::string stem = path.substr(0, path.rfind('.'));
        for (auto& f : folders) {
            if (stem.size() <= f.before.size() + f.after.size() || !stem.starts_with(f.before) || !stem.ends_with(f.after)) continue;
            const auto part = stem.substr(f.before.size(), stem.size() - f.before.size() - f.after.size());
            if (part.find('/') == part.npos) add(f.head + part + f.tail);
        }
    }
    std::vector<UiPicture> list;
    for (auto& [key, p] : out) list.push_back(std::move(p));
    return list;
}

UiPictureFiles replace_picture(const EntityStore& store, std::string_view name, const Image& picture, std::string_view like) {
    if (store.project().empty()) throw Error("no project is open");
    if (!simple_name(name)) throw MessageError({L("A picture's name may only have letters, digits and _: %1"), {std::string(name)}});
    if (!picture.width || !picture.height) throw Error("an empty picture");
    UiPictureFiles out;
    const auto now = store.document(kIcons);
    const auto index = IconIndex::build(*now, [&](const std::string& p) { return store.exists(p); });
    const auto shown = index.find(name);
    // an entry of states ("active", "inactive") is no picture itself: the one it names is
    const std::string target = shown.entry && !shown.entry->wildcard ? shown.entry->name : std::string(name);
    if (!simple_name(target)) throw Error("bad icon name: " + target);
    std::uint32_t width = 256, height = 256;  // of the texture
    const auto model = shown.file.empty() && !like.empty() ? index.find(like) : shown;
    if (!model.file.empty()) try {
            auto bytes = read_whole(store.game(), model.file);
            const auto was = dds_info(is_gzip(bytes) ? gunzip(bytes) : bytes);
            width = std::clamp<std::uint32_t>(was.width, 1, kMaxSide);
            height = std::clamp<std::uint32_t>(was.height, 1, kMaxSide);
        } catch (const Error&) {
            // (an unreadable picture is just the one to replace)
        }
    out.file = own_file_of(target);
    out.bytes = interface_texture(fitted(picture, width, height));
    auto& icons = editable_document(out.documents, documents_of(store), kIcons);
    auto row = icon_row(icons, target);
    // behind a pattern that covers the name ("ship_*") the game would pass it over: it goes to the front
    const bool covered = shown.entry && shown.entry->wildcard;
    if (covered && row) row.parent().remove_child(row), row = {};
    if (!row) {
        row = covered ? icons.document_element().prepend_child("icon") : icons.document_element().append_child("icon");
        row.append_attribute("name") = target.c_str();
        row.append_attribute("texture") = "";
        row.append_attribute("height") = model.entry && model.entry->height ? model.entry->height : height;
        row.append_attribute("width") = model.entry && model.entry->width ? model.entry->width : width;
    }
    std::string texture = "extensions/" + store.project_dir() + "/" + out.file.substr(0, out.file.size() - 3) + ".tga";
    std::replace(texture.begin(), texture.end(), '/', '\\');  // (as the game's own entries are written)
    row.attribute("texture").set_value(texture.c_str());
    return out;
}

UiPictureFiles reset_picture(const EntityStore& store, std::string_view name) {
    UiPictureFiles out;
    const auto before = icon_row(*store.document(kIcons, false), name);
    auto& icons = editable_document(out.documents, documents_of(store), kIcons);
    auto row = icon_row(icons, name);
    const std::string own = "extensions/" + normalize_path(store.project_dir()) + "/" + own_file_of(name);
    std::string texture = normalize_path(row.attribute("texture").value());
    texture = texture.substr(0, texture.rfind('.')) + ".gz";
    if (!row || texture != own) throw MessageError({L("Your mod has no picture of its own for %1."), {std::string(name)}});
    if (before) row.attribute("texture").set_value(before.attribute("texture").value());
    else row.parent().remove_child(row);
    out.file = own_file_of(name);
    return out;
}

void write_picture(const GameFs& base, const std::filesystem::path& project, const UiPictureFiles& files) {
    const auto disk = in_folder(project, utf8_path(files.file));
    FileSet set;  // the file goes with its entry: one without the other would show nothing
    if (!files.bytes.empty()) set.write(disk, files.bytes);
    else set.remove(disk);
    write_project_files(base, project, files.documents, &set);
    if (!files.bytes.empty()) return;
    std::error_code ec;
    for (auto p = disk.parent_path(); p != project && p.has_relative_path(); p = p.parent_path())
        if (!std::filesystem::remove(p, ec)) break;  // (only when empty)
}

// --- music ---------------------------------------------------------------------------------------------------------------

namespace {

constexpr const char* kSounds = "libraries/sound_library.xml";
constexpr const char* kMusicFolder = "music/x4kit/";

// the file a sound plays, where that is one add_music made; empty: another's
std::string own_music_file(const EntityStore& store, const pugi::xml_node& sound) {
    const std::string at = "extensions/" + normalize_path(store.project_dir()) + "/", start = normalize_path(sound.child("sample").attribute("start").value());
    if (store.project().empty() || !start.starts_with(at + kMusicFolder)) return {};
    for (const char* ending : {".ogg", ".wav"})
        if (store.exists(start + ending)) return start.substr(at.size()) + ending;
    return {};
}

}  // namespace

std::vector<OwnMusic> own_music(const EntityStore& store) {
    std::vector<OwnMusic> out;
    if (!store.exists(kSounds)) return out;
    for (auto s : store.document(kSounds)->document_element().children("sound"))
        if (auto file = own_music_file(store, s); !file.empty()) out.push_back({s.attribute("id").value(), s.attribute("description").value(), std::move(file)});
    return out;
}

UiPictureFiles add_music(const EntityStore& store, std::string_view id, std::string_view name, std::span<const std::uint8_t> sound) {
    if (store.project().empty()) throw Error("no project is open");
    if (!simple_name(id) || !id.starts_with("music_")) throw Error("an id of music is music_ and letters, digits or _");
    const std::string ending = music_ending(sound);
    UiPictureFiles out;
    auto& library = editable_document(out.documents, documents_of(store), kSounds);
    auto root = library.document_element();
    if (root.find_child_by_attribute("sound", "id", std::string(id).c_str())) throw MessageError({L("There is a sound of that name already."), {}});
    out.file = kMusicFolder + lower(id) + ending;
    out.bytes.assign(sound.begin(), sound.end());
    // (as the library writes a cluster's music: over and over, quieter than speech, faded in and out)
    auto row = root.append_child("sound");
    row.append_attribute("id") = std::string(id).c_str();
    row.append_attribute("description") = std::string(name).c_str();
    row.append_attribute("repeat") = "-1";
    row.append_attribute("is3d") = "0";
    row.append_attribute("preload") = "0";
    std::string start = "extensions/" + store.project_dir() + "/" + out.file.substr(0, out.file.size() - ending.size());
    std::replace(start.begin(), start.end(), '/', '\\');
    row.append_child("sample").append_attribute("start") = start.c_str();
    row.append_child("volume").append_attribute("start") = "0.3";
    auto fade = row.append_child("effects").append_child("fade");
    fade.append_attribute("in") = "1.66667";
    fade.append_attribute("out") = "0.666667";
    return out;
}

UiPictureFiles remove_music(const EntityStore& store, std::string_view id) {
    UiPictureFiles out;
    auto& library = editable_document(out.documents, documents_of(store), kSounds);
    auto row = library.document_element().find_child_by_attribute("sound", "id", std::string(id).c_str());
    out.file = own_music_file(store, row);
    if (out.file.empty()) throw Error("the mod has no such music: " + std::string(id.substr(0, 200)));
    row.parent().remove_child(row);
    return out;
}

}  // namespace x4
