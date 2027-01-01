#include "x4/project.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>

#include "x4/collision.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/files.h"
#include "x4/message.h"
#include "x4/xml.h"
#include "x4/xml_patch.h"
#include "x4/zip.h"

namespace x4 {

namespace {

constexpr const char* kMarker = ".x4kit-build";

bool is_loose_ui(const std::string& key) { return key == "ui.xml" || key.starts_with("ui/"); }

// what an extension is installed under: its id, unless it remembers another name. A mod can be opened with any id, but
// "..", "a/b" or "con" would build it somewhere else, or nowhere
std::filesystem::path folder_for(const Extension& e) {
    if (!is_folder_name(e.dir))
        throw MessageError({L("The game loads a mod from a folder named by its id, and Windows cannot have a folder \"%1\": change the id in content.xml."), {e.dir}});
    return utf8_path(e.dir);
}

// a folder being built, gone again unless it was put in its place
struct Building {
    std::filesystem::path at;
    explicit Building(const std::filesystem::path& dest) : at(name_beside(dest)) { std::filesystem::create_directories(at); }
    ~Building() {
        std::error_code ec;
        std::filesystem::remove_all(at, ec);
    }
};

std::string generic_utf8(const std::filesystem::path& p) {
    auto s = p.generic_u8string();
    return {s.begin(), s.end()};
}

}  // namespace

ProjectFiles scan_project(const std::filesystem::path& project) {
    if (!std::filesystem::exists(project / "content.xml")) throw Error(project.string() + " has no content.xml");
    ProjectFiles out;
    for (auto& file : files_below(project, [](auto& p) { return p.filename().native().starts_with(std::filesystem::path::value_type('.')); })) {
        const std::string rel = generic_utf8(file.lexically_relative(project));
        std::string key = normalize_path(rel);
        if (key == "content.xml") continue;
        auto dot = key.rfind('.');
        std::string ext = dot == std::string::npos ? "" : key.substr(dot);
        if (ext == ".cat" || ext == ".dat") throw Error(rel + ": a project holds files, not catalogs");
        // (a film is opened as a file by the video library, which knows no catalogs: the DLCs have theirs loose, too)
        if (key.starts_with("subst/")) out.subst.push_back({rel.substr(6), file});
        else if (is_loose_ui(key) || ext == ".mkv") out.loose.push_back({rel, file});
        else out.ext.push_back({rel, file});
    }
    auto by_path = [](const CatalogInput& a, const CatalogInput& b) { return a.path < b.path; };
    std::sort(out.ext.begin(), out.ext.end(), by_path);
    std::sort(out.subst.begin(), out.subst.end(), by_path);
    std::sort(out.loose.begin(), out.loose.end(), by_path);
    return out;
}

bool is_packed_extension(const std::filesystem::path& folder) {
    return !list_catalogs(folder, "ext_").empty() || !list_catalogs(folder, "subst_").empty();
}

void require_unpacked(const std::filesystem::path& project) {
    if (is_packed_extension(project)) throw MessageError({L("This mod is packed, so X4Kit only reads it. Unpack it once to change it."), {}});
}

static std::string read_bytes(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw Error("cannot open " + p.string());
    return {std::istreambuf_iterator<char>(f), {}};
}

UnpackResult unpack_extension(const std::filesystem::path& packed, const std::filesystem::path& out,
                              const std::function<void(std::uint64_t, std::uint64_t)>& progress) {
    parse_extension(packed);  // throws without a content.xml
    std::error_code ec;
    if (std::filesystem::exists(out, ec) && !std::filesystem::is_empty(out, ec))
        throw Error(out.string() + " is not empty: unpack goes into a new folder");
    // every file once: the last catalog of a kind that has it wins, as the game reads them
    struct Source {
        const Catalog* catalog;
        const CatalogEntry* entry;
    };
    std::vector<Catalog> catalogs;
    std::map<std::string, Source> ext, subst;
    std::map<std::string, std::string> taken_out;  // files of the game a subst_ catalog removes
    for (auto [prefix, into] : {std::pair{"ext_", &ext}, std::pair{"subst_", &subst}})
        for (auto& cat : list_catalogs(packed, prefix)) catalogs.push_back(Catalog::open(cat));
    std::size_t at = 0;
    for (auto [prefix, into] : {std::pair{"ext_", &ext}, std::pair{"subst_", &subst}})
        for (std::size_t n = list_catalogs(packed, prefix).size(); n > 0; --n, ++at)
            for (auto& e : catalogs[at].entries()) {
                // (an empty entry takes the file away, as in GameFs; an empty file in its place would be one that is there)
                if (e.size == 0) into->erase(e.key);
                else (*into)[e.key] = {&catalogs[at], &e};
                if (into == &subst) e.size == 0 ? void(taken_out[e.key] = e.path) : void(taken_out.erase(e.key));
            }
    std::uint64_t total = 0, done = 0;
    for (auto* group : {&ext, &subst})
        for (auto& [key, s] : *group) total += s.entry->size;
    std::vector<std::filesystem::path> loose;
    for (auto& f : files_below(packed)) {
        const auto rel = generic_utf8(f.lexically_relative(packed)), name = generic_utf8(f.filename());
        const bool catalog = rel.find('/') == std::string::npos && (name.ends_with(".cat") || name.ends_with(".dat"));
        if (catalog || rel == "content.xml" || name.starts_with(".")) continue;
        loose.push_back(f);
        total += std::filesystem::file_size(f);
    }
    // (a path that leaves the folder is a hostile catalog: found before anything is written)
    for (auto* group : {&ext, &subst})
        for (auto& [key, s] : *group) safe_relative(s.entry->path);
    if (auto room = std::filesystem::space(out.has_parent_path() ? out.parent_path() : out, ec); !ec && room.available < total + total / 20)
        throw Error("not enough room: " + std::to_string(total / 1'000'000) + " MB needed, " +
                    std::to_string(room.available / 1'000'000) + " MB free");

    UnpackResult r;
    for (auto& [key, path] : taken_out) r.notes.push_back(path + ": the mod takes this file out of the game, which its source form cannot say; it stays in the game");
    std::filesystem::create_directories(out);
    write_file(out / "content.xml", read_bytes(packed / "content.xml"));
    // the published folder name: the mod's own paths (index entries, materials) say extensions/<it>/
    {
        write_file(out / ".x4kit-folder", generic_utf8(packed.filename()) + "\n");
    }
    auto write = [&](const std::filesystem::path& dest, const Source& s) {
        std::filesystem::create_directories(dest.parent_path());
        auto bytes = s.catalog->read(*s.entry);
        // (a new folder: nothing to replace, and thousands of files, so not write_file)
        std::ofstream f(dest, std::ios::binary);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        f.close();
        if (!f) throw Error("cannot write " + dest.string());
        // the catalog's time again, so that a new pack writes the same lines
        std::filesystem::last_write_time(dest, std::chrono::clock_cast<std::chrono::file_clock>(
                                                   std::chrono::sys_seconds(std::chrono::seconds(s.entry->mtime))), ec);
        done += s.entry->size;
        r.bytes += s.entry->size;
        if (progress) progress(done, total);
    };
    for (auto& [key, s] : ext) {
        if (is_loose_ui(key) || key.starts_with("subst/"))
            r.notes.push_back(s.entry->path + ": in a catalog, but its path makes the source form treat it otherwise");
        write(out / safe_relative(s.entry->path), s);
        ++r.ext;
    }
    for (auto& [key, s] : subst) {
        write(out / "subst" / safe_relative(s.entry->path), s);
        ++r.subst;
    }
    for (auto& f : loose) {
        auto dest = out / f.lexically_relative(packed);
        if (std::filesystem::exists(dest, ec)) {  // the game reads the catalog's
            r.notes.push_back(generic_utf8(f.lexically_relative(packed)) + ": also in a catalog, which the game reads; the loose file is left out");
            continue;
        }
        std::filesystem::create_directories(dest.parent_path());
        std::filesystem::copy_file(f, dest);
        done += std::filesystem::file_size(f);
        ++r.loose;
        if (progress) progress(done, total);
    }
    return r;
}

void create_project(const std::filesystem::path& dir, const NewProject& p) {
    if (p.id.empty()) throw Error("a project needs an id");
    if (std::filesystem::exists(dir / "content.xml")) throw MessageError({L("There is a mod in this folder already: %1"), {dir.string()}});
    pugi::xml_document doc;
    auto c = doc.append_child("content");
    c.append_attribute("id").set_value(p.id.c_str());
    c.append_attribute("version").set_value(p.version.c_str());
    c.append_attribute("name").set_value((p.name.empty() ? p.id : p.name).c_str());
    c.append_attribute("description").set_value(p.description.c_str());
    c.append_attribute("author").set_value(p.author.c_str());
    c.append_attribute("enabled").set_value("1");
    c.append_attribute("save").set_value("0");
    if (!p.game_version.empty()) c.append_child("dependency").append_attribute("version").set_value(p.game_version.c_str());
    for (auto& d : p.optional_dependencies) {
        auto n = c.append_child("dependency");
        n.append_attribute("id").set_value(d.c_str());
        n.append_attribute("optional").set_value("true");
    }
    std::filesystem::create_directories(dir);
    save_xml(doc, dir / "content.xml");
}

bool load_after(const std::filesystem::path& project, const std::string& id) {
    auto doc = load_xml_file(project / "content.xml");
    auto c = doc->child("content");
    if (!c) throw Error((project / "content.xml").string() + " holds no <content>");
    for (auto d : c.children("dependency"))
        if (normalize_path(d.attribute("id").value()) == normalize_path(id)) return false;
    auto last = c.last_child();
    while (last && std::string_view(last.name()) != "dependency") last = last.previous_sibling();
    auto n = last ? c.insert_child_after("dependency", last) : c.append_child("dependency");
    n.append_attribute("id").set_value(id.c_str());
    n.append_attribute("optional").set_value("true");
    save_xml(*doc, project / "content.xml");
    return true;
}

[[noreturn]] static void throw_same_folder(const std::filesystem::path& folder) {
    throw MessageError({L("%1 is the mod itself, or holds it: choose another folder to put it in."), {generic_utf8(folder)}});
}

// The game falls back to no other language: a text that the player's lacks reads =ReadText900001-1= (docs/formats/text.md).
// So the build gets what the project leaves out: the texts of its own pages, in English, as t/0001.xml, which the game reads
// for every language without a file of its own, and in each language file the ones it lacks. Only pages the project adds
// itself: a text of the game changed in one language stays as it is in the others. Puts the files into `folder`.
static void fill_languages(std::vector<CatalogInput>& files, const std::filesystem::path& folder) {
    const std::string stem = "t/0001-l";
    std::vector<CatalogInput*> languages;
    CatalogInput *english = nullptr, *neutral = nullptr;
    for (auto& f : files) {
        const auto key = normalize_path(f.path);
        if (key == "t/0001.xml") neutral = &f;
        if (!key.starts_with(stem) || !key.ends_with(".xml")) continue;
        languages.push_back(&f);
        if (key == stem + "044.xml") english = &f;
    }
    if (languages.empty()) return;
    // The author's own file for all is not touched. What stands there and in no file of a language is hidden from that one (GameFs::any_language)
    if (neutral) english = neutral;
    if (!english) english = languages.front();  // better in another language than not at all
    auto own_pages = [](const pugi::xml_document& doc) {
        std::vector<pugi::xml_node> pages;
        if (std::string_view(doc.document_element().name()) == "diff")
            for (auto add : doc.document_element().children("add"))
                if (std::string_view(add.attribute("sel").value()) == "/language")
                    for (auto page : add.children("page")) pages.push_back(page);
        if (std::string_view(doc.document_element().name()) == "language")
            for (auto page : doc.document_element().children("page")) pages.push_back(page);
        return pages;
    };
    const auto source = neutral ? texts_alone(*load_xml_file(neutral->source)) : load_xml_file(english->source);
    const auto pages = own_pages(*source);
    if (pages.empty()) return;
    std::filesystem::create_directories(folder);
    auto save = [&](const pugi::xml_document& doc, const std::string& name, const std::filesystem::path& like) {
        const auto path = folder / name;
        save_xml(doc, path);
        std::filesystem::last_write_time(path, std::filesystem::last_write_time(like));  // the same build has the same catalog
        return path;
    };
    for (auto* f : languages) {
        if (f == english) continue;
        auto doc = load_xml_file(f->source);
        std::map<std::string, pugi::xml_node> has;
        std::set<std::pair<std::string, std::string>> ids;
        for (auto page : own_pages(*doc)) {
            const std::string id = page.attribute("id").value();
            has.emplace(id, page);
            for (auto t : page.children("t")) ids.emplace(id, t.attribute("id").value());
        }
        if (has.empty() && (!neutral || doc->select_node("//add//t"))) continue;  // written another way than X4Kit does
        auto place = has.empty() ? pugi::xml_node() : has.begin()->second.parent();
        if (!place) {
            place = doc->document_element();
            if (std::string_view(place.name()) == "diff") (place = place.append_child("add")).append_attribute("sel").set_value("/language");
        }
        bool changed = false;
        for (auto page : pages) {
            const std::string id = page.attribute("id").value();
            for (auto t : page.children("t")) {
                if (ids.contains({id, t.attribute("id").value()})) continue;
                auto& to = has[id];
                if (!to) {
                    to = place.append_child("page");
                    for (auto a : page.attributes()) to.append_copy(a);
                }
                to.append_copy(t);
                changed = true;
            }
        }
        if (changed) f->source = save(*doc, "l" + std::to_string(f - files.data()) + ".xml", f->source);
    }
    if (neutral) return;
    pugi::xml_document all;
    auto add = all.append_child("diff").append_child("add");
    add.append_attribute("sel").set_value("/language");
    for (auto page : pages) add.append_copy(page);
    files.push_back({"t/0001.xml", save(all, "all.xml", english->source)});
    std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a.path < b.path; });
}

