#include "check.h"
#include "x4/extension.h"

namespace {
x4::Extension ext(std::string id, std::vector<std::pair<std::string, bool>> deps = {}) {
    x4::Extension e;
    e.id = std::move(id);
    for (auto& [d, opt] : deps) e.dependencies.push_back({d, "", opt, ""});
    return e;
}
std::string ids(const std::vector<x4::Extension>& v) {
    std::string s;
    for (auto& e : v) s += e.id + " ";
    return s;
}
}  // namespace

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

TEST(load_order_survives_cycles) {
    std::vector<std::string> w;
    auto order = x4::load_order({ext("a", {{"b", false}}), ext("b", {{"a", false}})}, w);
    CHECK_EQ(order.size(), std::size_t(2));
    CHECK(!w.empty());
}
