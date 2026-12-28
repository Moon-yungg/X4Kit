#include "x4/gamefs.h"

#include <algorithm>
#include <charconv>

#include <cstdlib>
#include <fstream>
#include <regex>
#include <set>

#include "x4/error.h"
#include "x4/gamelog.h"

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

std::vector<std::filesystem::path> steam_libraries(const std::filesystem::path& steam);

// where the game may be when this user's Steam does not say it
std::vector<std::filesystem::path> other_places() {
    std::vector<std::filesystem::path> out;
    wchar_t buf[1024];
    DWORD size = sizeof(buf);
    // Steam's folder as its installer notes it: there also when Steam never ran for this user
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS)
        for (auto& lib : steam_libraries(buf)) out.push_back(lib / "steamapps" / "common" / kSteamFolder);
    // GOG: one key per game, by number
    const std::wstring gog = L"SOFTWARE\\WOW6432Node\\GOG.com\\Games";
    HKEY games = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, gog.c_str(), 0, KEY_ENUMERATE_SUB_KEYS, &games) == ERROR_SUCCESS) {
        wchar_t id[256];
        DWORD n = 256;
        for (DWORD i = 0; i < 5000 && RegEnumKeyExW(games, i, id, &n, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; ++i, n = 256) {
            size = sizeof(buf);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, (gog + L"\\" + id).c_str(), L"path", RRF_RT_REG_SZ, nullptr, buf, &size) == ERROR_SUCCESS) out.emplace_back(buf);
        }
        RegCloseKey(games);
    }
    // a library neither knows any more (Windows set up anew), under the usual names on the built-in drives
    const DWORD drives = GetLogicalDrives();
    for (wchar_t d = L'C'; d <= L'Z'; ++d) {
        const std::wstring root{d, L':', L'\\'};
        if (!(drives >> (d - L'A') & 1) || GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
        for (auto lib : {L"SteamLibrary", L"Steam", L"Games\\Steam", L"Games\\SteamLibrary", L"Program Files (x86)\\Steam"})
            out.push_back(std::filesystem::path(root) / lib / "steamapps" / "common" / kSteamFolder);
        for (auto own : {L"GOG Games", L"Games", L"GOG Galaxy\\Games", L"Program Files (x86)\\GOG Galaxy\\Games"}) out.push_back(std::filesystem::path(root) / own / kSteamFolder);
    }
    return out;
}
#else
std::filesystem::path home() {
    const char* h = std::getenv("HOME");
    return h && *h ? std::filesystem::path(h) : std::filesystem::path();
}

// (~/.steam/steam is a link to the one in use; Flatpak and Snap keep a home of their own)
std::vector<std::filesystem::path> steam_folders() {
    std::vector<std::filesystem::path> out;
    std::set<std::filesystem::path> seen;
    if (home().empty()) return out;
    for (auto below : {".steam/steam", ".steam/root", ".local/share/Steam", ".steam/debian-installation", ".var/app/com.valvesoftware.Steam/.local/share/Steam",
                       ".var/app/com.valvesoftware.Steam/data/Steam", "snap/steam/common/.local/share/Steam"}) {
        std::error_code ec;
        const auto at = std::filesystem::canonical(home() / below, ec);
        if (!ec && std::filesystem::is_directory(at / "steamapps", ec) && seen.insert(at).second) out.push_back(at);
    }
    return out;
}

std::filesystem::path steam_path() {
    const auto all = steam_folders();
    return all.empty() ? std::filesystem::path() : all.front();
}

std::vector<std::filesystem::path> steam_libraries(const std::filesystem::path& steam);

// the other Steams, GOG's installer ("<name>/game") and Heroic
std::vector<std::filesystem::path> other_places() {
    std::vector<std::filesystem::path> out;
    for (auto& lib : steam_library_folders()) out.push_back(lib / "steamapps" / "common" / kSteamFolder);
    if (home().empty()) return out;
    for (auto below : {"GOG Games", "Games/Heroic", "Games"}) {
        out.push_back(home() / below / kSteamFolder / "game");
        out.push_back(home() / below / kSteamFolder);
    }
    return out;
}
#endif

