#include "x4/project.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>

#include "x4/error.h"
#include "x4/extension.h"
#include "x4/xml.h"

namespace x4 {

namespace {

constexpr const char* kMarker = ".x4kit-build";

bool is_loose_ui(const std::string& key) { return key == "ui.xml" || key.starts_with("ui/"); }

}  // namespace

ProjectFiles scan_project(const std::filesystem::path& project) {
    if (!std::filesystem::exists(project / "content.xml")) throw Error(project.string() + " has no content.xml");
    ProjectFiles out;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(project, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) throw Error("cannot read " + project.string() + ": " + ec.message());
        if (it->path().filename().string().starts_with(".")) {
            if (it->is_directory()) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file()) continue;
        auto u8 = std::filesystem::relative(it->path(), project).generic_u8string();
        std::string rel(u8.begin(), u8.end());
        std::string key = normalize_path(rel);
        if (key == "content.xml") continue;
        auto dot = key.rfind('.');
        std::string ext = dot == std::string::npos ? "" : key.substr(dot);
        if (ext == ".cat" || ext == ".dat") throw Error(rel + ": a project holds files, not catalogs");
        if (key.starts_with("subst/")) out.subst.push_back({rel.substr(6), it->path()});
        else if (is_loose_ui(key)) out.loose.push_back({rel, it->path()});
        else out.ext.push_back({rel, it->path()});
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
    for (auto [prefix, into] : {std::pair{"ext_", &ext}, std::pair{"subst_", &subst}})
        for (auto& cat : list_catalogs(packed, prefix)) catalogs.push_back(Catalog::open(cat));
    std::size_t at = 0;
    for (auto [prefix, into] : {std::pair{"ext_", &ext}, std::pair{"subst_", &subst}})
        for (std::size_t n = list_catalogs(packed, prefix).size(); n > 0; --n, ++at)
            for (auto& e : catalogs[at].entries()) (*into)[e.key] = {&catalogs[at], &e};
    std::uint64_t total = 0, done = 0;
    for (auto* group : {&ext, &subst})
        for (auto& [key, s] : *group) total += s.entry->size;
    std::vector<std::filesystem::path> loose;
    for (auto& f : std::filesystem::recursive_directory_iterator(packed, ec)) {
        if (!f.is_regular_file()) continue;
        auto rel = std::filesystem::relative(f.path(), packed).generic_string();
        const auto name = f.path().filename().string();
        const bool catalog = rel.find('/') == std::string::npos && (name.ends_with(".cat") || name.ends_with(".dat"));
        if (catalog || rel == "content.xml" || name.starts_with(".")) continue;
        loose.push_back(f.path());
        total += f.file_size();
    }
    if (auto room = std::filesystem::space(out.has_parent_path() ? out.parent_path() : out, ec); !ec && room.available < total + total / 20)
        throw Error("not enough room: " + std::to_string(total / 1'000'000) + " MB needed, " +
                    std::to_string(room.available / 1'000'000) + " MB free");

    UnpackResult r;
    std::filesystem::create_directories(out);
    std::filesystem::copy_file(packed / "content.xml", out / "content.xml");
    // the published folder name: the mod's own paths (index entries, materials) say extensions/<it>/
    {
        auto u = packed.filename().u8string();
        std::ofstream(out / ".x4kit-folder") << std::string(u.begin(), u.end()) << "\n";
    }
    auto write = [&](const std::filesystem::path& dest, const Source& s) {
        // (a path that escapes the folder would be a hostile catalog)
        if (s.entry->key.find("..") != std::string::npos || s.entry->key.starts_with("/"))
            throw Error("bad path in " + s.catalog->cat_path().string() + ": " + s.entry->path);
        std::filesystem::create_directories(dest.parent_path());
        auto bytes = s.catalog->read(*s.entry);
        std::ofstream(dest, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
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
        write(out / utf8_path(s.entry->path), s);
        ++r.ext;
    }
    for (auto& [key, s] : subst) {
        write(out / "subst" / utf8_path(s.entry->path), s);
        ++r.subst;
    }
    for (auto& f : loose) {
        auto dest = out / std::filesystem::relative(f, packed);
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
    if (std::filesystem::exists(dir / "content.xml")) throw Error((dir / "content.xml").string() + " exists already");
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

PackResult pack_project(const std::filesystem::path& project, const std::filesystem::path& out) {
    auto ext = parse_extension(project);
    auto files = scan_project(project);
    // a broken XML file would only show as a game log line; refuse to build it
    for (auto* group : {&files.ext, &files.subst, &files.loose})
        for (auto& f : *group)
            if (normalize_path(f.path).ends_with(".xml")) load_xml_file(f.source);

    PackResult r;
    r.folder = out / utf8_path(ext.dir);
    if (std::filesystem::exists(r.folder)) {
        if (!std::filesystem::exists(r.folder / kMarker))
            throw Error(r.folder.string() + " exists and was not made by x4kit pack; not replacing it");
        std::filesystem::remove_all(r.folder);
    }
    std::filesystem::create_directories(r.folder);
    std::filesystem::copy_file(project / "content.xml", r.folder / "content.xml");
    // the name it is published under goes with it: an install of a renamed build still lands there
    std::ofstream(r.folder / ".x4kit-folder") << ext.dir << "\n";
    if (!files.ext.empty()) write_catalog(r.folder / "ext_01.cat", files.ext);
    if (!files.subst.empty()) write_catalog(r.folder / "subst_01.cat", files.subst);
    for (auto& f : files.loose) {
        auto dest = r.folder / utf8_path(f.path);
        std::filesystem::create_directories(dest.parent_path());
        std::filesystem::copy_file(f.source, dest);
    }
    std::ofstream(r.folder / kMarker) << "built by x4kit-cli pack from " << project.string() << "\n";
    r.ext = files.ext.size();
    r.subst = files.subst.size();
    r.loose = files.loose.size();
    return r;
}

std::vector<std::filesystem::path> install_extension(const std::filesystem::path& built,
                                                     const std::filesystem::path& extensions_dir) {
    if (!std::filesystem::exists(built / kMarker))
        throw Error(built.string() + " is not a folder built by x4kit pack; install takes pack's output");
    auto ext = parse_extension(built);
    auto dest = extensions_dir / utf8_path(ext.dir);
    if (std::filesystem::exists(dest)) {
        if (!std::filesystem::exists(dest / kMarker))
            throw Error(dest.string() + " exists and was not installed by x4kit; not replacing it");
        std::filesystem::remove_all(dest);
    }
    std::vector<std::filesystem::path> written;
    for (auto it = std::filesystem::recursive_directory_iterator(built); it != std::filesystem::recursive_directory_iterator();
         ++it) {
        auto to = dest / std::filesystem::relative(it->path(), built);
        if (it->is_directory()) {
            std::filesystem::create_directories(to);
        } else {
            std::filesystem::create_directories(to.parent_path());
            std::filesystem::copy_file(it->path(), to);
            written.push_back(to);
        }
    }
    return written;
}

void uninstall_extension(const std::filesystem::path& extensions_dir, const std::string& id) {
    auto dest = extensions_dir / utf8_path(id);
    if (!std::filesystem::exists(dest / "content.xml")) throw Error(dest.string() + " is not an installed extension");
    if (!std::filesystem::exists(dest / kMarker))
        throw Error(dest.string() + " was not installed by x4kit; not removing it");
    std::filesystem::remove_all(dest);
}

}  // namespace x4
