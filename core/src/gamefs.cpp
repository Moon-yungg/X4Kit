#include "x4/gamefs.h"

#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>

#include "x4/error.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace x4 {

namespace {

constexpr const char* kSteamFolder = "X4 Foundations";

#ifdef _WIN32
std::filesystem::path steam_path() {
    wchar_t buf[1024];
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, buf, &size) !=
        ERROR_SUCCESS)
        return {};
    return std::filesystem::path(buf);
}
#else
std::filesystem::path steam_path() { return {}; }
#endif

bool is_game_folder(const std::filesystem::path& p) {
    std::error_code ec;
    return std::filesystem::exists(p / "01.cat", ec) && std::filesystem::exists(p / "version.dat", ec);
}

bool skip_loose(const std::string& key) {
    if (key == "content.xml") return true;
    auto dot = key.rfind('.');
    std::string ext = dot == std::string::npos ? "" : key.substr(dot);
    return ext == ".cat" || ext == ".dat" || ext == ".sig";
}

}  // namespace

std::filesystem::path find_game_folder() {
    if (const char* env = std::getenv("X4KIT_GAME"); env && *env) return std::filesystem::path(env);
    auto steam = steam_path();
    if (steam.empty()) return {};
    std::vector<std::filesystem::path> libs{steam};
    std::ifstream vdf(steam / "steamapps" / "libraryfolders.vdf");
    std::string line;
    std::regex re(R"rx("path"\s+"([^"]+)")rx");
    while (std::getline(vdf, line)) {
        std::smatch m;
        if (!std::regex_search(line, m, re)) continue;
        std::string p = m[1].str();
        std::string un;
        for (std::size_t i = 0; i < p.size(); ++i) {
            if (p[i] == '\\' && i + 1 < p.size() && p[i + 1] == '\\') ++i;
            un.push_back(p[i]);
        }
        libs.emplace_back(utf8_path(un));
    }
    for (auto& lib : libs) {
        auto cand = lib / "steamapps" / "common" / kSteamFolder;
        if (is_game_folder(cand)) return cand;
    }
    return {};
}

std::string FileRef::origin() const {
    switch (source) {
        case Source::GameCatalog: return catalog->cat_path().filename().string();
        case Source::ExtCatalog:
        case Source::SubstCatalog: return owner + "/" + catalog->cat_path().filename().string();
        default: return owner + "/" + path + " (loose)";
    }
}

std::size_t MergeResult::errors() const {
    std::size_t n = 0;
    for (auto& s : steps) n += s.report.errors();
    return n;
}

std::unique_ptr<GameFs> GameFs::open(const GameFsOptions& options) {
    auto fs = std::unique_ptr<GameFs>(new GameFs());
    fs->game_ = options.game.empty() ? find_game_folder() : options.game;
    if (fs->game_.empty()) throw Error("X4 not found: pass --game <folder> or set X4KIT_GAME");
    if (!is_game_folder(fs->game_)) throw Error(fs->game_.string() + " is not an X4 folder (no 01.cat / version.dat)");

    for (auto& cat : list_catalogs(fs->game_, "")) fs->base_.push_back(std::make_unique<Catalog>(Catalog::open(cat)));

    fs->all_ = scan_extensions(fs->game_ / "extensions", fs->warnings_);
    for (auto& dir : options.extension_dirs) {
        auto more = scan_extensions(dir, fs->warnings_);
        fs->all_.insert(fs->all_.end(), more.begin(), more.end());
    }
    std::set<std::string> wanted;
    for (auto& id : options.extension_ids) wanted.insert(normalize_path(id));
    std::vector<Extension> active;
    std::set<std::string> seen;
    for (auto& e : fs->all_) {
        if (!seen.insert(normalize_path(e.id)).second) {
            fs->warnings_.push_back("duplicate extension id " + e.id + " in " + e.folder.string() + "; the first one is used");
            continue;
        }
        bool on = options.select == ExtensionSelect::All ||
                  (options.select == ExtensionSelect::Manifest && e.enabled) ||
                  (options.select == ExtensionSelect::List && wanted.contains(normalize_path(e.id)));
        if (on) active.push_back(e);
    }
    fs->active_ = x4::load_order(std::move(active), fs->warnings_);

    for (auto& e : fs->active_) {
        Layer l;
        l.owner = e.id;
        for (auto& cat : list_catalogs(e.folder, "ext_")) l.ext.push_back(std::make_unique<Catalog>(Catalog::open(cat)));
        for (auto& cat : list_catalogs(e.folder, "subst_")) l.subst.push_back(std::make_unique<Catalog>(Catalog::open(cat)));
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(e.folder, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec || !it->is_regular_file()) continue;
            auto key = normalize_path(std::filesystem::relative(it->path(), e.folder).generic_string());
            if (!skip_loose(key)) l.loose[key] = it->path();
        }
        fs->layers_.push_back(std::move(l));
    }
    fs->build_index();
    return fs;
}

void GameFs::build_index() {
    auto add_base = [&](FileRef r) {
        auto& vf = files_[r.path];
        vf.path = r.path;
        vf.base = std::move(r);
    };
    for (auto& cat : base_)
        for (auto& e : cat->entries()) {
            // a 0-byte entry over a file of an earlier catalog deletes it: how a patch moved files out of the base
            // game (07.cat empties the transdrone container files the Terran DLC now ships)
            if (e.size == 0 && files_.contains(e.key)) {
                files_.erase(e.key);
                ++tombstones_;
                continue;
            }
            add_base({e.key, "", Source::GameCatalog, cat.get(), &e, {}, e.size});
        }
    // substitutions replace base files whatever the extension order of the patches (later ones win among themselves)
    for (auto& l : layers_)
        for (auto& cat : l.subst)
            for (auto& e : cat->entries()) add_base({e.key, l.owner, Source::SubstCatalog, cat.get(), &e, {}, e.size});

    for (auto& l : layers_) {
        // one view of the extension's own files: later catalogs win, loose files win over catalogs
        std::map<std::string, FileRef> own;
        for (auto& cat : l.ext)
            for (auto& e : cat->entries()) own[e.key] = {e.key, l.owner, Source::ExtCatalog, cat.get(), &e, {}, e.size};
        for (auto& [key, p] : l.loose) {
            std::error_code ec;
            own[key] = {key, l.owner, Source::Loose, nullptr, nullptr, p, std::filesystem::file_size(p, ec)};
        }
        const std::string prefix = "extensions/" + normalize_path(l.owner) + "/";
        for (auto& [key, ref] : own) {
            auto it = files_.find(key);
            bool targets_existing = (it != files_.end() && it->second.base) || key.starts_with("extensions/");
            if (targets_existing) {
                auto& vf = files_[key];
                vf.path = key;
                vf.patches.push_back(ref);
            } else {
                // a file the base does not have: it is the extension's own, addressed through its folder
                FileRef r = ref;
                r.path = prefix + key;
                auto& vf = files_[r.path];
                vf.path = r.path;
                if (vf.base) vf.patches.push_back(r);
                else vf.base = r;
            }
        }
    }
}

std::string GameFs::game_version() const {
    std::ifstream f(game_ / "version.dat");
    std::string v;
    std::getline(f, v);
    while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
    return v;
}

std::size_t GameFs::catalog_count() const {
    std::size_t n = base_.size();
    for (auto& l : layers_) n += l.ext.size() + l.subst.size();
    return n;
}

const VirtualFile* GameFs::find(std::string_view path) const {
    auto it = files_.find(normalize_path(path));
    return it == files_.end() ? nullptr : &it->second;
}

std::vector<std::uint8_t> GameFs::read(const FileRef& f) const {
    if (f.source != Source::Loose) return f.catalog->read(*f.entry);
    std::ifstream in(f.loose, std::ios::binary);
    if (!in) throw Error("cannot open " + f.loose.string());
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
}

MergeResult GameFs::merge_xml(std::string_view path, NonDiffMode mode) const {
    auto vf = find(path);
    if (!vf || !vf->base) throw Error(std::string(path) + ": no such file (or only patches for it)");
    MergeResult res;
    res.doc = parse_xml(read(*vf->base), vf->base->origin() + ":" + vf->path);
    if (vf->base->source == Source::SubstCatalog) {
        MergeStep s;
        s.file = *vf->base;
        s.replaced = true;
        res.steps.push_back(std::move(s));
    }
    for (auto& p : vf->patches) {
        MergeStep s;
        s.file = p;
        auto doc = parse_xml(read(p), p.origin() + ":" + p.path);
        if (is_diff_document(*doc)) {
            s.report = apply_diff(*res.doc, doc->document_element());
        } else if (mode == NonDiffMode::Append &&
                   std::string_view(doc->document_element().name()) == res.doc->document_element().name()) {
            // research: the DLCs ship whole files at base paths (camerasettings, character_macros, index, t ...)
            // whose content the game must see; appending the root's children is the working hypothesis
            auto root = res.doc->document_element();
            for (auto c : doc->document_element().children()) root.append_copy(c);
            s.appended = true;
        } else {
            s.ignored = true;
        }
        res.steps.push_back(std::move(s));
    }
    return res;
}

}  // namespace x4