bool skip_loose(const std::string& key) {
    if (key == "content.xml") return true;
    auto dot = key.rfind('.');
    std::string ext = dot == std::string::npos ? "" : key.substr(dot);
    return ext == ".cat" || ext == ".dat" || ext == ".sig";
}

// the Steam folder itself, then every library libraryfolders.vdf names
std::vector<std::filesystem::path> steam_libraries(const std::filesystem::path& steam) {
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
    return libs;
}

}  // namespace

bool is_game_folder(const std::filesystem::path& p) {
    std::error_code ec;
    return std::filesystem::exists(p / "01.cat", ec) && std::filesystem::exists(p / "version.dat", ec);
}

std::filesystem::path find_steam_folder() { return steam_path(); }

#ifdef _WIN32
std::vector<std::filesystem::path> steam_library_folders() { return steam_libraries(steam_path()); }
#else
std::vector<std::filesystem::path> steam_library_folders() {
    std::vector<std::filesystem::path> out;
    std::set<std::filesystem::path> seen;
    for (auto& steam : steam_folders())
        for (auto& lib : steam_libraries(steam)) {
            std::error_code ec;
            const auto at = std::filesystem::canonical(lib, ec);
            if (!ec && seen.insert(at).second) out.push_back(at);
        }
    return out;
}
#endif

std::filesystem::path find_game_folder() {
    if (const char* env = std::getenv("X4KIT_GAME"); env && *env) return std::filesystem::path(env);
    for (auto& lib : steam_libraries(steam_path())) {
        auto cand = lib / "steamapps" / "common" / kSteamFolder;
        if (is_game_folder(cand)) return cand;
    }
    for (auto& cand : other_places())
        if (is_game_folder(cand)) return cand;
    return {};
}

std::filesystem::path game_folder_near(const std::filesystem::path& p) {
    if (p.empty()) return {};
    if (is_game_folder(p)) return p;
    for (auto below : {"", "common", "steamapps/common"})
        if (auto cand = p / below / kSteamFolder; is_game_folder(cand)) return cand;
    auto up = p;
    for (int i = 0; i < 4 && up.has_relative_path(); ++i)
        if (up = up.parent_path(); is_game_folder(up)) return up;
    return {};
}

std::vector<std::filesystem::path> find_workshop_folders(const std::filesystem::path& steam) {
    std::vector<std::filesystem::path> out;
    std::set<std::string> seen;  // the Steam folder is often listed again as library "0"
    for (auto& lib : steam_libraries(steam.empty() ? steam_path() : steam)) {
        auto dir = lib / "steamapps" / "workshop" / "content" / "392160";
        std::error_code ec;
        if (!std::filesystem::is_directory(dir, ec)) continue;
        auto canon = std::filesystem::weakly_canonical(dir, ec);
        if (seen.insert(normalize_path((ec ? dir : canon).generic_string())).second) out.push_back(dir);
    }
    return out;
}

std::vector<Extension> scan_workshop(const std::filesystem::path& dir, std::vector<std::string>& warnings) {
    std::vector<Extension> out;
    std::error_code ec;
    for (auto& de : std::filesystem::directory_iterator(dir, ec)) {
        auto item = de.path().filename().string();
        // Steam names the folder after the item's PublishedFileId; anything else is not an item
        if (!de.is_directory() || item.empty() || item.size() > 20 ||
            item.find_first_not_of("0123456789") != std::string::npos)
            continue;
        // X4.exe reads workshop://extensions/ws_<n>/content.xml: the manifest sits at the item's root
        if (!std::filesystem::exists(de.path() / "content.xml")) {
            warnings.push_back("workshop item " + item + " (" + de.path().string() + ") has no content.xml at its root");
            continue;
        }
        try {
            auto e = parse_extension(de.path());
            e.id = "ws_" + item;  // the game's id for the item (ws_%llu in X4.exe), whatever content.xml says
            e.workshop = item;
            out.push_back(std::move(e));
        } catch (const Error& e) {
            warnings.push_back(e.what());
        }
    }
    return out;
}

