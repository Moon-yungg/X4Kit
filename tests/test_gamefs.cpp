#include <fstream>
#include <set>

#include "check.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/text.h"

namespace {

struct FakeGame {
    std::filesystem::path root;
    FakeGame() {
        root = std::filesystem::temp_directory_path() /
               ("x4kit-game-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "src");
        put(root / "version.dat", "800");
    }
    ~FakeGame() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    static void put(const std::filesystem::path& p, std::string_view text) {
        std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    // a base catalog with the given files
    void base(const std::string& cat, std::vector<std::pair<std::string, std::string>> files) {
        std::vector<x4::CatalogInput> in;
        for (auto& [path, text] : files) {
            auto src = root / "src" / (cat + std::to_string(in.size()));
            put(src, text);
            in.push_back({path, src});
        }
        x4::write_catalog(root / cat, in);
    }
    void ext(const std::string& id, const std::string& deps, std::vector<std::pair<std::string, std::string>> files) {
        auto dir = root / "extensions" / id;
        put(dir / "content.xml", "<content id=\"" + id + "\" version=\"100\">" + deps + "</content>");
        for (auto& [path, text] : files) put(dir / path, text);
    }
};

const char* kWares = "<wares><ware id='a' price='1'><production time='5'/></ware><ware id='b' price='2'/></wares>";

}  // namespace

TEST(gamefs_layers_deletions_and_new_files) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}, {"assets/old.xml", "<old/>"}});
    g.base("02.cat", {{"assets/old.xml", ""}});  // a 0-byte entry deletes the earlier file
    g.ext("mod_a", "", {{"md/new_script.xml", "<mdscript name='x'/>"},
                         {"libraries/wares.xml", "<diff><replace sel=\"//ware[@id='a']/@price\">10</replace></diff>"}});
    x4::GameFsOptions o;
    o.game = g.root;
    auto fs = x4::GameFs::open(o);
    CHECK_EQ(fs->tombstones(), std::size_t(1));
    CHECK(fs->find("assets/old.xml") == nullptr);
    CHECK(fs->find("extensions/mod_a/md/new_script.xml") != nullptr);  // not in the base: the extension's own
    auto m = fs->merge_xml("libraries/wares.xml");
    CHECK_EQ(m.errors(), std::size_t(0));
    CHECK_EQ(std::string(m.doc->select_node("//ware[@id='a']/@price").attribute().value()), std::string("10"));
}

TEST(gamefs_overlaps_between_extensions) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    // a loads first (b depends on it): b sees and changes what a did
    g.ext("a", "", {{"libraries/wares.xml",
                     "<diff><replace sel=\"//ware[@id='a']/@price\">10</replace>"
                     "<replace sel=\"//ware[@id='b']\"><ware id='b' price='3'/></replace>"
                     "<add sel=\"//ware[@id='a']/production\" type=\"@amount\">4</add></diff>"}});
    g.ext("b", "<dependency id=\"a\"/>",
          {{"libraries/wares.xml",
            "<diff><replace sel=\"//ware[@id='a']/@price\">20</replace>"       // same attribute
            "<add sel=\"//ware[@id='b']\" type=\"@volume\">1</add>"            // builds on a's replacement
            "<remove sel=\"//ware[@id='a']/production\"/></diff>"}});         // overrides a's attribute inside
    x4::GameFsOptions o;
    o.game = g.root;
    auto fs = x4::GameFs::open(o);
    auto m = fs->merge_xml("libraries/wares.xml", x4::NonDiffMode::Append, true);
    CHECK_EQ(m.errors(), std::size_t(0));
    int same = 0, builds = 0, overrides = 0;
    for (auto& ov : m.overlaps) {
        CHECK_EQ(ov.earlier, std::string("a"));
        CHECK_EQ(ov.later, std::string("b"));
        same += ov.kind == x4::Overlap::Kind::SameAttribute;
        builds += ov.kind == x4::Overlap::Kind::BuildsOn;
        overrides += ov.kind == x4::Overlap::Kind::Overrides;
    }
    CHECK_EQ(same, 1);
    CHECK_EQ(builds, 1);
    CHECK_EQ(overrides, 1);
    CHECK_EQ(m.overlaps.size(), std::size_t(3));
    auto quiet = fs->merge_xml("libraries/wares.xml");  // not asked: no tracing
    CHECK(quiet.overlaps.empty());
}

