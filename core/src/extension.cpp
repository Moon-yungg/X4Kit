#include "x4/extension.h"

#include <fstream>

#include <algorithm>
#include <charconv>
#include <map>
#include <set>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/files.h"
#include "x4/xml.h"

namespace x4 {

namespace {
// a whole number and nothing else
bool parse_int(std::string_view s, int& out) {
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    return ec == std::errc() && end == s.data() + s.size() && !s.empty();
}
bool attr_true(const pugi::xml_node& n, const char* name, bool def) {
    auto a = n.attribute(name);
    if (!a) return def;
    std::string_view v = a.value();
    return v == "1" || v == "true";
}
// The folder an unpacked mod was made for: the one its own index names (extensions\\<folder>\\...) for files that lie in it. A Workshop
// item says id="ws_<item>" in its author's folder, and a copy of it may lie in a folder of any name
std::string folder_in_index(const std::filesystem::path& folder, const std::string& id) {
    std::map<std::string, std::pair<std::string, std::vector<std::string>>> named;  // name in lower case -> as written, paths below it
    for (auto* file : {"index/macros.xml", "index/components.xml"}) {
        std::error_code ec;
        const auto at = in_folder(folder, file);
        if (!std::filesystem::is_regular_file(at, ec)) continue;
        try {
            const auto doc = load_xml_file(at);
            for (auto& hit : doc->select_nodes("//entry/@value")) {
                std::string path = hit.attribute().value();
                std::replace(path.begin(), path.end(), '\\', '/');
                const auto end = path.find('/', 11);
                if (end == std::string::npos || normalize_path(path.substr(0, 11)) != "extensions/") continue;
                const auto name = path.substr(11, end - 11), key = normalize_path(name);
                if (!is_folder_name(name) || key.starts_with("ego_")) continue;
                auto& [as, paths] = named[key];
                if (as.empty()) as = name;
                paths.push_back(path.substr(end + 1));
            }
        } catch (const Error&) {  // (said where the index is read)
        }
    }
    const auto own = normalize_path(id);
    if (named.empty() || (named.size() == 1 && named.contains(own))) return {};
    auto there = [&](const std::vector<std::string>& paths) {
        return std::count_if(paths.begin(), paths.end(), [&](const std::string& p) {
            try {
                std::error_code ec;
                return std::filesystem::is_regular_file(in_folder(folder, safe_relative(p + ".xml")), ec);
            } catch (const Error&) {
                return false;
            }
        });
    };
    std::ptrdiff_t most = named.contains(own) ? there(named[own].second) : 0;
    std::string best;
    for (auto& [key, of] : named)
        if (key != own)
            if (const auto n = there(of.second); n > most) most = n, best = of.first;
    return best;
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
        // remembers its published name (unpack writes that) or its index says it; scan_extensions names installed ones by their folder
        if (!list_catalogs(folder, "ext_").empty() || !list_catalogs(folder, "subst_").empty()) {
            auto u = folder.filename().u8string();
            e.dir.assign(u.begin(), u.end());
        }
        std::ifstream named(folder / ".x4kit-folder");
        if (std::string line; named && std::getline(named, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (is_folder_name(line)) e.dir = line;  // (nothing that leaves the extensions folder)
        }
        if (e.dir.empty()) e.dir = folder_in_index(folder, e.id);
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
        dep.max_version = d.attribute("maxversion").value();
        e.dependencies.push_back(std::move(dep));
    }
    return e;
}

std::vector<Extension> scan_extensions(const std::filesystem::path& dir, std::vector<std::string>& warnings, std::vector<BadFolder>* bad) {
    auto text = [](const std::filesystem::path& p) {
        auto u = p.filename().u8string();
        return std::string(u.begin(), u.end());
    };
    std::vector<Extension> out;
    std::error_code ec;
    for (auto& de : std::filesystem::directory_iterator(dir, ec)) {
        std::error_code no;
        if (!de.is_directory(no)) continue;
        if (!std::filesystem::exists(de.path() / "content.xml", no)) {
            if (!bad || text(de.path()).starts_with('.')) continue;  // (the game passes those by, too)
            for (auto& in : std::filesystem::directory_iterator(de.path(), no)) {
                std::error_code none;
                if (!in.is_directory(none) || !std::filesystem::exists(in.path() / "content.xml", none)) continue;
                BadFolder b{de.path(), text(in.path()), text(in.path()), text(in.path()), ""};
                try {
                    const auto e = parse_extension(in.path());
                    b.id = e.id;
                    if (!e.name.empty()) b.name = e.name;
                } catch (const Error&) {
                }
                warnings.push_back(text(de.path()) + ": its content.xml lies one folder too deep (" + b.inner + "); the game does not find it");
                bad->push_back(std::move(b));
            }
            continue;
        }
        try {
            out.push_back(parse_extension(de.path()));
            // installed: the game knows it by this folder
            auto u = de.path().filename().u8string();
            out.back().dir.assign(u.begin(), u.end());
        } catch (const Error& e) {
            warnings.push_back(e.what());
            if (bad) bad->push_back({de.path(), text(de.path()), text(de.path()), "", e.what()});
        }
    }
    return out;
}

bool id_fits_folder(const Extension& e) {
    const auto id = normalize_path(e.id), dir = normalize_path(e.dir);
    return dir.empty() || id == dir || (!id.starts_with("ego_") && !dir.starts_with("ego_"));
}

std::vector<Extension> load_order(std::vector<Extension> active, std::vector<std::string>& warnings, LeftOutMap* left_out, int game_version,
                                  const std::set<std::string>& keep) {
    std::set<std::string> kept;  // told once
    // drop extensions missing a required dependency until nothing changes (a drop can orphan another)
    for (bool changed = true; changed;) {
        changed = false;
        std::set<std::string> ids;
        for (auto& e : active) ids.insert(normalize_path(e.id));
        for (auto it = active.begin(); it != active.end(); ++it) {
            for (auto& d : it->dependencies) {
                if (d.id.empty() || d.optional || ids.contains(normalize_path(d.id))) continue;
                const bool stays = keep.contains(normalize_path(it->id));
                if (stays && !kept.insert(normalize_path(it->id)).second) break;
                warnings.push_back(it->id + ": required dependency " + d.id + " is not active; " + (stays ? "the game does not load it" : "not loaded"));
                if (left_out) (*left_out)[it->id] = {LeftOut::Missing, d.id};
                if (stays) break;
                active.erase(it);
                changed = true;
                break;
            }
            if (changed) break;
        }
    }
    // The game's order, read in X4.exe 9.00 (docs/formats/extensions.md): the folders as Windows lists them, that is by
    // their upper-case names ('_' after the letters, digits before them); the venture DLC, then Egosoft's, then the rest;
    // in passes over that list, each extension as soon as what it depends on is loaded, in the same pass or before
    auto folder = [](const Extension& e) {
        std::string up = e.dir.empty() ? e.id : e.dir;
        for (auto& c : up)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return up;
    };
    auto phase = [&](const Extension& e) {
        const auto name = folder(e);
        return name == "EGO_DLC_VENTURES" ? 0 : name.starts_with("EGO_") ? 1 : 2;
    };
    std::map<std::string, const Extension*> there;
    for (auto& e : active) there.emplace(normalize_path(e.id), &e);
    std::vector<const Extension*> left;
    for (auto& e : active) left.push_back(&e);
    std::stable_sort(left.begin(), left.end(), [&](auto* a, auto* b) {
        const auto x = folder(*a), y = folder(*b);
        return x != y ? x < y : normalize_path(a->id) < normalize_path(b->id);
    });
    std::vector<Extension> out;
    std::set<std::string> done;
    for (const int now : {0, 1, 2}) {
        auto open = left;
        std::erase_if(open, [&](auto* e) { return phase(*e) != now; });
        for (bool loaded = true; loaded && !open.empty();) {
            loaded = false;
            std::vector<const Extension*> later;
            for (auto* e : open) {
                // (the ventures come first whatever they depend on)
                const bool waits = now > 0 && std::any_of(e->dependencies.begin(), e->dependencies.end(), [&](const Dependency& d) {
                    const auto id = normalize_path(d.id);
                    return !d.id.empty() && id != normalize_path(e->id) && there.contains(id) && !done.contains(id);
                });
                if (waits) {
                    later.push_back(e);
                    continue;
                }
                done.insert(normalize_path(e->id));
                out.push_back(*e);
                loaded = true;
            }
            open = std::move(later);
            if (loaded) continue;
            // nothing moves any more: the open project goes on without what it waits for
            for (auto it = open.begin(); it != open.end(); ++it) {
                const auto id = normalize_path((*it)->id);
                if (!keep.contains(id)) continue;
                warnings.push_back((*it)->id + ": its dependencies go round in a circle or wait for one that does; the game does not load it");
                if (left_out) (*left_out)[(*it)->id] = {LeftOut::Ring, ""};
                done.insert(id);
                out.push_back(**it);
                open.erase(it);
                loaded = true;
                break;
            }
        }
        for (auto* e : open) {
            if (left_out) (*left_out)[e->id] = {LeftOut::Ring, ""};
            warnings.push_back(e->id + ": its dependencies go round in a circle or wait for one that does; not loaded");
        }
    }
    // a number the game compares; it leaves such an extension out, X4Kit keeps it open and says so
    for (auto& e : out)
        for (auto& d : e.dependencies) {
            int has = game_version, limit = 0;
            std::string who = "the game";
            if (!d.id.empty()) {
                auto it = there.find(normalize_path(d.id));
                if (it == there.end() || !parse_int(it->second->version, has)) continue;
                who = d.id;
            } else if (!game_version) {
                continue;
            }
            if (parse_int(d.version, limit) && has < limit)
                warnings.push_back(e.id + ": needs " + who + " " + d.version + ", " + std::to_string(has) + " is there; the game does not load it");
            else if (parse_int(d.max_version, limit) && has > limit)
                warnings.push_back(e.id + ": takes " + who + " up to " + d.max_version + ", " + std::to_string(has) + " is there; the game does not load it");
        }
    return out;
}

}  // namespace x4