std::string FileRef::origin() const {
    switch (source) {
        case Source::GameCatalog: return catalog->cat_path().filename().string();
        case Source::ExtCatalog:
        case Source::SubstCatalog: return owner + "/" + catalog->cat_path().filename().string();
        case Source::SubstLoose: return owner + "/subst/" + path + " (loose)";
        default: {
            // an extension's own file carries its extensions/<id>/ prefix as virtual path; name it once
            std::string prefix = "extensions/" + normalize_path(owner) + "/";
            return owner + "/" + (path.starts_with(prefix) ? path.substr(prefix.size()) : path) + " (loose)";
        }
    }
}

std::size_t MergeResult::errors() const {
    std::size_t n = 0;
    for (auto& s : steps) n += s.report.errors();
    return n;
}

FileTable::const_iterator::const_iterator(const FileTable& t, Map::const_iterator under, Map::const_iterator over)
    : under_(under), under_end_(t.under_->end()), over_(over), over_end_(t.over_.end()) {
    settle();
}

void FileTable::const_iterator::settle() {
    if (over_ == over_end_) from_over_ = false;
    else from_over_ = under_ == under_end_ || over_->first <= under_->first;
}

FileTable::const_iterator& FileTable::const_iterator::operator++() {
    if (from_over_) {
        if (under_ != under_end_ && under_->first == over_->first) ++under_;
        ++over_;
    } else {
        ++under_;
    }
    settle();
    return *this;
}

FileTable::const_iterator FileTable::find(const std::string& path) const {
    auto it = lower_bound(path);
    return it != end() && it->first == path ? it : end();
}

const VirtualFile& FileTable::at(const std::string& path) const {
    auto over = over_.find(path);
    return over != over_.end() ? over->second : under_->at(path);
}

VirtualFile& FileTable::edit(const std::string& path) {
    auto [it, fresh] = over_.try_emplace(path);
    if (fresh) {
        if (auto below = under_->find(path); below != under_->end()) it->second = below->second;
        else ++added_;
    }
    return it->second;
}

// "900" of version.dat; 0 when it is no number
static int version_number(const std::string& text) {
    int n = 0;
    auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);
    return ec == std::errc() && end == text.data() + text.size() ? n : 0;
}

GameFs::Layer GameFs::read_layer(const Extension& e, bool project, int version) {
    Layer l;
    l.project = project;
    l.owner = e.id;
    l.dir = e.dir;
    for (auto& cat : list_catalogs(e.folder, "ext_", version)) l.ext.push_back(std::make_shared<Catalog>(Catalog::open(cat)));
    for (auto& cat : list_catalogs(e.folder, "subst_", version)) l.subst.push_back(std::make_shared<Catalog>(Catalog::open(cat)));
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(e.folder, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        // dot folders and files (.git, editor state) are never game content
        if (it->path().filename().string().starts_with(".")) {
            if (it->is_directory()) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file()) continue;
        // by its name here, not relative(): that follows a link, and Vortex can deploy every file of a mod as one
        auto key = normalize_path(it->path().lexically_relative(e.folder).generic_string());
        if (skip_loose(key)) continue;
        // a project keeps its substitutes under subst/ (packed into subst_01.cat, docs/PROJECTS.md)
        if (project && key.starts_with("subst/")) l.subst_loose[key.substr(6)] = it->path();
        else l.loose[key] = it->path();
    }
    return l;
}