TEST(gamefs_project_folder_wins_and_is_active) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    g.ext("p", "", {{"libraries/wares.xml", "<diff><replace sel=\"//ware[@id='a']/@price\">7</replace></diff>"}});
    auto proj = g.root / "work" / "p";
    FakeGame::put(proj / "content.xml", "<content id=\"p\" enabled=\"0\"/>");
    FakeGame::put(proj / "libraries" / "wares.xml", "<diff><replace sel=\"//ware[@id='a']/@price\">8</replace></diff>");
    x4::GameFsOptions o;
    o.game = g.root;
    o.extension_folders = {proj};
    auto fs = x4::GameFs::open(o);
    auto m = fs->merge_xml("libraries/wares.xml");
    CHECK_EQ(std::string(m.doc->select_node("//ware[@id='a']/@price").attribute().value()), std::string("8"));
    o.exclude_ids = {"p"};
    auto without = x4::GameFs::open(o);
    auto m2 = without->merge_xml("libraries/wares.xml");
    CHECK_EQ(std::string(m2.doc->select_node("//ware[@id='a']/@price").attribute().value()), std::string("1"));
}

TEST(gamefs_steam_workshop_items) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    // a fake Steam folder whose libraryfolders.vdf names a second library (paths escaped as Steam writes them)
    auto steam = g.root / "steam";
    auto lib2 = g.root / "lib two";
    std::string escaped;
    for (char c : lib2.string()) escaped += c == '\\' ? std::string("\\\\") : std::string(1, c);
    FakeGame::put(steam / "steamapps" / "libraryfolders.vdf",
                  "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"" + escaped +
                      "\"\n\t}\n}\n");
    auto ws1 = steam / "steamapps" / "workshop" / "content" / "392160";
    auto ws2 = lib2 / "steamapps" / "workshop" / "content" / "392160";
    FakeGame::put(ws1 / "111" / "content.xml", "<content id=\"ws_111\" version=\"100\"/>");
    FakeGame::put(ws1 / "111" / "libraries" / "wares.xml",
                  "<diff><replace sel=\"//ware[@id='a']/@price\">11</replace></diff>");
    // content.xml id that is not the item's: the game still calls it ws_222; it depends on the other item
    FakeGame::put(ws2 / "222" / "content.xml",
                  "<content id=\"my_mod\" version=\"100\"><dependency id=\"ws_111\"/></content>");
    FakeGame::put(ws2 / "222" / "libraries" / "wares.xml",
                  "<diff><replace sel=\"//ware[@id='a']/@price\">22</replace></diff>");
    FakeGame::put(ws2 / "333" / "sub" / "content.xml", "<content id=\"ws_333\"/>");  // not at the root: warned
    FakeGame::put(ws2 / "readme" / "content.xml", "<content id=\"x\"/>");            // not an item number

    auto folders = x4::find_workshop_folders(steam);
    CHECK_EQ(folders.size(), std::size_t(2));

    x4::GameFsOptions o;
    o.game = g.root;
    o.steam = steam;
    auto off = x4::GameFs::open(o);  // off unless asked
    CHECK(off->extensions().empty());

    o.workshop = true;
    auto fs = x4::GameFs::open(o);
    CHECK_EQ(fs->extensions().size(), std::size_t(2));
    CHECK_EQ(fs->load_order().size(), std::size_t(2));
    CHECK_EQ(fs->load_order()[0].id, std::string("ws_111"));
    CHECK_EQ(fs->load_order()[1].id, std::string("ws_222"));
    CHECK_EQ(fs->load_order()[1].workshop, std::string("222"));
    bool warned = false;
    for (auto& w : fs->warnings()) warned |= w.find("333") != std::string::npos;
    CHECK(warned);
    auto m = fs->merge_xml("libraries/wares.xml");
    CHECK_EQ(std::string(m.doc->select_node("//ware[@id='a']/@price").attribute().value()), std::string("22"));
    CHECK_EQ(m.steps.back().file.owner, std::string("ws_222"));

    // the player's choice applies by ws_ id; ws_222 off leaves ws_111's patch
    auto user = g.root / "user";
    FakeGame::put(user / "content.xml", "<content><extension id=\"ws_222\" enabled=\"false\"/></content>");
    o.user_folder = user;
    auto chosen = x4::GameFs::open(o);
    CHECK_EQ(chosen->load_order().size(), std::size_t(1));
    auto m2 = chosen->merge_xml("libraries/wares.xml");
    CHECK_EQ(std::string(m2.doc->select_node("//ware[@id='a']/@price").attribute().value()), std::string("11"));

    // an extensions\ copy with the same id (a synced or local build) is found first and wins
    o.user_folder.clear();
    g.ext("ws_111", "", {{"libraries/wares.xml", "<diff><replace sel=\"//ware[@id='b']/@price\">5</replace></diff>"}});
    // the layout seen in the game (8.00): it syncs items into extensions\<author's folder> with content.xml id ws_<n>
    FakeGame::put(g.root / "extensions" / "fbl" / "content.xml",
                  "<content id=\"ws_444\" version=\"111\" lastupdate=\"1586440720\"/>");
    auto both = x4::GameFs::open(o);
    int seen111 = 0, seen444 = 0;
    for (auto& e : both->load_order()) {
        if (e.id == "ws_111") {
            ++seen111;
            CHECK_EQ(e.folder.parent_path().filename().string(), std::string("extensions"));  // the extensions\ copy
            CHECK_EQ(e.workshop, std::string("111"));
        }
        if (e.id == "ws_444") {
            ++seen444;
            CHECK_EQ(e.workshop, std::string("444"));
        }
    }
    CHECK_EQ(seen111, 1);
    CHECK_EQ(seen444, 1);
}

