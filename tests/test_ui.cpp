// the game's interface: colours of single places, pictures, menus of the mod's own (docs/formats/ui.md)
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "../core/src/project_text.h"
#include "check.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/project.h"
#include "x4/sound.h"
#include "x4/sound_file.h"
#include "x4/ui.h"

namespace {

struct Game {
    std::filesystem::path root;
    std::shared_ptr<x4::GameFs> game, base;
    Game() {
        root = std::filesystem::temp_directory_path() / ("x4kit-ui-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        put("version.dat", "800");
        std::vector<x4::CatalogInput> in;
        auto add = [&](const char* path, std::string_view text) {
            const auto src = "src/" + std::to_string(in.size());
            put(src, text);
            in.push_back({path, root / src});
        };
        add("libraries/colors.xml",
            "<colormap><colors><color id='white' r='255' g='255' b='255' a='255'/><color id='red' r='255' g='0' b='0' a='255' glow='0.5'/></colors>"
            "<mappings><mapping id='text_normal' ref='white'/><mapping id='crosshair_hull' ref='white'/></mappings></colormap>");
        for (auto path : {"index/macros.xml", "index/components.xml"}) add(path, "<index/>");
        add("libraries/icons.xml",
            "<icons><icon name='menu_info' texture='assets\\ui\\info.tga' height='32' width='32'/>"
            "<icon name='ship_*' texture='assets\\ui\\ships\\*.tga' height='256' width='256'/></icons>");
        add("libraries/sound_library.xml", "<soundlibrary/>");
        add("ui/core/lua/monitors.lua", "\xEF\xBB\xBFlocal C\nlocal private = { monitorExtents = {} }\nlocal initScale\nfunction initScale(a)\nend\n");
        const auto picture = x4::write_dds({8, 8, std::vector<std::uint8_t>(256, 200)}, x4::TextureKind::ColorAlpha);
        const std::string dds(picture.begin(), picture.end());
        add("assets/ui/info.dds", dds);
        add("assets/ui/ships/ship_a_macro.dds", dds);
        add("libraries/wares.xml", "<wares><ware id='medkit' name='{1,1}' tags='inventory'/></wares>");
        add("libraries/factions.xml", "<factions><faction id='argon' name='{1,2}'/></factions>");
        add("t/0001-l044.xml", "<language id='44'><page id='1'><t id='1'>Medkit</t><t id='2'>Argon</t></page></language>");
        add("t/0001-l049.xml", "<language id='49'><page id='1'><t id='1'>Verbandskasten</t></page></language>");
        x4::write_catalog(root / "01.cat", in);
        put("mod/content.xml", "<content id='my_mod' name='My mod' version='100'/>");
        reload();
    }
    ~Game() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void put(const std::filesystem::path& rel, std::string_view text) const {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary) << text;
    }
    std::string file(const std::filesystem::path& rel) const {
        std::ifstream f(root / "mod" / rel, std::ios::binary);
        return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    }
    bool has(const char* rel) const { return std::filesystem::exists(root / "mod" / rel); }
    std::filesystem::path mod() const { return root / "mod"; }
    void reload() {
        x4::GameFsOptions o;
        o.game = root;
        base = x4::GameFs::open(o);
        o.extension_folders = {root / "mod"};
        game = x4::GameFs::open(o);
    }
    x4::EntityStore store() const {
        return x4::EntityStore(game, base, std::make_shared<const x4::AssetIndex>(x4::AssetIndex::load(*game)), "my_mod",
                               [g = game](int l) { return std::make_shared<const x4::TextDb>(x4::TextDb::load(*g, l)); });
    }
    void write(const x4::EditedFiles& files) {
        x4::write_project_files(*base, mod(), files);
        reload();
    }
    void save(const x4::UiMenu& m, int lang = 44) {
        x4::save_ui_menu(store(), *base, mod(), m, lang);
        reload();
    }
};

const x4::EntityKind& kind(const char* id) { return *x4::find_entity_kind(id); }
bool holds(const std::string& text, std::string_view part) { return text.find(part) != text.npos; }

x4::UiMenu shop() {
    x4::UiMenu m;
    m.id = "shop";
    m.title = "Black market";
    x4::UiMenuRow text{.id = "r1", .type = "text", .text = "Welcome (again)"};
    x4::UiMenuRow buy{.id = "r2", .type = "button", .text = "Buy a medkit", .action = "effects", .cost = 5000, .once = true};
    buy.effects = {{"item", "medkit", 2, ""}, {"relation", "argon", -0.05, ""}, {"message", "", 0, "Done"}};
    x4::UiMenuRow close{.id = "r3", .type = "button", .text = "Close", .action = "close"};
    m.rows = {text, buy, close};
    return m;
}

}  // namespace