std::unique_ptr<GameFs> GameFs::open(const GameFsOptions& options, const GameFs* without) {
    auto fs = std::unique_ptr<GameFs>(new GameFs());
    fs->game_ = options.game.empty() ? find_game_folder() : options.game;
    if (fs->game_.empty()) throw Error("X4 not found: pass --game <folder> or set X4KIT_GAME");
    if (!is_game_folder(fs->game_)) throw Error(fs->game_.string() + " is not an X4 folder (no 01.cat / version.dat)");


    // explicit folders first: on a duplicate id the first one wins, so an open project shadows its installed build
    std::set<std::string> forced;
    for (auto& folder : options.extension_folders) {
        fs->all_.push_back(parse_extension(folder));
        forced.insert(normalize_path(fs->all_.back().id));
        fs->projects_.insert(normalize_path(fs->all_.back().id));
    }
    auto installed = scan_extensions(fs->game_ / "extensions", fs->warnings_, &fs->bad_);
    fs->all_.insert(fs->all_.end(), installed.begin(), installed.end());
    for (auto& dir : options.extension_dirs) {
        auto more = scan_extensions(dir, fs->warnings_, &fs->bad_);
        fs->all_.insert(fs->all_.end(), more.begin(), more.end());
    }
    // last: a copy of the same id in extensions\ (the game's WorkshopSync, a local build) is found first and wins
    if (options.workshop)
        for (auto& dir : find_workshop_folders(options.steam)) {
            auto more = scan_workshop(dir, fs->warnings_);
            fs->all_.insert(fs->all_.end(), more.begin(), more.end());
        }
    std::set<std::string> wanted, excluded;
    for (auto& id : options.extension_ids) wanted.insert(normalize_path(id));
    for (auto& id : options.exclude_ids) excluded.insert(normalize_path(id));
    const auto player = read_user_extension_state(options.user_folder);
    std::vector<Extension> active;
    std::set<std::string> seen;
    for (auto& e : fs->all_) {
        auto key = normalize_path(e.id);
        // before the ids are compared: it must not take the place of the real one. (An open project may lie anywhere.)
        if (!fs->projects_.contains(key) && !id_fits_folder(e)) {
            fs->warnings_.push_back(e.id + " in " + e.folder.string() + ": names beginning with ego_ are Egosoft's; the game does not load it");
            continue;
        }
        if (!seen.insert(key).second) {
            fs->warnings_.push_back("duplicate extension id " + e.id + " in " + e.folder.string() + "; the first one is used");
            continue;
        }
        if (excluded.contains(key)) continue;
        bool on = false;
        if (auto o = std::find_if(options.overrides.begin(), options.overrides.end(), [&](auto& kv) { return normalize_path(kv.first) == key; });
            o != options.overrides.end() && !forced.contains(key) && options.select == ExtensionSelect::Manifest) {
            if (o->second) active.push_back(e);
            continue;
        }
        on = forced.contains(key) || options.select == ExtensionSelect::All ||
                  (options.select == ExtensionSelect::Manifest &&
                   (player.contains(e.id) ? player.at(e.id) : e.enabled)) ||
                  (options.select == ExtensionSelect::List && wanted.contains(key));
        if (on) active.push_back(e);
    }
    fs->active_ = x4::load_order(std::move(active), fs->warnings_, &fs->left_out_, version_number(fs->game_version()), fs->projects_);

    if (without && fs->lay_over(*without)) return fs;

    for (auto& cat : list_catalogs(fs->game_, "")) fs->base_.push_back(std::make_shared<Catalog>(Catalog::open(cat)));
    std::vector<Extension> readable;
    const int version = version_number(fs->game_version());
    for (auto& e : fs->active_) {
        const bool project = fs->projects_.contains(normalize_path(e.id));
        try {
            fs->layers_.push_back(read_layer(e, project, version));
            readable.push_back(e);
        } catch (const std::exception& error) {
            // somebody else's broken mod must not keep the game from opening; the open project says what is wrong with it
            if (project) throw;
            fs->warnings_.push_back(e.id + " is left out: " + error.what());
            fs->left_out_[e.id] = {LeftOut::Unreadable, error.what()};
        }
    }
    fs->active_ = std::move(readable);
    fs->build_index();
    return fs;
}

