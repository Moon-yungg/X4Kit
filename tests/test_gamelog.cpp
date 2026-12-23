#include <fstream>

#include "check.h"
#include "x4/gamelog.h"
#include "x4/gametest.h"

TEST(gamelog_entries_continuations_and_separators) {
    // the shape of a real debuglog.txt (game 8.00): header, [Category] time text, multi-line errors between separators
    const char* text =
        "Logfile started, time Sun Dec 20 22:36:53 2026\r\n"
        "[Network] 0.00 Connecting to auto patcher server...\r\n"
        "[General] 0.00 ======================================\r\n"
        "[=ERROR=] 0.00 LibraryLoadout():\r\n"
        "Loadout 'player_1' requires extension 'SW Interworlds' version 85 or greater\r\n"
        "[General] 0.00 ======================================\r\n"
        "[Init   ] 9.64 Game initialisation time: 121 seconds\r\n"
        "[=ERROR=] 12.5 [SCharacterInstance::Init] Could not get Ptr to model `assets/characters/x/bodies/y`!\r\n";
    auto log = x4::parse_game_log(text);
    CHECK_EQ(log.started, std::string("Sun Dec 20 22:36:53 2026"));
    CHECK_EQ(log.entries.size(), std::size_t(4));
    CHECK_EQ(log.entries[1].category, std::string("=ERROR="));
    CHECK_EQ(log.entries[1].text,
             std::string("LibraryLoadout():\nLoadout 'player_1' requires extension 'SW Interworlds' version 85 or greater"));
    CHECK_EQ(log.entries[1].line, std::size_t(4));
    CHECK_EQ(log.entries[2].category, std::string("Init"));
    CHECK(log.entries[3].time > 12.4 && log.entries[3].time < 12.6);
    CHECK_EQ(x4::missing_model(log.entries[3]), std::string("assets/characters/x/bodies/y"));
    CHECK_EQ(x4::missing_model(log.entries[2]), std::string());
}

TEST(gamelog_garbage_does_not_throw) {
    const auto big = x4::parse_game_log("[=ERROR=] " + std::string(400, '9') + ".5 text\n");
    CHECK_EQ(big.entries.size(), std::size_t(1));
    auto log = x4::parse_game_log("no header\n[broken 1.0\n\n[X] notanumber text\n\xff\xfe");
    CHECK(log.entries.empty());
}

TEST(user_extension_state) {
    auto dir = std::filesystem::temp_directory_path() / "x4kit-user-test";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "content.xml") << "<content sync=\"false\"><extension id=\"SW Interworlds\" enabled=\"true\"/>"
                                          "<extension id=\"ws_1\" enabled=\"false\"/></content>";
    auto s = x4::read_user_extension_state(dir);
    CHECK_EQ(s.size(), std::size_t(2));
    CHECK(s.at("SW Interworlds"));
    CHECK(!s.at("ws_1"));
    CHECK(x4::read_user_extension_state(dir / "missing").empty());
    std::filesystem::remove_all(dir);
}

TEST(gametest_reads_the_games_own_list) {
    // the shape of uidata.xml (game 9.00) after a run without a log file
    const char* xml = "<?xml version=\"1.0\"?><uidata version=\"1\"><data environment=\"menus\">\n__CORE_X = {}\n__CORE_DEBUGLOG_LOG = {\n[&quot;data&quot;]={\n"
                      "[1.0]={\n[&quot;message&quot;]=&quot;Error: old&quot;,\n[&quot;timestamp&quot;]=100.000000,},\n"
                      "[2.0]={\n[&quot;message&quot;]=&quot;Error: No matching node for path '/wares/ware[@id='x_1']' in patch file 'extensions\\\\my_mod\\\\libraries\\\\wares'. Skipping node.&quot;,\n"
                      "[&quot;timestamp&quot;]=200.000000,},\n[3.0]={\n[&quot;message&quot;]=&quot;Info: a \\&quot;b\\&quot;\\\nc&quot;,\n[&quot;timestamp&quot;]=201.0,},},}\n</data></uidata>";
    const auto log = x4::parse_ui_log(xml, 150);
    CHECK_EQ(log.entries.size(), std::size_t(2));
    CHECK_EQ(log.entries[0].category, std::string("=ERROR="));
    CHECK(log.entries[0].text.find("'extensions\\my_mod\\libraries\\wares'") != std::string::npos);
    CHECK_EQ(log.entries[1].text, std::string("a \"b\"\nc"));
    CHECK_EQ(x4::parse_ui_log("<uidata><data>__CORE_DEBUGLOG_LOG = {[\"message\"]=\"open", 0).entries.size(), std::size_t(0));
}