TEST(ui_a_place_gets_a_colour_of_its_own_and_gives_it_back) {
    Game g;
    g.write(x4::own_place_colour(g.store(), "crosshair_hull", {10, 20, 30, 200, 0.25}));
    auto s = g.store();
    CHECK_EQ(s.read(kind("uiplace"), "crosshair_hull", 44)->values["colour"].text, std::string("crosshair_hull_own"));
    CHECK_EQ(s.read(kind("uiplace"), "text_normal", 44)->values["colour"].text, std::string("white"));
    CHECK_EQ(s.read(kind("colour"), "crosshair_hull_own", 44)->values["glow"].text, std::string("0.25"));
    CHECK_EQ(s.list(kind("uiplace"), 44)[1].icon, std::string("#0a141e"));
    // a second time the same colour changes, and none is left over
    g.write(x4::own_place_colour(g.store(), "crosshair_hull", {1, 2, 3, 255, 0}));
    CHECK_EQ(g.store().list(kind("colour"), 44).size(), std::size_t(3));
    // taken out, the place shows the game's colour: a place without one would be skipped by the game
    g.write(g.store().remove(kind("colour"), "crosshair_hull_own"));
    CHECK_EQ(g.store().read(kind("uiplace"), "crosshair_hull", 44)->values["colour"].text, std::string("white"));
    CHECK(!g.has("libraries/colors.xml"));
    CHECK_THROWS(g.store().remove(kind("colour"), "white"));
    CHECK_THROWS(x4::own_place_colour(g.store(), "nowhere", {}));
    CHECK_THROWS(x4::own_place_colour(g.store(), "text_normal", {300, 0, 0, 0, 0}));
}

TEST(ui_a_picture_is_replaced_and_comes_back) {
    Game g;
    const x4::Image red{2, 4, std::vector<std::uint8_t>(32, 255)};
    CHECK_EQ(x4::ui_pictures(g.store()).size(), std::size_t(2));  // the pattern stands for its file
    for (auto name : {"menu_info", "ship_ship_a_macro", "my_new"}) {
        x4::write_picture(*g.base, g.mod(), x4::replace_picture(g.store(), name, red));
        g.reload();
    }
    int replaced = 0, added = 0;
    for (auto& p : x4::ui_pictures(g.store())) {
        replaced += p.replaced, added += p.added;
        CHECK(p.file.starts_with("extensions/my_mod/assets/textures/ui/x4kit/"));
        if (p.name == "menu_info") {
            CHECK_EQ(p.width, 32u);  // drawn as large as before
            const auto img = x4::read_texture(g.game->read(*g.game->find(p.file)->base));
            CHECK_EQ(img.width, 8u);
            CHECK_EQ(int(img.rgba[3]), 0);  // half as wide as high: clear at the sides, not stretched
        }
    }
    CHECK_EQ(replaced, 2);
    CHECK_EQ(added, 1);
    auto told = x4::with_ui_changes(g.store(), g.mod(), g.store().project_changes(44), 44);
    CHECK_EQ(told.size(), std::size_t(3));
    for (auto name : {"menu_info", "ship_ship_a_macro", "my_new"}) {
        x4::write_picture(*g.base, g.mod(), x4::reset_picture(g.store(), name));
        g.reload();
    }
    CHECK(!g.has("libraries/icons.xml"));
    CHECK(!g.has("assets"));
    CHECK_THROWS(x4::reset_picture(g.store(), "menu_info"));
    CHECK_THROWS(x4::replace_picture(g.store(), "../x", red));
}