static const std::string kLanguage = "t/0001-l";

GameViews open_views(const GameFsOptions& options) {
    GameViews v;
    if (options.extension_folders.size() != 1) {
        v.with = v.without = GameFs::open(options);
        return v;
    }
    v.project = parse_extension(options.extension_folders[0]).id;
    auto o = options;
    o.extension_folders.clear();
    o.exclude_ids.push_back(v.project);
    v.without = GameFs::open(o);
    v.with = GameFs::open(options, v.without.get());
    return v;
}

// one view of the extension's own files: later catalogs win and a 0-byte entry takes the file away; the game reads a
// loose file only where no catalog has the path (docs/formats/catalog.md), but the open project's loose files are the work
std::map<std::string, FileRef> GameFs::own_files(const Layer& l) {
    std::map<std::string, FileRef> own;
    for (auto& cat : l.ext)
        for (auto& e : cat->entries()) {
            if (e.size == 0) own.erase(e.key);
            else own[e.key] = {e.key, l.owner, Source::ExtCatalog, cat.get(), &e, {}, e.size};
        }
    for (auto& [key, p] : l.loose) {
        if (!l.project && own.contains(key)) continue;
        std::error_code ec;
        own[key] = {key, l.owner, Source::Loose, nullptr, nullptr, p, std::filesystem::file_size(p, ec)};
    }
    return own;
}

bool GameFs::lay_over(const GameFs& without) {
    if (without.game_ != game_ || projects_.size() != 1) return false;
    // the other extensions, and their order, have to be the same
    std::vector<std::string> before;
    const Extension* project = nullptr;
    std::set<std::string> after;
    std::size_t at = 0;
    for (auto& e : active_) {
        if (projects_.contains(normalize_path(e.id))) {
            project = &e;
            continue;
        }
        if (at >= without.active_.size() || without.active_[at].id != e.id || without.active_[at].folder != e.folder) return false;
        ++at;
        if (project) after.insert(e.id);
    }
    if (!project || at != without.active_.size()) return false;
    Layer l = read_layer(*project, true, version_number(game_version()));
    // a substitute can bring a path into the base game, which changes what other extensions' files there are
    if (!l.subst.empty() || !l.subst_loose.empty()) return false;

    base_ = without.base_;
    layers_ = without.layers_;
    tombstones_ = without.tombstones_;
    files_ = without.files_;
    second_ = without.second_;
    const std::string prefix = "extensions/" + normalize_path(l.dir) + "/";
    for (auto& [key, ref] : own_files(l)) {
        auto below = without.files_.find(key);
        if ((below != without.files_.end() && below->second.base) || key.starts_with("extensions/")) {
            auto& vf = files_.edit(key);
            vf.path = key;
            vf.patches.insert(std::find_if(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return after.contains(p.owner); }), ref);
            add_second(l, ref);
        } else {
            FileRef r = ref;
            r.path = prefix + key;
            auto& vf = files_.edit(r.path);
            vf.path = r.path;
            if (vf.base) vf.patches.push_back(r);
            else vf.base = r;
        }
    }
    if (const auto neutral = files_.find(prefix + "t/0001.xml"); neutral != files_.end() && neutral->second.base) {
        const FileRef ref = *neutral->second.base;
        std::vector<std::string> languages;
        for (auto it = files_.lower_bound(kLanguage); it != files_.end() && it->first.starts_with(kLanguage); ++it)
            if (it->second.base && std::none_of(it->second.patches.begin(), it->second.patches.end(), [&](auto& p) { return p.owner == l.owner; })) languages.push_back(it->first);
        for (auto& path : languages) {
            auto& vf = files_.edit(path);
            vf.patches.insert(std::find_if(vf.patches.begin(), vf.patches.end(), [&](auto& p) { return after.contains(p.owner); }), ref);
        }
    }
    l.loose.clear();
    layers_.push_back(std::move(l));
    return true;
}

