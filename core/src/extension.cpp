#include "x4/extension.h"

#include <fstream>

#include <algorithm>
#include <map>
#include <set>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/xml.h"

namespace x4 {

namespace {
bool attr_true(const pugi::xml_node& n, const char* name, bool def) {
    auto a = n.attribute(name);
    if (!a) return def;
    std::string_view v = a.value();
    return v == "1" || v == "true";
}
}  // namespace

Extension parse_extension(const std::filesystem::path& folder) {
    auto doc = load_xml_file(folder / "content.xml");
    auto c = doc->document_element();
    if (std::string_view(c.name()) != "content") throw Error((folder / "content.xml").string() + ": root is not <content>");
    Extension e;
    e.folder = folder;
    e.id = c.attribute("id").value();
    if (e.id.empty()) e.id = folder.filename().string();
    {
        // a packed mod is published as it lies: its folder name; a source project goes out under its id unless it
        // remembers its published name (unpack writes that); scan_extensions names installed ones by their folder
        if (!list_catalogs(folder, "ext_").empty() || !list_catalogs(folder, "subst_").empty()) {
            auto u = folder.filename().u8string();
            e.dir.assign(u.begin(), u.end());
        }
        std::ifstream named(folder / ".x4kit-folder");
        if (std::string line; named && std::getline(named, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (is_folder_name(line)) e.dir = line;  // (nothing that leaves the extensions folder)
        }
        if (e.dir.empty()) e.dir = e.id;
    }
    e.name = c.attribute("name").value();
    e.description = c.attribute("description").value();
    e.author = c.attribute("author").value();
    e.version = c.attribute("version").value();
    e.date = c.attribute("date").value();
    e.enabled = attr_true(c, "enabled", true);
    e.save = attr_true(c, "save", false);
    // the game syncs subscribed items into extensions\<author's folder> with id ws_<item> (docs/formats/extensions.md)
    if (e.id.size() > 3 && e.id.size() <= 23 && e.id.starts_with("ws_") &&
        e.id.find_first_not_of("0123456789", 3) == std::string::npos)
        e.workshop = e.id.substr(3);
    for (auto d : c.children("dependency")) {
        Dependency dep;
        dep.id = d.attribute("id").value();
        dep.version = d.attribute("version").value();
        dep.optional = attr_true(d, "optional", false);
        dep.name = d.attribute("name").value();
        e.dependencies.push_back(std::move(dep));
    }
    return e;
}

std::vector<Extension> scan_extensions(const std::filesystem::path& dir, std::vector<std::string>& warnings) {
    std::vector<Extension> out;
    std::error_code ec;
    for (auto& de : std::filesystem::directory_iterator(dir, ec)) {
        if (!de.is_directory() || !std::filesystem::exists(de.path() / "content.xml")) continue;
        try {
            out.push_back(parse_extension(de.path()));
            // installed: the game knows it by this folder
            auto u = de.path().filename().u8string();
            out.back().dir.assign(u.begin(), u.end());
        } catch (const Error& e) {
            warnings.push_back(e.what());
        }
    }
    return out;
}

std::vector<Extension> load_order(std::vector<Extension> active, std::vector<std::string>& warnings) {
    // drop extensions missing a required dependency until nothing changes (a drop can orphan another)
    for (bool changed = true; changed;) {
        changed = false;
        std::set<std::string> ids;
        for (auto& e : active) ids.insert(normalize_path(e.id));
        for (auto it = active.begin(); it != active.end(); ++it) {
            for (auto& d : it->dependencies) {
                if (d.id.empty() || d.optional || ids.contains(normalize_path(d.id))) continue;
                warnings.push_back(it->id + ": required dependency " + d.id + " is not active; not loaded");
                active.erase(it);
                changed = true;
                break;
            }
            if (changed) break;
        }
    }
    // The game's order, from a player's debug log with 89 mods (docs/formats/extensions.md): Egosoft's DLCs, then round by
    // round every mod whose dependencies are loaded, each round by the folder's name, not by the id
    auto dlc = [](const Extension& e) { return normalize_path(e.id).starts_with("ego_dlc_"); };
    std::set<std::string> there;
    for (auto& e : active) there.insert(normalize_path(e.id));
    std::vector<const Extension*> left;
    for (auto& e : active) left.push_back(&e);
    std::stable_sort(left.begin(), left.end(), [&](auto* a, auto* b) {
        const auto x = normalize_path(a->dir.empty() ? a->id : a->dir), y = normalize_path(b->dir.empty() ? b->id : b->dir);
        return x != y ? x < y : normalize_path(a->id) < normalize_path(b->id);
    });
    std::vector<Extension> out;
    std::set<std::string> done;
    for (const bool dlcs : {true, false}) {
        auto open = left;
        std::erase_if(open, [&](auto* e) { return dlc(*e) != dlcs; });
        while (!open.empty()) {
            std::vector<const Extension*> round, later;
            for (auto* e : open) {
                const bool waits = std::any_of(e->dependencies.begin(), e->dependencies.end(), [&](const Dependency& d) {
                    const auto id = normalize_path(d.id);
                    return !d.id.empty() && id != normalize_path(e->id) && there.contains(id) && !done.contains(id);
                });
                (waits ? later : round).push_back(e);
            }
            if (round.empty()) {
                warnings.push_back("dependency cycle involving " + open.front()->id + "; loading by folder name");
                round = {open.front()};
                later.assign(open.begin() + 1, open.end());
            }
            for (auto* e : round) done.insert(normalize_path(e->id)), out.push_back(*e);
            open = std::move(later);
        }
    }
    return out;
}

}  // namespace x4