namespace {

bool is_shape(const CatalogInput& f) { return normalize_path(f.path).ends_with(".jcs"); }

// the file's bytes in the layout of this version; nothing when they are so already, or are no shape X4Kit knows
std::optional<std::vector<std::uint8_t>> shape_anew(const std::filesystem::path& file, int game_version) {
    const auto text = read_bytes(file);
    const std::span bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
    const int layout = jcs_layout(bytes);
    if (!layout || (layout >= 900) == (game_version >= 900)) return std::nullopt;
    return jcs_for(bytes, game_version);
}

// The oldest X4 a build with collision shapes is for, in its content.xml: a build for 8.00 of a mod made in 9.00 would not be
// loaded there, and 8.00 would crash on shapes of 9.00
void say_version(const std::filesystem::path& content, int game_version) {
    const auto doc = load_xml_file(content);
    auto root = doc->document_element();
    auto needs = root.find_child([](const pugi::xml_node& n) { return std::string_view(n.name()) == "dependency" && !n.attribute("id") && n.attribute("version"); });
    const bool now = game_version >= 900;
    if (needs ? (needs.attribute("version").as_int() >= 900) == now : !now) return;
    if (!needs) (needs = root.prepend_child("dependency")).append_attribute("version");
    needs.attribute("version").set_value(now ? 900 : game_version);
    save_xml(*doc, content);
}

}  // namespace