void GameFs::add_second(const Layer& l, const FileRef& own) {
    if (own.path.ends_with(".xml")) return;
    FileRef r = own;
    r.path = "extensions/" + normalize_path(l.dir) + "/" + own.path;
    auto& vf = second_[r.path];
    vf.path = r.path;
    vf.base = std::move(r);
}

void GameFs::build_index() {
    FileTable::Map files;
    auto add_base = [&](FileRef r) {
        auto& vf = files[r.path];
        vf.path = r.path;
        vf.base = std::move(r);
    };
    for (auto& cat : base_)
        for (auto& e : cat->entries()) {
            // a 0-byte entry over a file of an earlier catalog deletes it: how a patch moved files out of the base
            // game (07.cat empties the transdrone container files the Terran DLC now ships)
            if (e.size == 0 && files.contains(e.key)) {
                files.erase(e.key);
                ++tombstones_;
                continue;
            }
            add_base({e.key, "", Source::GameCatalog, cat.get(), &e, {}, e.size});
        }
    // substitutions replace base files whatever the extension order of the patches (later ones win among themselves)
    for (auto& l : layers_)
        for (auto& cat : l.subst)
            for (auto& e : cat->entries()) {
                if (e.size == 0) tombstones_ += files.erase(e.key);
                else add_base({e.key, l.owner, Source::SubstCatalog, cat.get(), &e, {}, e.size});
            }
    for (auto& l : layers_)
        for (auto& [key, p] : l.subst_loose) {
            std::error_code ec;
            add_base({key, l.owner, Source::SubstLoose, nullptr, nullptr, p, std::filesystem::file_size(p, ec)});
        }

    for (auto& l : layers_) {
        auto own = own_files(l);
        const std::string prefix = "extensions/" + normalize_path(l.dir) + "/";
        for (auto& [key, ref] : own) {
            auto it = files.find(key);
            bool targets_existing = (it != files.end() && it->second.base) || key.starts_with("extensions/");
            if (targets_existing) {
                auto& vf = files[key];
                vf.path = key;
                vf.patches.push_back(ref);
                add_second(l, ref);
            } else {
                // a file the base does not have: it is the extension's own, addressed through its folder
                FileRef r = ref;
                r.path = prefix + key;
                auto& vf = files[r.path];
                vf.path = r.path;
                if (vf.base) vf.patches.push_back(r);
                else vf.base = r;
            }
        }
        if (const auto neutral = files.find(prefix + "t/0001.xml"); neutral != files.end() && neutral->second.base)
            for (auto it = files.lower_bound(kLanguage); it != files.end() && it->first.starts_with(kLanguage); ++it)
                if (it->second.base && !own.contains(it->first)) it->second.patches.push_back(*neutral->second.base);
    }
    files_ = FileTable(std::move(files));
    for (auto& l : layers_) l.loose.clear(), l.subst_loose.clear();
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
    const auto key = normalize_path(path);
    if (auto it = files_.find(key); it != files_.end()) return &it->second;
    auto it = second_.find(key);
    return it == second_.end() ? nullptr : &it->second;
}

std::vector<std::uint8_t> GameFs::read(const FileRef& f) const {
    if (f.source != Source::Loose && f.source != Source::SubstLoose) return f.catalog->read(*f.entry);
    std::ifstream in(f.loose, std::ios::binary);
    if (!in) throw Error("cannot open " + f.loose.string());
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
}

const char* to_string(Overlap::Kind k) {
    switch (k) {
        case Overlap::Kind::SameAttribute: return "same attribute";
        case Overlap::Kind::SameNode: return "same node";
        case Overlap::Kind::Overrides: return "overrides";
        default: return "builds on";
    }
}