TEST(ui_a_new_picture_takes_the_size_of_another) {
    Game g;
    const x4::Image red{2, 4, std::vector<std::uint8_t>(32, 255)};
    x4::write_picture(*g.base, g.mod(), x4::replace_picture(g.store(), "my_new", red, "menu_info"));
    g.reload();
    const auto all = x4::ui_pictures(g.store());
    const auto size = [&](std::string_view name) { return std::ranges::find(all, name, &x4::UiPicture::name)->width; };
    CHECK_EQ(size("my_new"), size("menu_info"));
}

TEST(ui_own_music_comes_and_goes) {
    Game g;
    x4::Recording tone{8000, std::vector<float>(800, 0.2f)};
    const auto ogg = x4::write_ogg(tone), wav = x4::write_wav(tone);
    x4::write_picture(*g.base, g.mod(), x4::add_music(g.store(), "music_mine", "Mine", ogg));
    g.reload();
    x4::write_picture(*g.base, g.mod(), x4::add_music(g.store(), "music_other", "Other", wav));
    g.reload();
    const auto mine = x4::own_music(g.store());
    CHECK_EQ(mine.size(), std::size_t(2));
    CHECK(mine.size() == 2 && mine[0].name == "Mine" && mine[0].file == "music/x4kit/music_mine.ogg" && mine[1].file == "music/x4kit/music_other.wav");
    CHECK_EQ(g.store().list(kind("music"), 44).size(), std::size_t(2));
    const auto tracks = x4::sound_tracks(*g.game, *g.store().document("libraries/sound_library.xml"), "music_mine");
    CHECK(tracks.size() == 1 && !tracks[0].path.empty());
    const auto told = x4::with_ui_changes(g.store(), g.mod(), g.store().project_changes(44), 44);
    CHECK(told.size() == 2 && told[0].kind == "ownmusic" && told[1].kind == "ownmusic");
    CHECK_THROWS(x4::add_music(g.store(), "music_mine", "", ogg));
    CHECK_THROWS(x4::add_music(g.store(), "mine", "", ogg));
    CHECK_THROWS(x4::add_music(g.store(), "music_x", "", std::vector<std::uint8_t>(40, 7)));
    CHECK_THROWS(x4::remove_music(g.store(), "music_nobody"));
    for (auto id : {"music_mine", "music_other"}) {
        x4::write_picture(*g.base, g.mod(), x4::remove_music(g.store(), id));
        g.reload();
    }
    CHECK(!g.has("libraries/sound_library.xml"));
    CHECK(!g.has("music"));
}