ProjectShapes project_shapes(const std::filesystem::path& project, int game_version) {
    ProjectShapes r;
    const auto files = scan_project(project);
    for (auto* group : {&files.ext, &files.subst, &files.loose})
        for (auto& f : *group)
            if (is_shape(f)) {
                ++r.count;
                if (shape_anew(f.source, game_version)) r.other.push_back(f.source);
            }
    return r;
}

namespace {

// assets/x_data of assets/x_data/part-hull.jcs and of the <source geometry> that names it, with or without "extensions/<mod>/"
std::string geometry_of(std::string_view path) {
    std::string p = normalize_path(path);
    if (p.starts_with("extensions/"))
        if (const auto slash = p.find('/', 11); slash != std::string::npos) p.erase(0, slash + 1);
    while (p.ends_with('/')) p.pop_back();
    return p;
}

// Which of these shapes nothing asks for: the game opens <geometry>/<part>-hull.jcs for a part of a component, and for what it becomes
// as a wreck (<part wreck="...">). Not for a part that nothing can hit (its place is tagged "nocollision") nor for one that takes its
// shape from elsewhere (<part ref="...">): docs/formats/jcs.md. Only where a component
// of this mod has the geometry (else it may be another mod's); a <part> any patch adds counts for all, since its component may be anywhere
std::set<std::string> unused_shapes(const std::vector<std::string>& shapes, const std::vector<std::function<std::string()>>& xml) {
    std::map<std::string, std::set<std::string>> parts;  // geometry -> its parts
    std::set<std::string> added, out;
    auto collect = [](const pugi::xml_node& in, std::set<std::string>& names) {
        for (auto& n : in.select_nodes(".//part")) {
            const auto part = n.node();
            auto place = part.parent();
            while (place && std::string_view(place.name()) != "connection") place = place.parent();
            const std::string tags = std::string(" ") + place.attribute("tags").value() + " ";
            if (part.attribute("ref") || tags.contains(" nocollision ")) continue;
            for (auto* key : {"name", "wreck"})
                if (*part.attribute(key).value()) names.insert(normalize_path(part.attribute(key).value()));
        }
    };
    for (auto& read : xml) try {
        const auto text = read();
        if (!text.contains("<part") && !text.contains("geometry") && !text.contains("wreck")) continue;
        const auto doc = parse_xml(std::string_view(text), "xml");
        if (is_diff_document(*doc)) {
            collect(*doc, added);
            for (auto& n : doc->select_nodes("//add[@type='@wreck'] | //replace[contains(@sel, '/@wreck')]")) added.insert(normalize_path(n.node().text().as_string()));
        }
        for (auto& c : doc->select_nodes("//component[source/@geometry]"))
            for (auto& s : c.node().select_nodes("source/@geometry")) {
                auto& names = parts[geometry_of(s.attribute().value())];
                collect(c.node(), names);
            }
    } catch (const std::exception&) {
        return {};  // (what an unreadable file asks for is not known)
    }
    for (auto& name : shapes) {
        const auto slash = name.rfind('/'), dash = name.rfind('-');
        if (slash == std::string::npos || dash == std::string::npos || dash < slash) continue;
        const auto part = name.substr(slash + 1, dash - slash - 1);
        if (const auto it = parts.find(geometry_of(name.substr(0, slash))); it != parts.end() && !it->second.contains(part) && !added.contains(part)) out.insert(name);
    }
    return out;
}

}  // namespace

