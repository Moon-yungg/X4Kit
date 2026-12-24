// where people can walk (x4/walkmap.h) and own floors on docks (core/src/floor.cpp; docs/MODELS.md, "Own floors")
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include <pugixml.hpp>

#include "../core/src/shell.h"
#include "check.h"
#include "x4/error.h"
#include "x4/gltf.h"
#include "x4/ship.h"
#include "x4/walkmap.h"

namespace {

using V3 = std::array<float, 3>;

// four corners, counter-clockwise seen from outside: turned into the game's order
void quad(x4::Mesh& m, V3 a, V3 b, V3 c, V3 d) {
    const auto n = static_cast<std::uint32_t>(m.vertex_count());
    for (auto& p : {a, b, c, d}) m.positions.insert(m.positions.end(), p.begin(), p.end());
    m.indices.insert(m.indices.end(), {n, n + 2, n + 1, n, n + 3, n + 2});
}
x4::Mesh plate(float x0, float x1, float z0, float z1, float y, float y1) {  // y at x0, y1 at x1
    x4::Mesh m;
    quad(m, {x0, y, z0}, {x0, y, z1}, {x1, y1, z1}, {x1, y1, z0});
    return m;
}
x4::Mesh plate(float x0, float x1, float z0, float z1, float y = 0) { return plate(x0, x1, z0, z1, y, y); }
x4::Mesh block(V3 lo, V3 hi) {
    x4::Mesh m = plate(lo[0], hi[0], lo[2], hi[2], hi[1]);
    quad(m, {lo[0], lo[1], lo[2]}, {lo[0], hi[1], lo[2]}, {hi[0], hi[1], lo[2]}, {hi[0], lo[1], lo[2]});
    quad(m, {hi[0], lo[1], hi[2]}, {hi[0], hi[1], hi[2]}, {lo[0], hi[1], hi[2]}, {lo[0], lo[1], hi[2]});
    quad(m, {lo[0], lo[1], hi[2]}, {lo[0], hi[1], hi[2]}, {lo[0], hi[1], lo[2]}, {lo[0], lo[1], lo[2]});
    quad(m, {hi[0], lo[1], lo[2]}, {hi[0], hi[1], lo[2]}, {hi[0], hi[1], hi[2]}, {hi[0], lo[1], hi[2]});
    return m;
}
bool joined(const std::vector<x4::Mesh>& meshes, V3 from, V3 to) {
    std::vector<x4::WalkPiece> pieces;
    for (auto& m : meshes) pieces.push_back({"p", m, {}});
    const auto map = x4::walk_map(pieces, {});
    const int a = map.at(from), b = map.at(to);
    return a >= 0 && a == b;
}

// a dock whose pad is a plate at y 0, from -10 to 10
x4::ShipTemplate dock() {
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Module, t.cls = "dockarea", t.size = "dock", t.around = t.points_stay = true;
    t.ware = "module_test", t.macro = "module_test_macro", t.component = "dock_test";
    t.hull = block({-50, -20, -50}, {50, -5, 50});
    t.bounds = x4::bounds(t.hull);
    x4::ShellPart skin;
    skin.name = "part_main", skin.fate = x4::ShellFate::Drop, skin.collides = true, skin.bounds = t.bounds;
    t.shell = {skin};
    t.walk = {{"con_room/part_platform", plate(-10, 10, -10, 10), {}}};
    return t;
}
// a node of a glTF file from a mesh of the game's space
void piece(x4::GltfFile& g, const std::string& name, const x4::Mesh& m) {
    x4::GltfPrimitive p;
    p.positions = m.positions, p.indices = m.indices;
    for (std::size_t i = 0; i < p.positions.size(); i += 3) p.positions[i] *= -1;
    x4::GltfNode n;
    n.name = name, n.mesh = static_cast<int>(g.meshes.size());
    x4::GltfMesh mesh;
    mesh.primitives.push_back(p);
    g.meshes.push_back(mesh), g.nodes.push_back(n);
}
void empty(x4::GltfFile& g, const std::string& name, V3 at) {
    x4::GltfNode n;
    n.name = name, n.local[12] = -at[0], n.local[13] = at[1], n.local[14] = at[2];
    g.nodes.push_back(n);
}
bool says(const x4::ShipFit& fit, const char* words) {
    return std::any_of(fit.checks.begin(), fit.checks.end(), [&](auto& c) { return c.text.find(words) != std::string::npos; });
}

}  // namespace