TEST(ui_a_menu_becomes_lua_a_script_and_an_addon) {
    Game g;
    g.save(shop());
    const auto lua = g.file("ui/x4kit_menus.lua"), md = g.file("md/x4kit_menus.xml"), addon = g.file("ui.xml");
    CHECK(holds(lua, "name = \"X4Kit_my_mod_shop\""));
    CHECK(holds(lua, "cost = 5000, once = \"$x4kit_my_mod_shop_r2\""));
    CHECK(!holds(lua, "Welcome"));  // words are texts of the mod, to be translated
    CHECK(holds(md, "ware=\"ware.medkit\" exact=\"2\""));
    CHECK(holds(md, "money=\"-5000Cr\""));
    CHECK(holds(md, "value=\"not player.entity.$x4kit_my_mod_shop_r2?\""));
    CHECK(holds(addon, "<file name=\"ui/x4kit_menus.lua\""));
    CHECK(holds(addon, "ego_detailmonitorHelper"));
    auto m = x4::project_menus(g.mod()).at(0);
    CHECK_EQ(g.store().readable(m.rows[0].text, 44, true), std::string("Welcome (again)"));
    auto told = x4::with_ui_changes(g.store(), g.mod(), g.store().project_changes(44), 44);
    CHECK_EQ(told.size(), std::size_t(1));
    CHECK_EQ(told[0].kind + " " + told[0].name, std::string("uimenu Black market"));
    // built, the files the game reads loose stay loose
    const auto packed = x4::scan_project(g.mod());
    CHECK_EQ(packed.loose.size(), std::size_t(2));

    // German words go to the German file and keep their place; a row less takes its texts along
    const std::string title = m.title;
    auto german = shop();
    german.title = "Schwarzmarkt";
    german.rows.erase(german.rows.begin());
    g.save(german, 49);
    m = x4::project_menus(g.mod()).at(0);
    CHECK_EQ(m.title, title);
    CHECK_EQ(g.store().readable(title, 44), std::string("Black market"));
    CHECK_EQ(g.store().readable(title, 49), std::string("Schwarzmarkt"));
    CHECK(!holds(g.file("t/0001-l044.xml"), "Welcome"));

    // texts in languages the game lacks, one a patch, one a whole file with a text of the menu's
    const auto key = *x4::parse_text_ref(title);
    g.put("mod/t/0001-l007.xml", "<diff/>");
    const std::string whole = "<language id='81'><page id='" + std::to_string(key.page) + "'><t id='" + std::to_string(key.id) + "'>x</t></page></language>";
    g.put("mod/t/0001-l081.xml", whole);
    g.reload();
    x4::remove_ui_menu(g.store(), *g.base, g.mod(), "shop");
    CHECK_EQ(g.file("t/0001-l081.xml"), whole);  // the game loads neither: the author's, left alone
    CHECK_EQ(g.file("t/0001-l007.xml"), std::string("<diff/>"));
    CHECK(std::filesystem::remove(g.mod() / "t/0001-l007.xml") && std::filesystem::remove(g.mod() / "t/0001-l081.xml") && std::filesystem::remove(g.mod() / "t"));
    for (auto f : {"ui.xml", "ui", "md", "t/0001-l044.xml", "t/0001-l049.xml", ".x4kit"}) CHECK(!g.has(f));
}

TEST(ui_a_menu_leaves_the_authors_own_files_alone) {
    Game g;
    const std::string addon = "<?xml version=\"1.0\"?>\n<addon name=\"mine\">\n\t<environment type=\"menus\">\n\t\t<!-- my own -->\n\t\t<file name=\"ui/mine.lua\" />\n\t</environment>\n</addon>\n";
    g.put("mod/ui.xml", addon);
    g.put("mod/ui/mine.lua", "-- mine");
    g.reload();
    g.save(shop());
    CHECK(holds(g.file("ui.xml"), "my own") && holds(g.file("ui.xml"), "ui/mine.lua") && holds(g.file("ui.xml"), "ui/x4kit_menus.lua"));
    CHECK(holds(g.file("ui.xml"), "name=\"mine\""));
    // a hand's change is not overwritten
    const auto lua = g.file("ui/x4kit_menus.lua");
    g.put("mod/ui/x4kit_menus.lua", lua + "-- more\n");
    CHECK_THROWS(g.save(shop()));
    g.put("mod/ui/x4kit_menus.lua", lua);
    // nor are menus lost whose notes are not there (a mod unpacked from its build)
    const auto note = g.file(".x4kit/menus/shop.json");
    std::filesystem::remove(g.mod() / ".x4kit/menus/shop.json");
    auto second = shop();
    second.id = "second";
    CHECK_THROWS(g.save(second));
    CHECK_EQ(g.file("ui/x4kit_menus.lua"), lua);
    g.put("mod/.x4kit/menus/shop.json", note);
    x4::remove_ui_menu(g.store(), *g.base, g.mod(), "shop");
    CHECK(holds(g.file("ui.xml"), "ui/mine.lua") && !holds(g.file("ui.xml"), "x4kit_menus"));
    CHECK_EQ(g.file("ui/mine.lua"), std::string("-- mine"));
}