TEST(gamefs_a_mods_default_texts_fill_other_languages) {
    // a mod without a file for a language has its t/0001.xml read there: a whole file, or (the Star Wars mod) a patch
    // of the language file; a mod with the language's own file keeps that
    FakeGame g;
    g.base("01.cat", {{"t/0001-l044.xml", "<language id='44'><page id='1'><t id='1'>game</t></page></language>"},
                      {"t/0001-l049.xml", "<language id='49'><page id='1'><t id='1'>Spiel</t></page></language>"}});
    g.ext("whole", "", {{"t/0001.xml", "<language id='44'><page id='7'><t id='1'>whole</t><t id='2'>w2</t></page></language>"}});
    g.ext("patch", "", {{"t/0001.xml", "<diff><add sel='/language'><page id='8'><t id='1'>patched</t></page></add></diff>"},
                        {"t/0001-l049.xml", "<diff><add sel='/language'><page id='8'><t id='1'>gepatcht</t></page></add></diff>"}});
    x4::GameFsOptions o;
    o.game = g.root;
    auto fs = x4::GameFs::open(o);
    auto en = x4::TextDb::load(*fs, 44), de = x4::TextDb::load(*fs, 49);
    CHECK(en.raw({7, 1}) && *en.raw({7, 1}) == "whole");
    CHECK(en.raw({8, 1}) && *en.raw({8, 1}) == "patched");
    CHECK(en.raw({1, 1}) && *en.raw({1, 1}) == "game");
    CHECK(de.raw({8, 1}) && *de.raw({8, 1}) == "gepatcht");  // its own German file, not the default
    CHECK(de.raw({7, 2}) && *de.raw({7, 2}) == "w2");  // no German file: the default
}

