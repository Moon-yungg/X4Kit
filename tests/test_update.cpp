// X4Kit's own updates (host/update_feed.h, update_install.h) and finding the game folder a player means
#include <filesystem>
#include <fstream>

#include "check.h"
#include "update_feed.h"
#ifdef _WIN32
#include "update_install.h"
#endif
#include "x4/error.h"
#include "x4/gamefs.h"

namespace fs = std::filesystem;
using namespace x4host;

namespace {

void put(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

struct Folder {
    fs::path root = fs::temp_directory_path() / "x4kit_test_update";
    Folder() { fs::remove_all(root); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

std::string feed(std::string url = std::string(kReleases) + "download/v1.0.0/X4Kit.zip", std::string sha = std::string(64, 'A'), std::string size = "10", std::string build = "7") {
    return "{\"version\":\"1.0.0\",\"build\":" + build + ",\"url\":\"" + url + "\",\"page\":\"https://example.com/\",\"sha256\":\"" + sha + "\",\"size\":" + size + ",\"notes\":\"n\"}";
}

bool refused(const std::string& text, bool test = false) {
    try {
        parse_update_feed(text, test);
        return false;
    } catch (const x4::Error&) {
        return true;
    }
}

}  // namespace

TEST(update_versions) {
    CHECK(compare_versions("0.10.1", "0.9") > 0);
    CHECK(compare_versions("1.0", "1.0.0") == 0);
    CHECK(compare_versions("1.0.0-beta", "1.0.0") == 0);
    CHECK(compare_versions("99999999999999999999999", "2") > 0);
    CHECK(is_update({"0.9.0", 3}, {"0.9.0", 4}));
    CHECK(is_update({"0.9.0", 9}, {"1.0.0", 4}));
    CHECK(!is_update({"0.9.0", 4}, {"0.9.0", 4}));
    CHECK(!is_update({"0.9.0", 0}, {"1.0.0", 4}));  // built by oneself
    CHECK(!is_update({"1.0.0", 3}, {"0.9.0", 4}));  // the feed was set back
}

TEST(update_feed_is_checked) {
    const auto o = parse_update_feed(feed());
    CHECK(o.build.build == 7 && o.size == 10 && o.sha256 == std::string(64, 'a'));
    CHECK(o.page.empty());  // (not a page of X4Kit's releases)
    CHECK(refused("") && refused("[]") && refused("{}") && refused("{\"version\":1}"));
    CHECK(refused(feed("https://example.com/X4Kit.zip")));
    CHECK(refused(feed("http://github.com/Moon-yungg/X4Kit-Releases/releases/x.zip")));
    CHECK(refused(feed(std::string(kReleases) + "../../other/x.zip")));
    CHECK(refused(feed("file:///C:/x.zip")) && !refused(feed("file:///C:/x.zip"), true));
    CHECK(refused(feed(std::string(kReleases) + "x.zip", "abc")));
    for (auto bad : {"0", "-5", "1.5", "99999999999", "\"10\""}) CHECK(refused(feed(std::string(kReleases) + "x.zip", std::string(64, 'a'), bad)));
    CHECK(refused(feed(std::string(kReleases) + "x.zip", std::string(64, 'a'), "10", "0")));
}

#ifdef _WIN32  // (on Linux X4Kit is one file, which linux/updates.cjs replaces)
TEST(update_install_and_undo) {
    Folder f;
    const auto staged = f.root / "staged", app = f.root / "app";
    put(staged / "X4Kit.exe", "new");
    put(staged / "web" / "index.html", "new page");
    put(staged / "web" / "assets" / "b.js", "b");
    put(app / "X4Kit.exe", "old");
    put(app / "web" / "index.html", "old page");
    put(app / "web" / "assets" / "a.js", "a");
    put(app / "mine.txt", "mine");
    CHECK_EQ(install_update(staged, app), std::string());
    CHECK(text(app / "X4Kit.exe") == "new" && text(app / "web" / "index.html") == "new page" && text(app / "web" / "assets" / "b.js") == "b");
    CHECK(!fs::exists(app / "web" / "assets" / "a.js"));  // the page before's
    CHECK_EQ(text(app / "mine.txt"), std::string("mine"));
    CHECK(fs::exists(app / ".x4kit-replaced-1" / "X4Kit.exe"));

    // one file cannot be moved: everything as before, also with the last update's folder still held
    put(staged / "x4kit-cli.exe", "new cli");
    put(app / "x4kit-cli.exe", "old cli");
    put(staged / "X4Kit.exe", "newer");
    put(app / "web" / "assets" / "c.js", "c");
    {
        std::ifstream held(app / "x4kit-cli.exe", std::ios::binary), before(app / ".x4kit-replaced-1" / "X4Kit.exe", std::ios::binary);
        CHECK(install_update(staged, app).find("x4kit-cli.exe") != std::string::npos);
    }
    CHECK(text(app / "X4Kit.exe") == "new" && text(app / "x4kit-cli.exe") == "old cli" && text(app / "web" / "assets" / "c.js") == "c");
    remove_replaced(app);
    CHECK(!fs::exists(app / ".x4kit-replaced-1") && !fs::exists(app / ".x4kit-replaced-2"));
    CHECK(!install_update(f.root / "missing", app).empty());
}
#endif

TEST(game_folder_a_player_means) {
    Folder f;
    const auto game = f.root / "Steam" / "steamapps" / "common" / "X4 Foundations";
    put(game / "01.cat", "");
    put(game / "version.dat", "800");
    fs::create_directories(game / "extensions" / "ego_dlc_split");
    for (auto p : {game, game / "X4.exe", game / "extensions" / "ego_dlc_split", game.parent_path(), f.root / "Steam" / "steamapps", f.root / "Steam"})
        CHECK(x4::game_folder_near(p) == game);
    CHECK(x4::game_folder_near(f.root).empty());
    CHECK(x4::game_folder_near({}).empty());
}
