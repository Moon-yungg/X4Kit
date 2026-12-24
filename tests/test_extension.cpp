#include "check.h"
#include "x4/extension.h"

namespace {
x4::Extension ext(std::string id, std::vector<std::pair<std::string, bool>> deps = {}) {
    x4::Extension e;
    e.id = std::move(id);
    for (auto& [d, opt] : deps) e.dependencies.push_back({d, "", opt, "", ""});
    return e;
}
std::string ids(const std::vector<x4::Extension>& v) {
    std::string s;
    for (auto& e : v) s += e.id + " ";
    return s;
}
}  // namespace

TEST(load_order_warns_of_versions_that_do_not_fit) {
    auto dlc = ext("ego_dlc_split");
    dlc.version = "900";
    auto warned = [&](x4::Dependency d, int game) {
        auto mod = ext("mod");
        mod.dependencies = {std::move(d)};
        std::vector<std::string> w;
        CHECK_EQ(x4::load_order({dlc, mod}, w, nullptr, game).size(), std::size_t(2));  // it stays open all the same
        return w.size();
    };
    CHECK_EQ(warned({"", "900", false, "", ""}, 900), std::size_t(0));
    CHECK_EQ(warned({"", "910", false, "", ""}, 900), std::size_t(1));
    CHECK_EQ(warned({"", "800", false, "", "899"}, 900), std::size_t(1));
    CHECK_EQ(warned({"", "910", false, "", ""}, 0), std::size_t(0));  // the game's version is not known
    CHECK_EQ(warned({"ego_dlc_split", "901", true, "", ""}, 900), std::size_t(1));
    CHECK_EQ(warned({"ego_dlc_split", "", false, "", "800"}, 900), std::size_t(1));
    CHECK_EQ(warned({"ego_dlc_split", "900", false, "", "900"}, 900), std::size_t(0));
}

TEST(load_order_puts_dependencies_first_then_the_folder) {
    std::vector<std::string> w;
    auto order = x4::load_order({ext("zmod", {{"ego_dlc_boron", false}}), ext("ego_dlc_boron", {{"ego_dlc_split", true}}),
                                 ext("ego_dlc_split"), ext("amod")},
                                w);
    CHECK_EQ(ids(order), std::string("ego_dlc_split ego_dlc_boron amod zmod "));
    CHECK(w.empty());
}

TEST(load_order_drops_missing_required_and_keeps_missing_optional) {
    std::vector<std::string> w;
    auto order = x4::load_order({ext("a", {{"missing", false}}), ext("b", {{"a", false}}), ext("c", {{"gone", true}})}, w);
    CHECK_EQ(ids(order), std::string("c "));  // b needed a, which needed the missing one
    CHECK_EQ(w.size(), std::size_t(2));
}

// X4.exe: a ring never becomes free, and neither does what waits for it; both stay out
// the mod that is open is shown although the game leaves it out
TEST(load_order_keeps_the_open_project) {
    std::vector<std::string> w;
    x4::LeftOutMap left;
    auto order = x4::load_order({ext("Mine", {{"gone", false}, {"gone_too", false}}), ext("needs_mine", {{"mine", false}}), ext("b", {{"gone", false}})}, w, &left, 0, {"mine"});
    CHECK_EQ(ids(order), std::string("Mine needs_mine "));
    CHECK_EQ(w.size(), std::size_t(2));
    CHECK(left.size() == 2 && left.at("Mine").why == x4::LeftOut::Missing && left.at("Mine").detail == "gone");
    left.clear(), w.clear();
    order = x4::load_order({ext("a", {{"mine", false}}), ext("mine", {{"a", false}}), ext("x", {{"y", false}}), ext("y", {{"x", false}})}, w, &left, 0, {"mine"});
    CHECK_EQ(ids(order), std::string("mine a "));
    CHECK(w.size() == 3 && left.size() == 3 && left.at("mine").why == x4::LeftOut::Ring && !left.contains("a"));
}

TEST(load_order_leaves_out_rings) {
    std::vector<std::string> w;
    auto order = x4::load_order({ext("a", {{"b", false}}), ext("b", {{"a", false}}), ext("c", {{"a", true}}), ext("d", {{"d", false}})}, w);
    CHECK_EQ(ids(order), std::string("d "));
    CHECK_EQ(w.size(), std::size_t(3));
    x4::LeftOutMap left;
    x4::load_order({ext("a", {{"b", false}}), ext("b", {{"a", false}}), ext("c", {{"gone", false}})}, w, &left);
    CHECK(left.size() == 3 && left.at("a").why == x4::LeftOut::Ring && left.at("c").why == x4::LeftOut::Missing && left.at("c").detail == "gone");
}

TEST(load_order_compares_folders_in_upper_case) {
    std::vector<std::string> w;
    // as Windows lists them: digits, letters, '_'; Egosoft's first, the ventures before them
    auto order = x4::load_order({ext("a_x"), ext("ab"), ext("Aa"), ext("a1"), ext("ego_dlc_boron"), ext("ego_dlc_ventures", {{"ego_dlc_boron", false}})}, w);
    CHECK_EQ(ids(order), std::string("ego_dlc_ventures ego_dlc_boron a1 Aa ab a_x "));
    CHECK(w.empty());
}

TEST(load_order_names_a_dependency_that_is_too_old) {
    std::vector<std::string> w;
    auto lib = ext("lib"), mod = ext("mod", {{"lib", false}});
    lib.version = "100", mod.dependencies[0].version = "200";
    CHECK_EQ(ids(x4::load_order({lib, mod}, w)), std::string("lib mod "));
    CHECK(w.size() == 1 && w[0].find("200") != std::string::npos);
}