TEST(walk_map_joins_what_a_person_can_walk) {
    const auto pad = plate(-10, 0, -5, 5);
    const V3 here{-5, 0, 0};
    CHECK(joined({pad, plate(0, 10, -5, 5)}, here, {5, 0, 0}));
    CHECK(joined({pad, block({0, 0, -5}, {10, 0.4f, 5})}, here, {5, 0.4f, 0}));
    CHECK(!joined({pad, block({0, 0, -5}, {10, 0.6f, 5})}, here, {5, 0.6f, 0}));
    CHECK(!joined({pad, plate(0.6f, 10, -5, 5)}, here, {5, 0, 0}));  // a gap
    CHECK(joined({pad, plate(0, 10, -5, 5, 0, 3.6f)}, here, {5, 1.8f, 0}));  // 20 degrees
    CHECK(!joined({pad, plate(0, 2, -5, 5, 0, 4.5f), plate(2, 10, -5, 5, 4.5f)}, here, {5, 4.5f, 0}));  // 66 degrees
    // a wall right across, and one with a way round it
    const auto deck = plate(0, 10, -5, 5);
    CHECK(!joined({pad, deck, block({3, 0, -5}, {3.3f, 2, 5})}, here, {8, 0, 0}));
    CHECK(joined({pad, deck, block({3, 0, -5}, {3.3f, 2, 3})}, here, {8, 0, 0}));
    CHECK(!joined({pad, deck, plate(-10, 10, 5, -5, 1)}, here, {5, 0, 0}));  // a ceiling of 1 m (its underside: turned about)
}

TEST(walk_map_measures_gaps_and_areas) {
    const std::vector<x4::WalkPiece> two{{"a", plate(-10, 0, -5, 5), {}}, {"b", plate(2, 6, -5, 5, 1), {}}};
    const auto map = x4::walk_map(two, {});
    CHECK_EQ(map.areas.size(), std::size_t(2));
    CHECK(map.areas[0].size > 85 && map.areas[0].size < 100 && map.areas[0].pieces.contains(0));
    const auto gap = map.gap(1, {});
    CHECK(gap && gap->aside > 2 && gap->aside < 3.2f && std::abs(gap->up + 1) < 0.05f);
    CHECK(!map.gap(1, {0}));
    CHECK_EQ(map.at({0, 50, 0}), -1);
    CHECK(!map.gap(-1, {}) && !map.gap(9, {}));
    // only within a box
    x4::Bounds b;
    const float lo[] = {1, -5, -5}, hi[] = {10, 5, 5};
    b.add(lo), b.add(hi);
    const auto part = x4::walk_map(two, {}, b);
    CHECK(part.areas.size() == 1 && part.areas[0].pieces.contains(1));
}

