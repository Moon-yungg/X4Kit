#include "x4/project.h"

#include <algorithm>
#include <fstream>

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
    r.folder = out / utf8_path(ext.id);
    if (std::filesystem::exists(r.folder)) {
        if (!std::filesystem::exists(r.folder / kMarker))
            throw Error(r.folder.string() + " exists and was not made by x4kit pack; not replacing it");
        std::filesystem::remove_all(r.folder);
    }
    std::filesystem::create_directories(r.folder);
    std::filesystem::copy_file(project / "content.xml", r.folder / "content.xml");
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
    auto dest = extensions_dir / utf8_path(ext.id);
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