TEST(gamefs_text_pages_of_two_mods_stay_two_until_they_are_read) {
    // as in the game (123b6e0, 125bb70): the file holds the page twice, so a selector for it is ambiguous, silent or not; the texts are one page
    FakeGame g;
    g.base("01.cat", {{"t/0001-l044.xml", "<language id='44'><page id='1'><t id='1'>game</t></page></language>"}});
    g.ext("a", "", {{"t/0001-l044.xml", "<diff><add sel='/language'><page id='9'><t id='2'>a2</t><t id='4'>a4</t></page></add></diff>"}});
    g.ext("b", "", {{"t/0001-l044.xml", "<language id='44'><page id='9'><t id='3'>b3</t><t id='4'>b4</t></page></language>"}});
    g.ext("c", "", {{"t/0001-l044.xml", "<diff><add sel=\"/language/page[@id='9'][not(t[@id='1'])]\" silent='true'><t id='1'>c1</t></add></diff>"}});
    x4::GameFsOptions o;
    o.game = g.root;
    auto fs = x4::GameFs::open(o);
    const auto m = fs->merge_xml("t/0001-l044.xml");
    CHECK_EQ(m.doc->select_nodes("/language/page[@id='9']").size(), std::size_t(2));
    CHECK(m.steps.back().report.ops.at(0).status == x4::OpStatus::Ambiguous);
    CHECK(m.steps.back().report.ops.at(0).silent);
    const auto en = x4::TextDb::load(*fs, 44);
    CHECK(en.raw({9, 2}) && *en.raw({9, 2}) == "a2");
    CHECK(en.raw({9, 3}) && *en.raw({9, 3}) == "b3");
    CHECK(en.raw({9, 4}) && *en.raw({9, 4}) == "b4");
    CHECK(!en.raw({9, 1}));
}

TEST(gamefs_an_extension_is_known_by_its_folder) {
    // id="SW Interworlds" in the folder starwarsmod_m1: its own files are extensions/starwarsmod_m1/...
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    FakeGame::put(g.root / "extensions" / "starwarsmod_m1" / "content.xml", "<content id='SW Interworlds' version='100'/>");
    FakeGame::put(g.root / "extensions" / "starwarsmod_m1" / "assets" / "ship_macro.xml", "<macros/>");
    x4::GameFsOptions o;
    o.game = g.root;
    auto fs = x4::GameFs::open(o);
    CHECK(fs->find("extensions/starwarsmod_m1/assets/ship_macro.xml") != nullptr);
    CHECK(fs->find("extensions/sw interworlds/assets/ship_macro.xml") == nullptr);
}

TEST(gamefs_x4kits_own_switch_goes_over_the_game) {
    // the editor's setting "extensions": off for X4Kit although the game loads it, and on although it is off there
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    g.ext("on_in_game", "", {});
    FakeGame::put(g.root / "extensions" / "off_in_game" / "content.xml", "<content id='off_in_game' version='100' enabled='0'/>");
    x4::GameFsOptions o;
    o.game = g.root;
    auto ids = [](const x4::GameFs& fs) {
        std::set<std::string> out;
        for (auto& e : fs.load_order()) out.insert(e.id);
        return out;
    };
    CHECK(ids(*x4::GameFs::open(o)) == std::set<std::string>{"on_in_game"});
    o.overrides = {{"on_in_game", false}, {"off_in_game", true}};
    CHECK(ids(*x4::GameFs::open(o)) == std::set<std::string>{"off_in_game"});
}

namespace {
// what two views of the game know about every file, in the order they give them
std::string told(const x4::GameFs& fs) {
    std::string out;
    std::size_t n = 0;
    for (auto& [path, vf] : fs.files()) {
        ++n;
        out += path + "|" + vf.path + "|" + (vf.base ? vf.base->path + "<" + vf.base->origin() : "-");
        for (auto& p : vf.patches) out += " + " + p.path + "<" + p.origin();
        out += "\n";
        CHECK(fs.find(path) == &vf);
        CHECK(&fs.files().at(path) == &vf);
        CHECK(fs.files().lower_bound(path)->first == path);
    }
    CHECK_EQ(n, fs.files().size());
    return out;
}
}  // namespace