TEST(ui_a_menu_that_cannot_work_is_refused) {
    Game g;
    auto refused = [&](auto change) {
        auto m = shop();
        change(m);
        CHECK_THROWS(x4::save_ui_menu(g.store(), *g.base, g.mod(), m, 44));
        CHECK(!g.has("ui.xml") && !g.has("t"));
    };
    refused([](auto& m) { m.title = ""; });
    refused([](auto& m) { m.id = "../x"; });
    refused([](auto& m) { m.rows[1].effects.clear(); });
    refused([](auto& m) { m.rows[1].effects[0].target = "cells"; });
    refused([](auto& m) { m.rows[1].effects[1].amount = 2; });
    refused([](auto& m) { m.rows[2].action = "menu", m.rows[2].target = "nowhere"; });
    refused([](auto& m) { m.rows[2].id = "r1"; });
    refused([](auto& m) { m.picture = "nowhere"; });
    refused([](auto& m) { m.rows[0].colour = "text_nowhere"; });
    for (auto bad : {"", "[]", "{", R"({"id":"a","rows":7})", R"({"id":"a","width":1e99})", R"({"id":"a","title":5})", R"({"id":"a","rows":[{"id":"x","type":"script"}]})",
                     R"({"id":"a","rows":[{"id":"x","type":"button","target":"a'b"}]})"})
        CHECK_THROWS(x4::read_ui_menu(bad));
    // text cannot leave its string
    x4::UiMenu m{.id = "a", .title = "x\" .. os.exit() .. \"\n\\"};
    CHECK(holds(x4::menus_lua("m", {m}), "title = \"x\\034 .. os.exit() .. \\034\\010\\092\""));
}

TEST(ui_a_panel_becomes_lua_and_goes_again) {
    Game g;
    x4::UiPanel p;
    p.id = "status", p.title = "Status", p.side = "right", p.menus = true;
    p.items = {{.id = "i1", .type = "box", .x = 10, .y = 20, .w = 300, .h = 100, .angle = 30, .colour = "#0818ff", .opacity = 80},
               {.id = "i2", .type = "text", .x = 20, .y = 30, .w = 200, .text = "Hull (all)", .value = "hull"},
               {.id = "i3", .type = "bar", .x = 20, .y = 60, .w = 200, .h = 12, .value = "shield", .back = "#000000"}};
    auto save = [&](const x4::UiPanel& panel, int lang = 44) {
        x4::save_ui_panel(g.store(), *g.base, g.mod(), panel, lang);
        g.reload();
    };
    save(p);
    const auto lua = g.file("ui/x4kit_panels.lua");
    CHECK(holds(lua, "angle = -30, colour = { 8, 24, 255 }, opacity = 80"));
    CHECK(holds(lua, "side = \"right\"") && holds(lua, "needs = \"shield\"") && holds(lua, "value = \"hull\""));
    CHECK(holds(g.file("ui.xml"), "ui/x4kit_panels.lua"));
    CHECK(holds(g.file("t/0001-l044.xml"), "Hull \\(all\\)"));
    // saved again without a change, nothing moves; the text keeps its place in another language
    p = x4::project_panels(g.mod()).at(0);
    const auto ref = p.items[1].text;
    p.items[1].text = "Rumpf";
    save(p, 49);
    CHECK_EQ(x4::project_panels(g.mod()).at(0).items[1].text, ref);
    CHECK_EQ(g.file("ui/x4kit_panels.lua"), lua);
    // beside a menu: both are in ui.xml, and one leaves the other alone
    g.save(shop());
    CHECK(holds(g.file("ui.xml"), "x4kit_panels") && holds(g.file("ui.xml"), "x4kit_menus"));
    auto told = x4::with_ui_changes(g.store(), g.mod(), g.store().project_changes(44), 44);
    CHECK_EQ(told.size(), std::size_t(2));
    g.put("mod/ui/x4kit_panels.lua", lua + "-- more\n");
    CHECK_THROWS(x4::save_ui_panel(g.store(), *g.base, g.mod(), p, 44));
    g.put("mod/ui/x4kit_panels.lua", lua);
    x4::remove_ui_panel(g.store(), *g.base, g.mod(), "status");
    g.reload();
    CHECK(!g.has("ui/x4kit_panels.lua") && holds(g.file("ui.xml"), "x4kit_menus") && !holds(g.file("ui.xml"), "x4kit_panels"));
    CHECK(!holds(g.file("t/0001-l044.xml"), "Hull"));
    x4::remove_ui_menu(g.store(), *g.base, g.mod(), "shop");
    CHECK(!g.has("ui.xml") && !g.has("ui") && !g.has(".x4kit"));
}

TEST(ui_a_panel_that_cannot_work_is_refused) {
    Game g;
    x4::UiPanel p;
    p.id = "p", p.title = "P";
    auto refused = [&](auto change) {
        auto q = p;
        q.items = {{.id = "i1", .type = "text", .text = "x"}};
        change(q);
        CHECK_THROWS(x4::save_ui_panel(g.store(), *g.base, g.mod(), q, 44));
    };
    refused([](auto& q) { q.items.clear(); });
    refused([](auto& q) { q.flight = false; });
    refused([](auto& q) { q.items[0].text = ""; });
    refused([](auto& q) { q.items[0].colour = "red"; });
    refused([](auto& q) { q.items[0].w = 0; });
    refused([](auto& q) { q.items[0].type = "bar"; });
    refused([](auto& q) { q.items[0].type = "bar", q.items[0].value = "money"; });
    refused([](auto& q) { q.items[0].type = "picture", q.items[0].picture = "nowhere"; });
    refused([](auto& q) { q.items[0].value = "relation", q.items[0].faction = "nobody"; });
    CHECK(!g.has("ui.xml"));
}

TEST(ui_the_hud_moves_by_the_games_own_script_and_comes_back) {
    Game g;
    x4::save_ui_hud(*g.base, g.mod(), {{"radar", 97.2, -48.6, 0.5}, {"ticker", 0, 0, 1}});
    const auto made = g.file("subst/ui/core/lua/monitors.xpl");
    CHECK(holds(made, "local C\nlocal private") && holds(made, "[\"radar\"] = { x = 200, y = 100, scale = 0.5 }") && !holds(made, "\"ticker\""));
    CHECK_EQ(made, g.file("subst/ui/core/lua/monitors.lua"));
    CHECK_EQ(x4::project_hud(g.mod()).parts.size(), std::size_t(1));
    CHECK(!x4::hud_state(*g.base, g.mod()).stale);
    g.reload();
    const auto told = x4::with_ui_changes(g.store(), g.mod(), g.store().project_changes(44), 44);
    CHECK_EQ(told.size(), std::size_t(1));
    // the game's script is another after an update; another mod's copy is not taken for the game's
    auto note = g.file(".x4kit/hud.json");
    g.put("mod/.x4kit/hud.json", note.replace(note.find("made_from") + 13, 4, "0000"));
    CHECK(x4::hud_state(*g.base, g.mod()).stale);
    g.put("extensions/other/content.xml", "<content id='other' name='o' version='100'/>");
    g.put("src/o", "local private = 1 -- other");
    x4::write_catalog(g.root / "extensions/other/subst_01.cat", {{"ui/core/lua/monitors.lua", g.root / "src/o"}, {"ui/core/lua/monitors.xpl", g.root / "src/o"}});
    g.reload();
    CHECK_EQ(x4::hud_state(*g.base, g.mod()).rival, std::string("other"));
    x4::save_ui_hud(*g.base, g.mod(), {{"radar", 97.2, -48.6, 0.5}});
    CHECK_EQ(g.file("subst/ui/core/lua/monitors.xpl"), made);
    g.put("mod/subst/ui/core/lua/monitors.lua", made + "-- mine\n");
    CHECK_THROWS(x4::save_ui_hud(*g.base, g.mod(), {}));
    g.put("mod/subst/ui/core/lua/monitors.lua", made);
    x4::save_ui_hud(*g.base, g.mod(), {});
    CHECK(!g.has("subst") && !g.has(".x4kit"));
}

// what names a text of the mod beside the menus: a script, a panel, Lua of the author's
TEST(ui_a_text_something_else_names_stays) {
    Game g;
    g.save(shop());
    auto m = x4::project_menus(g.mod()).at(0);
    const auto title = *x4::parse_text_ref(m.title), text = *x4::parse_text_ref(m.rows[0].text), close = *x4::parse_text_ref(m.rows[2].text);
    const auto ref = [](x4::TextKey k) { return "{" + std::to_string(k.page) + "," + std::to_string(k.id) + "}"; };
    const auto page = std::to_string(title.page);
    g.put("mod/md/mine.xml", "<mdscript name='Mine'><cues><cue name='A' comment='" + ref(close) + "'><actions><show_notification text='" + ref(title) + "'/></actions></cue></cues></mdscript>");
    g.put("mod/ui/mine.lua", "local t = ReadText(" + page + ", " + std::to_string(text.id) + ")");
    g.put("mod/t/0001-l049.xml", "<diff><add sel='/language'><page id='" + page + "'><t id='" + std::to_string(title.id) + "'>Schwarzmarkt</t></page></add></diff>");
    g.reload();
    auto uses = x4::project_text_uses(*g.game, "my_mod", {"menus"});
    CHECK(uses[title] == 1u && uses[text] == 1u && !uses.contains(close));
    CHECK_EQ(x4::project_text_uses(*g.game, "my_mod")[title], 2u);
    CHECK(!x4::project_text_uses(*g.game, "my_mod", {"menus", "extensions/" + g.store().project_dir() + "/md/mine.xml"}).contains(title));
    // other words in the menu: the script keeps its own, and the menu's new text its translation
    m.title = "Shop";
    g.save(m);
    m = x4::project_menus(g.mod()).at(0);
    CHECK(m.title != ref(title));
    CHECK_EQ(g.store().readable(ref(title), 44), std::string("Black market"));
    CHECK_EQ(g.store().readable(m.title, 44) + g.store().readable(m.title, 49), std::string("ShopSchwarzmarkt"));
    x4::remove_ui_menu(g.store(), *g.base, g.mod(), "shop");
    g.reload();
    CHECK_EQ(g.store().readable(ref(title), 44), std::string("Black market"));
    CHECK_EQ(g.store().readable(ref(text), 44, true), std::string("Welcome (again)"));
    CHECK(!holds(g.file("t/0001-l044.xml"), "Close") && !holds(g.file("t/0001-l044.xml"), "Shop"));
}

TEST(ui_a_note_that_does_not_read_is_not_lost) {
    Game g;
    g.save(shop());
    const auto lua = g.file("ui/x4kit_menus.lua");
    g.put("mod/.x4kit/menus/shop.json", "{ broken");
    auto second = shop();
    second.id = "second";
    CHECK_THROWS(g.save(second));
    CHECK_EQ(g.file("ui/x4kit_menus.lua"), lua);
    CHECK_EQ(g.file(".x4kit/menus/shop.json"), std::string("{ broken"));
    g.put("mod/.x4kit/panels/one.json", "[]");
    x4::UiPanel p;
    p.id = "two", p.title = "Two", p.items = {{.id = "i1", .type = "text", .text = "x"}};
    CHECK_THROWS(x4::save_ui_panel(g.store(), *g.base, g.mod(), p, 44));
    CHECK(!g.has("ui/x4kit_panels.lua"));
}

TEST(ui_names_and_numbers_of_the_menus_script) {
    auto button = [](const char* id) {
        x4::UiMenuRow r{.id = id, .type = "button", .text = "B", .action = "effects", .cost = 1234567.5, .once = true};
        r.effects = {{"credits", "", -0.05, ""}};
        return r;
    };
    x4::UiMenu a{.id = "shop", .title = "A"}, b{.id = "shop_big", .title = "B"};
    a.rows = {button("big_buy"), button("sell")}, b.rows = {button("buy")};
    const auto md = x4::menus_script("m", {a, b}), lua = x4::menus_lua("m", {a, b});
    CHECK(holds(md, "\"Menu_shop_big_buy\"") && holds(md, "\"Menu_shop_big_buy_2\"") && holds(md, "\"Menu_shop_sell\""));
    CHECK(holds(lua, "\"$x4kit_m_shop_big_buy\"") && holds(lua, "\"$x4kit_m_shop_big_buy_2\""));
    CHECK(holds(x4::menus_script("m", {b}), "\"Menu_shop_big_buy\""));
    CHECK(holds(md, "\"-1234567.5Cr\"") && holds(md, "\"-0.05Cr\"") && holds(lua, "cost = 1234567.5,"));
}