namespace {

// what each extension changed so far in one merge, by target path
class OverlapTracker {
public:
    void add(const std::string& ext, const OpResult& r, std::vector<Overlap>& out) {
        auto report = [&](Overlap::Kind k, const Rec& e) {
            out.push_back({k, r.target, e.ext, ext, e.sel, r.sel});
        };
        // the same target
        for (auto [it, end] = recs_.equal_range(r.target); it != end; ++it) {
            const Rec& e = it->second;
            if (e.ext == ext) continue;
            if (e.touch == Touch::Attribute && r.touch == Touch::Attribute) report(Overlap::Kind::SameAttribute, e);
            else if (e.touch == Touch::Node && r.touch == Touch::Node) report(Overlap::Kind::SameNode, e);
            else if (e.touch == Touch::Node) report(Overlap::Kind::BuildsOn, e);       // into what it replaced
            else if (r.touch == Touch::Node) report(Overlap::Kind::Overrides, e);      // replaces what it added into
        }
        // inside an element another extension replaced
        for (auto& a : r.ancestors)
            for (auto [it, end] = recs_.equal_range(a); it != end; ++it)
                if (it->second.ext != ext && it->second.touch == Touch::Node) report(Overlap::Kind::BuildsOn, it->second);
        // replacing or removing an element another extension changed inside
        if (r.touch == Touch::Node) {
            const std::string prefix = r.target + "/";
            for (auto it = recs_.lower_bound(prefix); it != recs_.end() && it->first.starts_with(prefix); ++it)
                if (it->second.ext != ext) report(Overlap::Kind::Overrides, it->second);
        }
        recs_.emplace(r.target, Rec{ext, r.touch, r.sel});
    }

private:
    struct Rec {
        std::string ext;
        Touch touch;
        std::string sel;
    };
    std::multimap<std::string, Rec> recs_;
};

}  // namespace