TEST(gamefs_a_project_over_the_view_without_it_is_the_same_as_read_anew) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}, {"libraries/z.xml", "<z/>"}, {"a.xml", "<a/>"}});
    const std::string patch = "<diff><add sel=\"/wares\"><ware id='x'/></add></diff>";
    g.ext("aa", "", {{"libraries/wares.xml", patch}, {"md/own.xml", "<x/>"}});
    g.ext("zz", "<dependency id=\"mine\" optional=\"true\"/>", {{"libraries/wares.xml", patch}, {"extensions/mine/md/new.xml", "<diff/>"}});
    const auto mine = g.root / "work" / "mine";
    FakeGame::put(mine / "content.xml", "<content id=\"mine\" version=\"100\"/>");
    FakeGame::put(mine / "libraries" / "wares.xml", patch);
    FakeGame::put(mine / "md" / "new.xml", "<mdscript name='n'/>");
    FakeGame::put(mine / "a.xml", "<diff/>");
    FakeGame::put(mine / "zzz.xml", "<last/>");
    x4::GameFsOptions with;
    with.game = g.root;
    with.extension_folders = {mine};
    auto o = with;
    o.extension_folders.clear();
    o.exclude_ids = {"mine"};
    const auto without = x4::GameFs::open(o);
    const auto before = told(*without);
    const auto anew = told(*x4::GameFs::open(with));
    CHECK_EQ(told(*x4::GameFs::open(with, without.get())), anew);
    CHECK(anew.find("libraries/wares.xml|libraries/wares.xml|libraries/wares.xml<01.cat + libraries/wares.xml<aa/libraries/wares.xml (loose) + "
                    "libraries/wares.xml<mine/libraries/wares.xml (loose) + libraries/wares.xml<zz/libraries/wares.xml (loose)") != std::string::npos);
    CHECK_EQ(told(*without), before);  // the shared part is as it was
    // the view outlives the one it was made from
    {
        auto first = x4::GameFs::open(o);
        auto second = x4::GameFs::open(with, first.get());
        first.reset();
        CHECK_EQ(told(*second), anew);
        CHECK_EQ(second->merge_xml("libraries/wares.xml").errors(), std::size_t(0));
    }
    // a substitute, and another set of extensions: read anew, with the same answer
    FakeGame::put(mine / "subst" / "libraries" / "z.xml", "<z mine='1'/>");
    CHECK_EQ(told(*x4::GameFs::open(with, without.get())), told(*x4::GameFs::open(with)));
    g.ext("late", "", {{"a.xml", "<diff/>"}});
    CHECK_EQ(told(*x4::GameFs::open(with, without.get())), told(*x4::GameFs::open(with)));
}

