#include <fstream>

#include "check.h"
#include "x4/gamelog.h"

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