XmlDoc GameFs::patch_document(const FileRef& p, std::string& why) const {
    const auto bytes = read(p);
    const auto name = p.origin() + ":" + p.path;
    try {
        auto doc = parse_xml(bytes, name);
        const auto fault = xml_fault({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        if (fault.empty()) return doc;
        why = name + ":" + fault;
    } catch (const Error& e) {
        why = e.what();
    }
    return nullptr;
}

bool GameFs::opens(std::string_view path) const {
    const auto vf = find(path);
    return (vf && vf->base) || own_file(path);
}

std::optional<FileRef> GameFs::own_file(std::string_view path) const {
    const std::string p = normalize_path(path);
    if (!p.starts_with("extensions/")) return std::nullopt;
    const auto slash = p.find('/', 11);
    if (slash == std::string::npos) return std::nullopt;
    std::string id = p.substr(11, slash - 11);
    const auto vf = find(p.substr(slash + 1));
    if (!vf) return std::nullopt;
    for (auto& e : active_)  // (files know their owner by its id, which need not be the folder's name: ws_<item>)
        if (normalize_path(e.dir) == id) {
            id = normalize_path(e.id);
            break;
        }
    std::optional<FileRef> out;
    if (vf->base && normalize_path(vf->base->owner) == id) out = *vf->base;
    for (auto& f : vf->patches)
        if (normalize_path(f.owner) == id) out = f;
    return out;
}

std::vector<FileRef> GameFs::lost_patches(const VirtualFile& vf, const std::function<bool()>& named) const {
    std::vector<FileRef> out;
    if (vf.base || !vf.path.ends_with(".xml")) return out;
    // (a DLC's libraries/jobs.xml is merged into the game's, as every extension's own is, and never opened by the long name: whatever
    // another one puts there is lost, patch or whole file)
    if (vf.path.starts_with("extensions/"))
        if (const auto slash = vf.path.find('/', 11); slash != std::string::npos)
            if (const auto merged = find(vf.path.substr(slash + 1)); merged && merged->base && !named()) return vf.patches;
    for (auto& p : vf.patches) {
        std::string why;
        const auto doc = patch_document(p, why);
        if (doc && !is_diff_document(*doc)) return {};
        out.push_back(p);
    }
    const auto own = own_file(vf.path);
    if (!own) return out;
    std::string why;
    const auto doc = patch_document(*own, why);
    if (!doc || is_diff_document(*doc)) return out;
    return {};
}

MergeResult GameFs::merge_xml(std::string_view path, NonDiffMode mode, bool overlaps) const {
    auto vf = find(path);
    if (!vf || !vf->base) throw Error(std::string(path) + ": no such file (or only patches for it)");
    return merge_over(*vf->base, vf->path, vf->patches, mode, overlaps);
}

std::unique_ptr<pugi::xml_document> GameFs::merge_for_edit(std::string_view path) const {
    const auto vf = find(path);
    // (a mod's index may name a file in the mod's own folder that stands there for one of the game: index_file_exists)
    if ((!vf || !vf->base) && own_file(path)) return std::move(merge_own(path).doc);
    if (!vf || !vf->base) throw Error(std::string(path) + ": no such file (or only patches for it)");
    auto ours = [&](const FileRef& f) { return projects_.contains(normalize_path(f.owner)); };
    auto patches = vf->patches;
    if (ours(*vf->base) && vf->path.starts_with("extensions/")) std::erase_if(patches, [&](auto& p) { return !ours(p); });
    else std::stable_partition(patches.begin(), patches.end(), [&](auto& p) { return !ours(p); });
    return std::move(merge_over(*vf->base, vf->path, patches, NonDiffMode::Append, false).doc);
}

std::unique_ptr<pugi::xml_document> GameFs::merge_without(std::string_view path, const std::function<bool(const std::string& owner)>& left_out) const {
    const auto vf = find(path);
    const auto own = !vf || !vf->base ? own_file(path) : vf->base;
    if (!own) throw Error(std::string(path) + ": no such file (or only patches for it)");
    auto patches = vf ? vf->patches : std::vector<FileRef>();
    std::erase_if(patches, [&](auto& p) { return left_out(p.owner); });
    return std::move(merge_over(*own, normalize_path(path), patches, NonDiffMode::Append, false).doc);
}

MergeResult GameFs::merge_own(std::string_view path, NonDiffMode mode, bool overlaps) const {
    const auto own = own_file(path);
    if (!own) throw Error(std::string(path) + ": no such file");
    const auto vf = find(path);
    return merge_over(*own, normalize_path(path), vf ? vf->patches : std::vector<FileRef>(), mode, overlaps);
}

MergeResult GameFs::merge_over(const FileRef& base, const std::string& at, const std::vector<FileRef>& patches, NonDiffMode mode, bool overlaps) const {
    OverlapTracker tracker;
    MergeResult res;
    res.doc = parse_xml(read(base), base.origin() + ":" + at);
    if (base.source == Source::SubstCatalog || base.source == Source::SubstLoose) {
        MergeStep s;
        s.file = base;
        s.replaced = true;
        res.steps.push_back(std::move(s));
    }
    for (auto& p : patches) {
        MergeStep s;
        s.file = p;
        std::string why;
        const auto doc = patch_document(p, why);
        if (!doc) {  // (one failed operation, so that everything that lists or counts errors names it)
            OpResult bad;
            bad.message = std::move(why);
            s.report.ops.push_back(std::move(bad));
        } else if (is_diff_document(*doc)) {
            s.report = apply_diff(*res.doc, doc->document_element(), overlaps);
            if (overlaps)
                for (auto& r : s.report.ops)
                    if (r.touch != Touch::None) tracker.add(p.owner, r, res.overlaps);
        } else if (mode == NonDiffMode::Append && append_whole(*res.doc, *doc)) {
            s.appended = true;
        } else {
            s.ignored = true;
        }
        res.steps.push_back(std::move(s));
    }
    return res;
}

}  // namespace x4