TEST(gamefs_a_broken_extension_is_left_out) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    g.ext("good", "", {{"md/x.xml", "<x/>"}});
    g.ext("broken", "", {{"ext_01.cat", "nonsense"}});       // (and no .dat)
    g.ext("huge", "", {{"ext_99999999999.cat", "nonsense"}});  // a number no catalog has
    x4::GameFsOptions o;
    o.game = g.root;
    const auto fs = x4::GameFs::open(o);
    CHECK_EQ(fs->load_order().size(), std::size_t(2));
    CHECK(fs->find("extensions/good/md/x.xml") != nullptr);
    CHECK(!fs->warnings().empty() && fs->warnings().back().find("broken is left out") == 0);
    o.extension_folders = {g.root / "extensions" / "broken"};  // the open project itself: said, not skipped
    bool threw = false;
    try {
        x4::GameFs::open(o);
    } catch (const x4::Error&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(extensions_nobody_can_read_are_named) {
    FakeGame g;
    const auto dir = g.root / "extensions";
    g.ext("good", "", {});
    FakeGame::put(dir / "Mod Full 1.2" / "nomad" / "content.xml", "<content id='nomad_id' name='Nomad'/>");
    FakeGame::put(dir / "cut" / "content.xml", "<content id='cut'>");
    FakeGame::put(dir / "empty" / "readme.txt", "nothing");
    std::vector<std::string> warnings;
    std::vector<x4::BadFolder> bad;
    CHECK_EQ(x4::scan_extensions(dir, warnings, &bad).size(), std::size_t(1));
    CHECK_EQ(bad.size(), std::size_t(2));
    CHECK_EQ(warnings.size(), std::size_t(2));
    for (auto& b : bad) {
        if (b.inner.empty()) CHECK(b.id == "cut" && !b.error.empty());
        else CHECK(b.id == "nomad_id" && b.name == "Nomad" && b.inner == "nomad" && b.folder.filename() == "Mod Full 1.2");
    }
}

TEST(extensions_load_in_passes_by_folder_name) {
    auto ext = [](std::string id, std::string dir, std::vector<std::string> needs = {}) {
        x4::Extension e;
        e.id = std::move(id), e.dir = std::move(dir);
        for (auto& n : needs) e.dependencies.push_back({n, "", true, ""});
        return e;
    };
    std::vector<std::string> warnings;
    // a dependency that comes later in the alphabet: its mod waits for the next pass; `aa` waits for `alpha`, which is
    // before it in no pass, so it needs a third
    const auto order = x4::load_order({ext("9999999", "gurenn_brynhildr"), ext("ws_1", "Zeta"), ext("ws_9", "alpha", {"ws_1"}), ext("ice", "ice_archangel"), ext("aaa", "foundation_shippack"),
                                       ext("ego_dlc_terran", "ego_dlc_terran", {"ego_dlc_split"}), ext("ego_dlc_split", "ego_dlc_split"), ext("last", "aa", {"ws_9"})}, warnings);
    std::string dirs;
    for (auto& e : order) dirs += e.dir + " ";
    CHECK_EQ(dirs, std::string("ego_dlc_split ego_dlc_terran foundation_shippack gurenn_brynhildr ice_archangel Zeta alpha aa "));
    CHECK(warnings.empty());

    const auto ring = x4::load_order({ext("a", "2", {"b"}), ext("b", "1", {"a"}), ext("c", "0", {"a"})}, warnings);
    CHECK(ring.empty());
    CHECK_EQ(warnings.size(), std::size_t(3));

    // one loaded earlier in the same pass is there already
    warnings.clear();
    const auto same = x4::load_order({ext("a", "a"), ext("b", "b", {"a"}), ext("c", "c")}, warnings);
    CHECK_EQ(same[0].id + same[1].id + same[2].id, std::string("abc"));
}

// ext_NN_diff_vXXX.cat and ext_vXXX.cat: files for one game version (docs/formats/catalog.md)
// Vortex's "Symlink Deployment": the mod's folder is real, each file in it a link to its staging folder
TEST(a_mod_whose_files_are_links) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    const auto staging = g.root / "staging", mod = g.root / "extensions" / "linked";
    std::filesystem::create_directories(mod / "libraries");
    std::error_code ec;
    for (auto& [path, body] : std::vector<std::pair<std::string, std::string>>{
             {"content.xml", "<content id=\"linked\" version=\"100\"/>"},
             {"libraries/wares.xml", "<diff><replace sel=\"//ware[@id='a']/@price\">10</replace></diff>"},
             {"libraries/own.xml", "<own/>"}}) {
        FakeGame::put(staging / path, body);
        std::filesystem::create_symlink(staging / path, mod / path, ec);
        if (ec) return;  // (Windows lets only administrators and developer mode make links; the Linux build runs it)
    }
    x4::GameFsOptions o;
    o.game = g.root;
    auto fs = x4::GameFs::open(o);
    CHECK(fs->find("extensions/linked/libraries/own.xml") != nullptr);
    CHECK_EQ(std::string(fs->merge_xml("libraries/wares.xml").doc->select_node("//ware[@id='a']/@price").attribute().value()), std::string("10"));
}

