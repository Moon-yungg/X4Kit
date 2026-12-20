#include "check.h"
#include "x4/catalog.h"
#include "x4/error.h"

TEST(normalize_path_lowercases_and_slashes) {
    CHECK_EQ(x4::normalize_path("Assets\\Props\\WeaponSystems/x.XML"), std::string("assets/props/weaponsystems/x.xml"));
    CHECK_EQ(x4::normalize_path("/libraries//wares.xml"), std::string("libraries/wares.xml"));
}

TEST(catalog_offsets_accumulate_and_paths_keep_spaces) {
    const char* text =
        "libraries/wares.xml 10 1600000000 0123456789abcdef0123456789abcdef\n"
        "assets/some dir/a file.xml 5 1600000001 0123456789abcdef0123456789abcdef\r\n"
        "\n"
        "t/0001-l044.xml 0 1600000002 0123456789abcdef0123456789abcdef\n";
    auto c = x4::Catalog::parse(text, 15);
    CHECK_EQ(c.entries().size(), std::size_t(3));
    CHECK_EQ(c.entries()[1].path, std::string("assets/some dir/a file.xml"));
    CHECK_EQ(c.entries()[1].offset, std::uint64_t(10));
    CHECK_EQ(c.entries()[2].offset, std::uint64_t(15));
    CHECK(c.find("assets/some dir/a file.xml") != nullptr);
    CHECK(c.find("missing.xml") == nullptr);
}

TEST(catalog_rejects_hostile_input) {
    // a body that runs past the .dat must not be accepted (it would read garbage or allocate wildly)
    CHECK_THROWS(x4::Catalog::parse("a.xml 100 0 0123456789abcdef0123456789abcdef\n", 50));
    CHECK_THROWS(x4::Catalog::parse("a.xml 18446744073709551615 0 0123456789abcdef0123456789abcdef\n", 50));
    CHECK_THROWS(x4::Catalog::parse("a.xml -1 0 0123456789abcdef0123456789abcdef\n", 50));
    CHECK_THROWS(x4::Catalog::parse("justonefield\n", 50));
    CHECK_THROWS(x4::Catalog::parse("a.xml 1 0 shortmd5\n", 50));
}

TEST(catalog_duplicate_path_last_wins) {
    auto c = x4::Catalog::parse(
        "a.xml 1 0 0123456789abcdef0123456789abcdef\nA.XML 2 0 0123456789abcdef0123456789abcdef\n", 3);
    CHECK(c.find("a.xml") != nullptr);
    CHECK_EQ(c.find("a.xml")->size, std::uint64_t(2));
}