ModShapes mod_shapes(const std::filesystem::path& folder) {
    ModShapes r;
    std::vector<std::function<std::string()>> xml;  // read only where there are old shapes
    auto count = [&](const std::string& name, std::span<const std::uint8_t> bytes) {
        ++r.count;
        const int layout = jcs_layout(bytes);
        if (layout) (layout >= 900 ? r.v9 : r.v8).push_back(name);
    };
    std::set<std::string> packed;
    for (auto* prefix : {"ext_", "subst_"}) {
        std::map<std::string, std::pair<std::shared_ptr<const Catalog>, const CatalogEntry*>> last;  // (as the game: a later catalog wins, an empty entry takes away)
        for (auto& path : list_catalogs(folder, prefix, 900)) {
            const auto cat = std::make_shared<const Catalog>(Catalog::open(path));
            for (auto& e : cat->entries()) {
                if (!e.key.ends_with(".jcs") && !e.key.ends_with(".xml")) continue;
                if (e.size == 0) last.erase(e.key);
                else last[e.key] = {cat, &e};
            }
        }
        for (auto& [name, at] : last)
            if (packed.insert(name); name.ends_with(".jcs")) count(name, at.first->read(*at.second));
            else xml.push_back([at] {
                const auto bytes = at.first->read(*at.second);
                return std::string(bytes.begin(), bytes.end());
            });
    }
    std::vector<CatalogInput> loose;
    if (is_packed_extension(folder)) {  // (what lies beside the catalogs is read where they have no such file)
        for (auto& e : std::filesystem::recursive_directory_iterator(folder, std::filesystem::directory_options::skip_permission_denied))
            if (e.is_regular_file()) loose.push_back({generic_utf8(e.path().lexically_relative(folder)), e.path()});
    } else {
        const auto files = scan_project(folder);
        for (auto* group : {&files.ext, &files.subst, &files.loose}) loose.insert(loose.end(), group->begin(), group->end());
    }
    for (auto& f : loose)
        if (is_shape(f) && !packed.contains(normalize_path(f.path))) {
            const auto text = read_bytes(f.source);
            count(normalize_path(f.path), {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
        } else if (const auto name = normalize_path(f.path); name.ends_with(".xml") && !packed.contains(name)) {
            xml.push_back([source = f.source] {
                const auto bytes = read_bytes(source);
                return std::string(bytes.begin(), bytes.end());
            });
        }
    if (!r.v8.empty()) r.unused = unused_shapes(r.v8, xml);
    return r;
}

std::size_t convert_shapes(const std::filesystem::path& project, int game_version) {
    FileSet set;
    std::size_t n = 0;
    for (auto& file : project_shapes(project, game_version).other)
        if (const auto bytes = shape_anew(file, game_version)) set.write(file, *bytes), ++n;
    set.commit();
    return n;
}

// whether a folder in the project would be packed with it: not one that is, or lies in, a dot folder (.build)
static bool is_part_of(const std::filesystem::path& folder, const std::filesystem::path& project) {
    if (!is_inside(folder, project)) return false;
    std::error_code ec;
    auto at = std::filesystem::weakly_canonical(std::filesystem::absolute(folder, ec), ec);
    for (; at.has_relative_path() && is_inside(at, project) && !std::filesystem::equivalent(at, project, ec); at = at.parent_path())
        if (at.filename().native().starts_with(std::filesystem::path::value_type('.'))) return false;
    return true;
}

std::filesystem::path copy_project(const std::filesystem::path& project, const std::filesystem::path& parent) {
    if (!std::filesystem::exists(project / "content.xml")) throw Error(project.string() + " has no content.xml");
    const auto from = std::filesystem::canonical(project);
    const auto dest = parent / from.filename();
    if (is_inside(project, dest) || is_part_of(dest, project)) throw_same_folder(dest);
    if (std::filesystem::exists(dest)) throw MessageError({L("%1 is there already: choose another folder."), {generic_utf8(dest)}});
    std::filesystem::create_directories(parent);
    const Building made(dest);
    for (auto& f : files_below(from, [](auto& p) { return p.filename() == ".git" || p.filename() == ".svn"; })) {
        const auto to = made.at / f.lexically_relative(from);
        std::filesystem::create_directories(to.parent_path());
        write_file(to, read_bytes(f));  // (a copy would be write-protected when the file is)
    }
    replace_folder(made.at, dest);
    return dest;
}

PackResult pack_project(const std::filesystem::path& project, const std::filesystem::path& out, int game_version) {
    auto ext = parse_extension(project);
    auto files = scan_project(project);
    // a broken XML file would only show as a game log line; refuse to build it
    for (auto* group : {&files.ext, &files.subst, &files.loose})
        for (auto& f : *group)
            if (normalize_path(f.path).ends_with(".xml")) {
                load_xml_file(f.source);
                std::ifstream in(f.source, std::ios::binary);
                const std::string text((std::istreambuf_iterator<char>(in)), {});
                if (const auto fault = xml_fault(text); !fault.empty()) throw Error(generic_utf8(f.source) + ":" + fault);
            }

    PackResult r;
    r.folder = out / folder_for(ext);
    if (is_inside(project, r.folder)) throw_same_folder(r.folder);
    if (is_part_of(r.folder, project)) throw MessageError({L("Choose a folder outside the mod: its next build would hold this one, too."), {}});
    if (std::filesystem::exists(r.folder) && !std::filesystem::exists(r.folder / kMarker))
        throw Error(r.folder.string() + " exists and was not made by x4kit pack; not replacing it");
    const Building made(r.folder);
    write_file(made.at / "content.xml", read_bytes(project / "content.xml"));  // (a copy would be write-protected when the project's is)
    // the name it is published under goes with it: an install of a renamed build still lands there
    write_file(made.at / ".x4kit-folder", ext.dir + "\n");
    const auto texts = made.at / ".x4kit-texts";
    fill_languages(files.ext, texts);
    const auto shapes = made.at / ".x4kit-shapes";
    for (auto* group : {&files.ext, &files.subst, &files.loose})
        for (auto& f : *group) {
            if (!is_shape(f)) continue;
            ++r.shapes;
            const auto bytes = game_version ? shape_anew(f.source, game_version) : std::nullopt;
            if (!bytes) continue;
            const auto anew = shapes / std::to_string(r.shapes);
            std::filesystem::create_directories(shapes);
            write_file(anew, *bytes);
            std::filesystem::last_write_time(anew, std::filesystem::last_write_time(f.source));  // (the same build has the same catalog)
            f.source = anew;
        }
    if (!files.ext.empty()) write_catalog(made.at / "ext_01.cat", files.ext);
    if (!files.subst.empty()) write_catalog(made.at / "subst_01.cat", files.subst);
    for (auto& f : files.loose) {
        auto dest = made.at / utf8_path(f.path);
        std::filesystem::create_directories(dest.parent_path());
        std::filesystem::copy_file(f.source, dest);
    }
    std::filesystem::remove_all(texts);
    std::filesystem::remove_all(shapes);
    if (game_version && r.shapes) say_version(made.at / "content.xml", game_version);
    write_file(made.at / kMarker, "built by X4Kit\n");  // (not from where: the folder may be handed on)
    replace_folder(made.at, r.folder);
    r.ext = files.ext.size();
    r.subst = files.subst.size();
    r.loose = files.loose.size();
    return r;
}

ZipResult zip_project(const std::filesystem::path& project, const std::filesystem::path& out, int game_version) {
    const auto ext = parse_extension(project);
    if (is_inside(out, project)) throw MessageError({L("Choose a folder outside the mod: its next build would hold the ZIP file, too."), {}});
    std::filesystem::create_directories(out);
    const Building work(out / ".x4kit-zip");  // beside the result: the drive the user picked has the room
    const auto made = pack_project(project, work.at, game_version);
    const auto& built = made.folder;
    std::vector<ZipInput> files;
    for (auto& f : files_below(built))
        if (!f.filename().native().starts_with(std::filesystem::path::value_type('.')))
            files.push_back({generic_utf8(f.lexically_relative(work.at)), f});
    std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return a.path < b.path; });  // (Linux lists a folder in any order)
    std::string name = ext.dir;
    // (100 is what the game shows as 1.00)
    if (int v = 0; !ext.version.empty() && std::from_chars(ext.version.data(), ext.version.data() + ext.version.size(), v).ptr == ext.version.data() + ext.version.size() && v >= 0)
        name += std::format("-{}.{:02}", v / 100, v % 100);
    else if (is_folder_name(ext.version)) name += "-" + ext.version;
    if (game_version && made.shapes) name += std::format("-X4-{}.{:02}", game_version / 100, game_version % 100);
    ZipResult r;
    r.files = files.size();
    r.file = out / utf8_path(name + ".zip");
    for (int n = 2; std::filesystem::exists(r.file); ++n) r.file = out / utf8_path(name + " (" + std::to_string(n) + ").zip");
    const auto fresh = work.at / "mod.zip";
    write_zip(fresh, files);
    r.bytes = std::filesystem::file_size(fresh);
    std::filesystem::rename(fresh, r.file);
    return r;
}