TEST(catalogs_of_a_game_version_and_loose_files_beside_them) {
    FakeGame g;
    const auto dir = g.root / "x";
    for (auto name : {"ext_01.cat", "ext_01_diff_v900.cat", "ext_01_diff_v800.cat", "ext_01_diff_v1000.cat", "ext_02.cat", "ext_04.cat", "ext_v900.cat", "ext_v800.cat", "ext_01_sig.cat"})
        FakeGame::put(dir / name, "");
    auto names = [&](int version) {
        std::string s;
        for (auto& p : x4::list_catalogs(dir, "ext_", version)) s += p.filename().string() + " ";
        return s;
    };
    CHECK_EQ(names(0), std::string("ext_01.cat ext_02.cat "));  // 04: the count stops at the gap
    CHECK_EQ(names(900), std::string("ext_01.cat ext_01_diff_v800.cat ext_01_diff_v900.cat ext_02.cat ext_v900.cat "));

    g.base("01.cat", {{"libraries/wares.xml", kWares}, {"a.txt", "game"}});
    g.ext("mod", "", {{"own.txt", "loose"}, {"other.txt", "loose"}});
    const auto packed = g.root / "in";
    FakeGame::put(packed / "own.txt", "packed");
    FakeGame::put(packed / "gone.txt", "x");
    FakeGame::put(packed / "none.txt", "");
    x4::write_catalog(g.root / "extensions" / "mod" / "ext_01.cat", {{"own.txt", packed / "own.txt"}, {"gone.txt", packed / "gone.txt"}});
    x4::write_catalog(g.root / "extensions" / "mod" / "ext_02.cat", {{"gone.txt", packed / "none.txt"}});
    x4::write_catalog(g.root / "extensions" / "mod" / "subst_01.cat", {{"a.txt", packed / "none.txt"}});
    x4::GameFsOptions o;
    o.game = g.root;
    auto text = [](const x4::GameFs& fs, const char* path) {
        auto vf = fs.find(path);
        if (!vf || !vf->base) return std::string("-");
        auto b = fs.read(*vf->base);
        return std::string(b.begin(), b.end());
    };
    auto fs = x4::GameFs::open(o);
    CHECK_EQ(text(*fs, "extensions/mod/own.txt"), std::string("packed"));  // the game asks the catalogs first
    CHECK_EQ(text(*fs, "extensions/mod/other.txt"), std::string("loose"));
    CHECK_EQ(text(*fs, "extensions/mod/gone.txt"), std::string("-"));  // 0 bytes take a file away
    CHECK_EQ(text(*fs, "a.txt"), std::string("-"));
    o.extension_folders = {g.root / "extensions" / "mod"};
    CHECK_EQ(text(*x4::GameFs::open(o), "extensions/mod/own.txt"), std::string("loose"));  // the open project: its work
}

// an id of Egosoft's from another folder is not loaded, and does not keep the real one out
TEST(names_with_ego_belong_to_egosoft) {
    x4::Extension e;
    auto fits = [&](std::string id, std::string dir) { return e.id = std::move(id), e.dir = std::move(dir), x4::id_fits_folder(e); };
    CHECK(fits("ego_dlc_split", "Ego_DLC_Split") && fits("ws_1", "any") && fits("ego_dlc_split", ""));
    CHECK(!fits("ego_dlc_split", "a_copy") && !fits("mine", "ego_mine"));

    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}});
    g.ext("ego_dlc_mini_01", "", {{"assets/real.xmf", "real"}});
    FakeGame::put(g.root / "extensions" / "a_copy" / "content.xml", "<content id=\"ego_dlc_mini_01\"/>");
    x4::GameFsOptions o;
    o.game = g.root;
    const auto fs = x4::GameFs::open(o);
    CHECK_EQ(fs->load_order().size(), std::size_t(1));
    CHECK_EQ(fs->load_order().at(0).dir, std::string("ego_dlc_mini_01"));
    CHECK_EQ(fs->warnings().size(), std::size_t(1));
}

// XUP's way: a mod's new models lie below a DLC's path inside the mod, and its index names that whole path
TEST(a_mods_own_models_below_another_extensions_path) {
    FakeGame g;
    g.base("01.cat", {{"libraries/wares.xml", kWares}, {"assets/hull-lod0.xmf", "game"}});
    g.ext("ego_dlc_mini_01", "", {{"assets/dlc.xmf", "dlc"}});
    const std::string nested = "extensions/ego_dlc_mini_01/assets/new_data/part_main-lod0.xmf";
    g.ext("xup", "", {{nested, "mod"}, {"assets/hull-lod0.xmf", "own"}, {"libraries/wares.xml", "<diff/>"}});
    auto proj = g.root / "work" / "p";
    FakeGame::put(proj / "content.xml", "<content id=\"p\"/>");
    FakeGame::put(proj / "extensions" / "ego_dlc_mini_01" / "assets" / "mine.xmf", "mine");
    x4::GameFsOptions o;
    o.game = g.root;
    o.extension_folders = {proj};
    const auto views = x4::open_views(o);
    auto text = [&](const x4::GameFs& fs, const std::string& path) {
        auto* f = fs.find(path);
        if (!f || !f->base) return std::string("-");
        const auto bytes = fs.read(*f->base);
        return std::string(bytes.begin(), bytes.end());
    };
    CHECK_EQ(text(*views.with, "extensions/xup/" + nested), std::string("mod"));
    CHECK_EQ(text(*views.without, "Extensions\\XUP\\" + nested), std::string("mod"));
    CHECK_EQ(text(*views.with, "extensions/xup/assets/hull-lod0.xmf"), std::string("own"));
    CHECK_EQ(text(*views.with, "extensions/p/extensions/ego_dlc_mini_01/assets/mine.xmf"), std::string("mine"));
    CHECK_EQ(text(*views.without, "extensions/p/extensions/ego_dlc_mini_01/assets/mine.xmf"), std::string("-"));
    CHECK_EQ(text(*views.with, "extensions/xup/libraries/wares.xml"), std::string("-"));  // a patch is no file of its own
}