TEST(gametest_tells_the_mods_messages_from_others) {
    x4::ModTraces mod;
    mod.dir = "my_mod";
    mod.files = {"assets/ships/there.xmf"};
    mod.scripts = {{"myscript", "md/my_file.xml"}};
    mod.ids = {"ware_x1"};
    mod.text = "<component ref=\"assets/ships/gone\"/>";
    auto log = x4::parse_game_log(
        "[=ERROR=] 0.00 Could not find signature file '.\\extensions\\my_mod\\content.xml.sig'\n"
        "[=ERROR=] 0.00 No matching node for path '/a[@id='b']/c' in patch file 'extensions\\Other\\libraries\\wares'. Skipping node.\n"
        "[=ERROR=] 0.00 No matching node for path '/a[@id='b']/c' in patch file 'extensions\\My_Mod\\libraries\\wares'. Skipping node.\n"
        "[=ERROR=] 0.00 Multiple matching nodes for path '/a' in patch file 'extensions\\my_mod\\libraries\\jobs'. Skipping node.\n"
        "[=ERROR=] 1.00 Could not get Ptr to model `assets/ships/gone`!\n"
        "[=ERROR=] 1.00 Could not get Ptr to model `assets/ships/there`!\n"
        "[=ERROR=] 1.00 Could not get Ptr to model `assets/ships/elsewhere`!\n"
        "[=ERROR=] 2.00 Error in MD cue md.MyScript.Start<inst:1f>: Property lookup failed: x\n* line 12\n"
        "[=ERROR=] 2.00 Error in MD cue md.Setup.Start: Property lookup failed: y\n"
        "[=ERROR=] 3.00 Slide for element 1897010486 skipped\n"
        "[=ERROR=] 3.00 Slide for element 1897076085 skipped\n"
        "[=ERROR=] 4.00 Ware 'ware_x1' has no price\n");
    const auto f = x4::log_findings(log, mod);
    using Kind = x4::LogFinding::Kind;
    CHECK_EQ(f.size(), std::size_t(10));
    CHECK(f[0].kind == Kind::NoPlace && f[0].path == "libraries/wares.xml" && f[0].selector == "/a[@id='b']/c");
    CHECK(f[1].kind == Kind::ManyPlaces && f[1].path == "libraries/jobs.xml");
    CHECK(f[2].kind == Kind::Model && !f[2].model_there);
    CHECK(f[3].kind == Kind::Model && f[3].model_there);
    CHECK(f[4].kind == Kind::Script && f[4].script == "MyScript" && f[4].cue == "Start" && f[4].script_line == 12 && f[4].script_path == "md/my_file.xml");
    CHECK(f[5].ids.size() == 1 && f[5].ids[0] == "ware_x1");
    for (std::size_t i = 0; i < f.size(); ++i) CHECK_EQ(f[i].mine, i < 6);
    CHECK_EQ(f[6].owner, std::string("other"));
    CHECK_EQ(f[9].count, std::size_t(2));
}

TEST(gametest_starts_steams_copy_through_steam) {
    const auto dir = std::filesystem::temp_directory_path() / "x4kit-start-test";
    std::filesystem::remove_all(dir);
    const auto game = dir / "steamapps" / "common" / "X4 Foundations";
    std::filesystem::create_directories(game);
    CHECK_THROWS(x4::game_start(game, dir));
#ifdef _WIN32
    const char* launcher = "steam.exe";
    std::ofstream(game / "X4.exe") << "x";
    std::ofstream(dir / launcher) << "x";
    CHECK(!x4::game_start(game, dir).steam && x4::game_start(game, dir).program == game / "X4.exe");
#else
    const char* launcher = "steam.sh";
    std::ofstream(game / "X4.exe") << "x";
    std::ofstream(dir / launcher) << "x";
    CHECK_THROWS(x4::game_start(game, dir));  // (Windows' X4 needs Steam's Proton; Linux' own starts by itself)
    std::ofstream(game / "X4") << "x";
    CHECK(!x4::game_start(game, dir).steam && x4::game_start(game, dir).program == game / "X4");
#endif
    std::ofstream(dir / "steamapps" / "appmanifest_392160.acf") << "x";
    const auto s = x4::game_start(game, dir);
    CHECK(s.steam && s.program == dir / launcher && s.arguments[0] == "-applaunch" && s.arguments[1] == "392160");
    std::filesystem::remove_all(dir);
}
