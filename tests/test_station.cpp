// x4/station.h, x4/station_check.h: rooms that run into each other, what a station costs and makes, plans of the player
#include <cmath>

#include "check.h"
#include "x4/error.h"
#include "x4/station.h"
#include "x4/station_check.h"
#include "x4/xml.h"

namespace {

// a closed box around `at`
x4::Mesh box(std::array<float, 3> at, std::array<float, 3> half) {
    x4::Mesh m;
    for (int i = 0; i < 8; ++i)
        for (std::size_t k = 0; k < 3; ++k) m.positions.push_back(at[k] + (i >> k & 1 ? half[k] : -half[k]));
    m.indices = {0, 1, 3, 0, 3, 2, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 3, 7, 1, 7, 5};
    return m;
}
bool near(double a, double b) { return std::abs(a - b) < 1e-3 * std::max(1.0, std::abs(b)); }

}  // namespace

TEST(station_solid_is_filled_inside) {
    const auto s = x4::make_solid(std::array{box({0, 0, 0}, {200, 200, 200})}, std::array{x4::Transform{}});
    CHECK_EQ(s.at({0, 0, 0}), 2);
    CHECK(s.at({199, 0, 0}) > 0 && s.at({260, 0, 0}) == 0 && s.at({5000, 0, 0}) == 0 && s.at({NAN, 0, 0}) == 0);
    CHECK(x4::make_solid({}, {}).cubes.empty());
    // over 3200 m the cubes go by the size, and rounding must not put the far side into the empty rim (it read past the end)
    for (int i = 0; i < 400; ++i) {
        const float at = -2000.0f - 7.3f * static_cast<float>(i), wide = 3300.0f + 11.7f * static_cast<float>(i);
        const auto large = x4::make_solid(std::array{box({at, at, at}, {wide, 40, wide})}, std::array{x4::Transform{}});
        const auto sx = static_cast<std::size_t>(large.size[0]), layer = sx * static_cast<std::size_t>(large.size[1]);
        bool rim = false;
        for (std::size_t c = 0; c < large.filled.size(); ++c) rim |= large.filled[c] && (c % sx == 0 || c % sx == sx - 1 || c < layer || c + layer >= large.filled.size());
        CHECK(!large.cubes.empty() && !rim);
    }
}

TEST(station_clashes) {
    const auto big = x4::make_solid(std::array{box({0, 0, 0}, {300, 300, 300})}, std::array{x4::Transform{}});
    const auto small = x4::make_solid(std::array{box({0, 0, 0}, {100, 100, 100})}, std::array{x4::Transform{}});
    auto hits = [&](std::array<float, 3> at) { return x4::find_clashes(std::array<const x4::Solid*, 3>{&big, nullptr, &small}, std::array{x4::Transform{}, x4::Transform{}, x4::Transform{at, {0, 0, 0, 1}}}); };
    CHECK(hits({900, 0, 0}).empty());
    CHECK(hits({400, 0, 0}).empty());  // side by side
    const auto in = hits({250, 0, 0});
    CHECK(in.size() == 1 && in[0].a == 0 && in[0].b == 2 && in[0].share > 0.5);
    CHECK(hits({0, 0, 0}).at(0).share > 0.99);  // wholly inside
}

TEST(station_sums_up) {
    const auto wares = x4::parse_xml(std::string_view(R"(<wares>
      <ware id='steel'><price min='1' average='10' max='20'/></ware>
      <ware id='food'><price average='5'/></ware>
      <ware id='chips'><price average='100'/></ware>
      <ware id='module_a'><production time='600' amount='1' method='default'><primary><ware ware='steel' amount='30'/></primary></production><component ref='A_macro'/></ware>
      <ware id='gun'><production time='1' amount='1' method='default'><primary><ware ware='steel' amount='2'/></primary></production><component ref='gun_macro'/></ware>
      <ware id='workunit_busy'><production time='600' amount='200' method='default'><primary><ware ware='food' amount='100'/></primary></production></ware>
    </wares>)"), "wares");
    const x4::WareBook book(wares->document_element());
    CHECK(near(book.eaten("nobody").at(0).amount, 3));  // 100 for 200 of them in 600 s
    CHECK(book.cost("nothing").empty());
    x4::ModuleFacts factory, home;
    factory.cost = {{"steel", 30}}, factory.build_seconds = 600, factory.workers = 100;
    factory.products = {{"chips", 120, 0.5, false, {{"steel", 60}}}};
    home.housing = 50, home.race = "argon", home.cargo = 1000, home.cargo_kinds = {"solid", "liquid"};
    const std::vector<std::pair<std::string, double>> guns{{"GUN_macro", 3}};
    const auto s = x4::station_sums(book, std::array<const x4::ModuleFacts*, 3>{&factory, &factory, &home}, guns);
    CHECK(near(s.cost.at(0).amount, 66) && near(s.cost_credits, 660) && near(s.build_seconds, 1200));
    CHECK(near(s.workers, 200) && near(s.housing, 50) && s.storage.size() == 2);
    // a quarter of the workers live here: a quarter of what they add
    for (auto& f : s.flows) {
        if (f.ware == "chips") CHECK(near(f.made, 240 * 1.125));
        if (f.ware == "steel") CHECK(near(f.used, 120));
        if (f.ware == "food") CHECK(near(f.eaten, 150));
    }
    CHECK_EQ(s.flows.size(), std::size_t{3});
}

TEST(station_plan_of_the_player) {
    const auto doc = x4::parse_xml(std::string_view(R"(<plans><plan id='p' name='N'><patches><patch extension='x' version='1' name='X'/></patches>
      <entry index='1' macro='gone'/>
      <entry index='2' macro='a' connection='c'><predecessor index='1' connection='d'/><upgrades><groups><turrets macro='gun' group='g1' exact='2'/><shields macro='gone' group='g1'/></groups></upgrades></entry>
      <entry index='3' macro='a' connection='c'><predecessor index='2' connection='d'/><upgrades><groups><turrets macro='gone' group='g1'/></groups></upgrades></entry>
    </plan></plans>)"), "plans");
    const auto known = [](std::string_view m) { return m != "gone"; };
    const auto plan = x4::known_part_of_plan(*doc, "p", known);
    const auto first = plan->document_element().child("entry"), second = first.next_sibling("entry");
    CHECK(!plan->document_element().child("patches") && !second.next_sibling());
    CHECK(first.attribute("index").as_int() == 1 && !first.child("predecessor"));  // what it hung at is gone
    CHECK(first.child("upgrades").child("groups").child("turrets") && !first.child("upgrades").child("groups").child("shields"));
    CHECK(second.child("predecessor").attribute("index").as_int() == 1 && !second.child("upgrades"));
    for (auto id : {"q", "p"}) {
        bool refused = false;
        try { x4::known_part_of_plan(*doc, id, [](std::string_view) { return false; }); } catch (const x4::Error&) { refused = true; }
        CHECK(refused);
    }
}