TEST(walk_map_stands_bad_meshes) {
    x4::Mesh m = plate(-5, 5, -5, 5);
    m.indices.insert(m.indices.end(), {0, 1, 4'000'000'000u, 7});
    m.positions[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(x4::walk_map(std::vector<x4::WalkPiece>{{"p", m, {}}}, {}).areas.size() <= 1);
    CHECK(x4::walk_map({}, {}).areas.empty());
    CHECK_THROWS(x4::walk_map(std::vector<x4::WalkPiece>{{"p", plate(-5000, 5000, -5, 5), {}}}, {}));
    std::vector<x4::WalkPiece> stack;  // more ground than can be held, all of it in one spot
    for (int i = 0; i < 1500; ++i) stack.push_back({"p", plate(4, 28, 4, 28, static_cast<float>(i) * 3), {}});
    CHECK_THROWS(x4::walk_map(stack, {}));
}

TEST(own_floors_are_found_by_name_or_choice) {
    CHECK(x4::floor_name("floor") && x4::floor_name("Floor.001") && x4::floor_name("floor_deck") && x4::floor_name("FLOOR2"));
    CHECK(!x4::floor_name("floorlamp") && !x4::floor_name("flo") && !x4::floor_name("deck_floor"));
    const auto t = dock();
    x4::GltfFile g;
    piece(g, "floor_deck", block({10, -1, -5}, {30, 0.3f, 5}));
    empty(g, "npc_stand_1", {20, 0.3f, 0});
    empty(g, "npc_sit_1", {90, 0, 0});
    auto fit = x4::fit_ship(g, t, {});
    CHECK(fit.only_floors && fit.on_template && fit.scale == 1);
    CHECK(std::abs(fit.bounds.min[0] - 10) < 1e-3f && std::abs(fit.bounds.max[0] - 30) < 1e-3f);  // where the file has it
    CHECK_EQ(fit.people.size(), std::size_t(2));
    CHECK(std::abs(fit.people[0].place.pos[0] - 20) < 1e-3f && !fit.people[0].sits && fit.people[1].sits);
    CHECK(std::abs(fit.people[0].place.rotate({0, 0, 1})[2] - 1) < 1e-4f);
    CHECK(says(fit, "The place %1 for a person does not stand") && !says(fit, "Nobody"));
    CHECK(x4::shell_fate(t.shell[0], x4::shell_options(fit, t, {})) == x4::ShellFate::Keep);  // nothing stands for the skin

    piece(g, "tower", block({40, -5, -5}, {60, 90, 5}));
    x4::ShipImportOptions o;
    o.fit = o.centre = false;
    fit = x4::fit_ship(g, t, o);
    CHECK(!fit.only_floors && fit.pieces.size() == 2 && fit.pieces[0].part == x4::kFloorPart && fit.pieces[1].part == x4::kHullPart);
    CHECK(x4::shell_fate(t.shell[0], x4::shell_options(fit, t, o)) == x4::ShellFate::Drop);
    o.pieces = {{"floor_deck", "hull"}, {"tower", "nonsense"}};
    fit = x4::fit_ship(g, t, o);
    CHECK(fit.pieces[0].part == x4::kHullPart && fit.pieces[1].part == x4::kHullPart);
    CHECK(says(fit, "no floor of its own"));
}

TEST(own_floors_are_checked_in_words) {
    const auto t = dock();
    auto checked = [&](std::vector<x4::Mesh> floors) {
        x4::GltfFile g;
        for (auto& m : floors) piece(g, "floor", m);
        return x4::fit_ship(g, t, {});
    };
    CHECK(!says(checked({block({10, -1, -5}, {30, 0.3f, 5})}), "own floor"));
    CHECK(says(checked({block({10, -1, -5}, {30, 0.8f, 5})}), "Nobody gets from the landing places onto the own floor: the nearest"));
    CHECK(says(checked({block({40, -1, -5}, {60, 0, 5})}), "farther than"));
    CHECK(says(checked({block({10, -1, -5}, {30, 0, 5}), block({30, -1, -5}, {40, 2, 5})}), "cannot be reached on foot"));
    CHECK(says(checked({plate(10, 30, 5, -5)}), "Nobody can stand"));  // faces down
    CHECK(says(checked({block({10, -1, -5}, {30, 0, 5}), plate(20, 22, -5, 5, 0, 4.5f)}), "steeper than"));
    CHECK(says(checked({block({10, -1, -5}, {1200, 0, 5})}), "larger than %2 m"));
}

TEST(own_floors_hang_as_a_room) {
    pugi::xml_document doc, room;
    CHECK(doc.load_string(R"(<r><component><connections><connection name="space"/></connections></component><macro/></r>)"));
    auto comp = doc.child("r").child("component"), macro = doc.child("r").child("macro");
    x4::hang_floor(comp, macro, "module_own_floor");
    x4::hang_floor(comp, macro, "module_own_floor");  // (a second import)
    CHECK_EQ(comp.select_nodes("connections/connection[@tags='room']").size(), std::size_t(1));
    CHECK_EQ(macro.select_nodes("connections/connection[@ref='con_floor_x4kit']/macro[@ref='module_own_floor_macro'][@connection='position']").size(), std::size_t(1));
    x4::hang_floor(comp, macro, "");
    CHECK(!comp.select_node("connections/connection[@tags='room']") && !macro.select_node("connections/connection"));
    auto part = x4::floor_component(room.append_child("components"), "module_own_floor", "a\\b_data", {{"npc_stand", false, {{1, 2, 3}, {0, 0, 0, 1}}}, {"npc_sit", true, {}}});
    CHECK(part && std::string(part.name()) == "part");
    const auto c = room.child("components").child("component");
    CHECK_EQ(std::string(c.attribute("class").value()), std::string("room"));
    CHECK(c.select_node("connections/connection[@tags='npc stand npc_generic ']/offset/position[@x='1']") && c.select_node("connections/connection[@tags='npc sit npc_generic ']"));
}