std::vector<std::filesystem::path> install_extension(const std::filesystem::path& built,
                                                     const std::filesystem::path& extensions_dir) {
    if (!std::filesystem::exists(built / kMarker))
        throw Error(built.string() + " is not a folder built by x4kit pack; install takes pack's output");
    auto ext = parse_extension(built);
    auto dest = extensions_dir / folder_for(ext);
    if (is_inside(built, dest)) throw_same_folder(dest);
    if (std::filesystem::exists(dest) && !std::filesystem::exists(dest / kMarker))
        throw Error(dest.string() + " exists and was not installed by x4kit; not replacing it");
    const auto files = files_below(built);
    const Building made(dest);
    std::vector<std::filesystem::path> written;
    for (auto& f : files) {
        const auto rel = f.lexically_relative(built);
        std::filesystem::create_directories((made.at / rel).parent_path());
        std::filesystem::copy_file(f, made.at / rel);
        written.push_back(dest / rel);
    }
    replace_folder(made.at, dest);
    return written;
}

void uninstall_extension(const std::filesystem::path& extensions_dir, const std::string& id) {
    if (!is_folder_name(id)) throw Error("'" + id + "' is not the name of an extension's folder");
    auto dest = extensions_dir / utf8_path(id);
    if (!std::filesystem::exists(dest / "content.xml")) throw Error(dest.string() + " is not an installed extension");
    if (!std::filesystem::exists(dest / kMarker))
        throw Error(dest.string() + " was not installed by x4kit; not removing it");
    // moved aside as a whole first: with a file of it in use (the game runs) nothing is gone, not half of it
    const Building nothing(dest);
    replace_folder(nothing.at, dest);
    std::filesystem::remove(dest);
}

}  // namespace x4