// (extensions/<other>/... in a mod: a new file there, a patch for the other's, or a patch for nothing)
TEST(patches_without_a_base_are_told_from_new_files) {
    FakeGame g;
    g.base("01.cat", {{"libraries/jobs.xml", "<jobs/>"}, {"libraries/rooms.xml", "<rooms/>"}, {"index/macros.xml", "<index/>"}});
    g.ext("ego_dlc_x", "", {{"libraries/jobs.xml", "<jobs><job id='a'/></jobs>"}, {"md/story.xml", "<mdscript/>"}});
    const std::string ship = "extensions/ego_dlc_x/assets/ship.xml";
    g.ext("a_mod", "", {{ship, "<macros><macro name='m'/></macros>"}, {"extensions/ego_dlc_x/assets/ship.xmf", "x"}});
    g.ext("b_mod", "", {{"extensions/a_mod/" + ship, "<diff><add sel='/macros/macro' type='@size'>s</add></diff>"},
                        {"extensions/ego_dlc_x/libraries/jobs.xml", "<diff><remove sel='//job'/></diff>"},
                        {"extensions/ego_dlc_x/libraries/rooms.xml", "<rooms/>"}, {"extensions/ego_dlc_x/libraries/new.xml", "<new/>"},
                        {"extensions/ego_dlc_x/md/story.xml", "<diff/>"}, {"extensions/ego_dlc_x/md/none.xml", "<diff/>"}});
    x4::GameFsOptions o;
    o.game = g.root;
    const auto fs = x4::GameFs::open(o);
    bool named = false;
    auto lost = [&](const std::string& path) { return fs->files().at(path).base ? 9 : fs->lost_patches(fs->files().at(path), [&] { return named; }).size(); };
    CHECK_EQ(lost(ship), std::size_t(0));
    CHECK_EQ(lost("extensions/ego_dlc_x/assets/ship.xmf"), std::size_t(0));
    CHECK_EQ(lost("extensions/a_mod/" + ship), std::size_t(0));
    CHECK_EQ(lost("extensions/ego_dlc_x/md/story.xml"), std::size_t(9));  // (the DLC's own)
    CHECK_EQ(lost("extensions/ego_dlc_x/md/none.xml"), std::size_t(1));
    CHECK_EQ(lost("extensions/ego_dlc_x/libraries/jobs.xml"), std::size_t(1));  // merged into the game's, never opened by this name
    CHECK_EQ(lost("extensions/ego_dlc_x/libraries/rooms.xml"), std::size_t(1));  // a whole file no more than a patch
    CHECK_EQ(lost("extensions/ego_dlc_x/libraries/new.xml"), std::size_t(0));
    named = true;
    CHECK_EQ(lost("extensions/ego_dlc_x/libraries/jobs.xml"), std::size_t(0));
    const auto m = fs->merge_own("extensions/a_mod/" + ship);
    CHECK_EQ(std::string(m.doc->select_node("//macro/@size").attribute().value()), std::string("s"));
    CHECK_THROWS(fs->merge_own("extensions/a_mod/none.xml"));
    // (a page opens such a file, too)
    CHECK_EQ(std::string(fs->merge_for_edit("extensions/a_mod/" + ship)->select_node("//macro/@name").attribute().value()), std::string("m"));
    CHECK(fs->merge_without("extensions/a_mod/" + ship, [](auto&) { return true; })->select_node("//macro/@size").attribute().empty());
    CHECK_THROWS(fs->merge_for_edit("extensions/a_mod/none.xml"));
}
