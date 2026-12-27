// own station modules and weapons on synthetic data: the .ani files, a module's connection points, a weapon's moving
// parts and the component they are written to (docs/MODELS.md, docs/formats/ani.md)
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <vector>

#include <pugixml.hpp>

#include "../core/src/shell.h"
#include "../core/src/weapon_parts.h"
#include "check.h"
#include "x4/ani.h"
#include "x4/error.h"
#include "x4/gltf.h"
#include "x4/ship.h"

namespace {

using V3 = std::array<float, 3>;
bool near(const V3& a, const V3& b, float e = 1e-3f) {
    return std::abs(a[0] - b[0]) < e && std::abs(a[1] - b[1]) < e && std::abs(a[2] - b[2]) < e;
}

// a box as a glTF primitive, from `lo` to `hi`
x4::GltfPrimitive box(V3 lo, V3 hi) {
    x4::GltfPrimitive p;
    for (int i = 0; i < 8; ++i) {
        const bool x = i == 1 || i == 2 || i == 5 || i == 6, y = i == 2 || i == 3 || i == 6 || i == 7;
        p.positions.insert(p.positions.end(), {x ? hi[0] : lo[0], y ? hi[1] : lo[1], i > 3 ? hi[2] : lo[2]});
    }
    for (auto& q : std::vector<std::array<std::uint32_t, 4>>{{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {3, 7, 6, 2}, {1, 2, 6, 5}, {0, 4, 7, 3}})
        p.indices.insert(p.indices.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
    return p;
}

void piece(x4::GltfFile& g, const std::string& name, V3 at, V3 lo, V3 hi) {
    x4::GltfMesh m;
    m.primitives.push_back(box(lo, hi));
    x4::GltfNode n;
    n.name = name, n.mesh = static_cast<int>(g.meshes.size());
    n.local[12] = at[0], n.local[13] = at[1], n.local[14] = at[2];
    g.meshes.push_back(m);
    g.nodes.push_back(n);
}

x4::ShipPoint point(const std::string& name, x4::ShipPointKind kind, V3 at, x4::Axis along = x4::Axis::PlusZ, const std::string& tags = "") {
    x4::ShipPoint p;
    p.name = name, p.kind = kind, p.tags = tags, p.place.pos = at, p.place.rot = x4::looking_along(along);
    return p;
}

void hull(x4::ShipTemplate& t, V3 lo, V3 hi) {
    const auto p = box(lo, hi);
    t.hull.positions = p.positions, t.hull.indices = p.indices;
    for (std::size_t i = 0; i < t.hull.positions.size(); i += 3) t.hull.positions[i] *= -1;  // (game space, from glTF's)
    t.bounds = x4::bounds(t.hull);
}

// a turret by hand: a socket, a rotator above it, a gun, a barrel that recoils, one muzzle
x4::ShipTemplate turret() {
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Weapon, t.cls = "turret", t.size = "m", t.ware = "turret_test", t.macro = "turret_test_macro", t.component = "turret_test";
    hull(t, {-2, 0, -2}, {2, 4, 8});
    using R = x4::WeaponPart::Role;
    t.parts = {{"part_socket", "Connection01", "", R::Still, {}}, {"part_rotator", "Connection02", "part_socket", R::Turns, {{0, 1, 0}, {0, 0, 0, 1}}},
               {"part_gun", "Connection03", "part_rotator", R::Tilts, {{0, 3, 0}, {0, 0, 0, 1}}}, {"part_barrel", "Connection04", "part_gun", R::Recoils, {{0, 3, 2}, {0, 0, 0, 1}}}};
    for (std::size_t i = 1; i < t.parts.size(); ++i) t.points.push_back(point("part:" + t.parts[i].name, x4::ShipPointKind::Joint, t.parts[i].place.pos));
    for (auto& p : t.points) p.place.rot = {0, 0, 0, 1};
    t.points.push_back(point("con_laser", x4::ShipPointKind::Muzzle, {0, 3, 8}, x4::Axis::PlusZ, "laser"));
    auto fire = x4::ani_track("part_barrel", "gun_firing", 0.5f);
    x4::AniKey rest, back;
    rest.interpolation = back.interpolation = {2, 2, 2};
    back.value = {0, 0, -1}, back.time = 0.1f;
    fire.keys[0] = {rest, back, rest};
    t.animations = {fire};
    return t;
}

const char* kTurret = R"(<component name="turret_test" class="turret"><source geometry="x"/><connections>
  <connection name="position" tags="position"/>
  <connection name="Connection01" tags="part animation detail_xl"><animations><animation name="turret_active" start="50" end="50"/><animation name="gun_firing" start="50" end="65"/></animations>
    <parts><part name="part_socket"/></parts></connection>
  <connection name="Connection02" tags="part iklink" parent="part_socket"><offset><position x="0" y="1" z="0"/></offset><restrictions><restriction type="rotation_y"/></restrictions><parts><part name="part_rotator"/></parts></connection>
  <connection name="Connection03" tags="part iklink" parent="part_rotator"><offset><position x="0" y="2" z="0"/></offset><restrictions><restriction type="rotation_x"/></restrictions><parts><part name="part_gun"/></parts></connection>
  <connection name="Connection04" tags="part" parent="part_gun"><offset><position x="0" y="0" z="2"/></offset><parts><part name="part_barrel"/></parts></connection>
  <connection name="Connection05" tags="part" parent="part_gun"><parts><part name="fx_decal"/></parts></connection>
  <connection name="con_laser" tags="laser" parent="part_barrel"><offset><position x="0" y="0" z="6"/></offset></connection>
</connections></component>)";

x4::GltfFile pieces() {
    x4::GltfFile g;
    piece(g, "Part_Socket.001", {0, 0, 0}, {-2, 0, -2}, {2, 1, 2});
    piece(g, "part_rotator", {0, 1, 0}, {-1, 0, -1}, {1, 2, 1});
    piece(g, "part_gun", {0, 2.5f, 0}, {-.5f, -.5f, -1}, {.5f, .5f, 1});
    piece(g, "part_barrel", {0, 2.5f, 1}, {-.2f, -.2f, 0}, {.2f, .2f, 7});
    return g;
}

}  // namespace

TEST(ani_round_trip) {
    auto t = x4::ani_track("part_gun", "gun_firing", 0.25f);
    x4::AniKey k;
    k.value = {0, 0, -0.5f}, k.interpolation = {2, 2, 2}, k.time = 0.1f;
    t.keys[0] = {k, k};
    t.keys[1] = {k};
    const std::vector<x4::AniTrack> both = {t, x4::ani_track("part_base", "gun_firing", 0.25f)};
    const auto bytes = x4::write_ani(both);
    CHECK_EQ(bytes.size(), std::size_t(16 + 2 * 160 + 3 * 128));
    const auto r = x4::read_ani(bytes);
    CHECK_EQ(r.size(), std::size_t(2));
    CHECK_EQ(r[0].part, std::string("part_gun"));
    CHECK_EQ(r[0].keys[0].size(), std::size_t(2));
    CHECK(x4::write_ani(r) == bytes);
    // damaged files are an error, not a crash or a huge list
    auto cut = bytes;
    cut.pop_back();
    CHECK_THROWS(x4::read_ani(cut));
    auto many = bytes;
    many[3] = 0xff;
    CHECK_THROWS(x4::read_ani(many));
    many = bytes;
    many[16 + 128 + 3] = 0x7f;
    CHECK_THROWS(x4::read_ani(many));
    CHECK_THROWS(x4::read_ani(std::vector<std::uint8_t>(5)));
    CHECK_THROWS(x4::ani_track(std::string(64, 'a'), "x", 1));
}

TEST(ani_pose_turns_the_other_way_round) {
    auto t = x4::ani_track("arm", "turret_active", 0);
    x4::AniKey k;
    k.value = {-std::numbers::pi_v<float> / 2, 0, 0};
    t.keys[1] = {k};
    // minus a quarter round x in the file is plus a quarter as a component's quaternion (docs/formats/ani.md, "Turns")
    const auto up = x4::Transform{{}, {std::sin(std::numbers::pi_v<float> / 4), 0, 0, std::cos(std::numbers::pi_v<float> / 4)}};
    CHECK(near(x4::ani_pose(t).rotate({0, 0, 1}), up.rotate({0, 0, 1})));
    k.value = {-std::numbers::pi_v<float>, -std::numbers::pi_v<float>, std::numbers::pi_v<float>};
    t.keys[1] = {k};
    CHECK(near(x4::ani_pose(t).rotate({0, 0, 1}), {0, 0, 1}));  // three half turns are none
    const float q = std::numbers::pi_v<float> / 2;
    k.value = {0, q, 0};
    t.keys[1] = {k};
    CHECK(near(x4::ani_pose(t).rotate({0, 0, 1}), {1, 0, 0}));  // round y as a component's quaternion turns
    k.value = {q, q, q};  // x, then z, then y: up -> back -> back -> left; ahead -> up -> right -> back
    t.keys[1] = {k};
    CHECK(near(x4::ani_pose(t).rotate({0, 1, 0}), {-1, 0, 0}));
    CHECK(near(x4::ani_pose(t).rotate({0, 0, 1}), {0, 0, -1}));
}

TEST(looking_along_the_six_axes) {
    using A = x4::Axis;
    const std::pair<A, V3> all[] = {{A::PlusX, {1, 0, 0}}, {A::MinusX, {-1, 0, 0}}, {A::PlusY, {0, 1, 0}}, {A::MinusY, {0, -1, 0}}, {A::PlusZ, {0, 0, 1}}, {A::MinusZ, {0, 0, -1}}};
    for (auto& [axis, v] : all) {
        const x4::Transform t{{}, x4::looking_along(axis)};
        CHECK(near(t.rotate({0, 0, 1}), v));
        CHECK(t.rot != (std::array<float, 4>{0, 0, 0, 1}));  // which means "as the template"
    }
}

TEST(module_connection_points_end_on_the_model) {
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Module, t.cls = "storage", t.size = "stor";
    hull(t, {-10, -10, -50}, {10, 10, 50});
    t.points = {point("snap_front", x4::ShipPointKind::Snap, {0, 0, 50}), point("snap_back", x4::ShipPointKind::Snap, {0, 0, -50}, x4::Axis::MinusZ),
                point("snap_right", x4::ShipPointKind::Snap, {10, 0, 30}, x4::Axis::PlusX)};
    x4::GltfFile g;  // a wide middle and a thin rod to the front: the right point must meet the rod, not the box
    piece(g, "body", {0, 0, 0}, {-3, -3, -5}, {3, 3, 0});
    piece(g, "rod", {0, 0, 0}, {-1, -1, 0}, {1, 1, 5});
    x4::ShipImportOptions o;
    auto fit = x4::fit_ship(g, t, o);
    CHECK(std::abs(fit.scale - 10) < 1e-4f);
    CHECK(near(fit.points[0].place.pos, {0, 0, 50}) && near(fit.points[1].place.pos, {0, 0, -50}));
    CHECK(near(fit.points[2].place.pos, {10, 0, 30}));  // 1 m of the rod, times 10
    CHECK(fit.checks.empty());
    // a place given by hand keeps the direction, unless one is given
    o.points["snap_right"].pos = {10, 0, 20};
    fit = x4::fit_ship(g, t, o);
    CHECK(near(fit.points[2].place.rotate({0, 0, 1}), {1, 0, 0}));
    o.points["snap_right"].rot = x4::looking_along(x4::Axis::PlusZ);
    fit = x4::fit_ship(g, t, o);
    CHECK(near(fit.points[2].place.rotate({0, 0, 1}), {0, 0, 1}));
    // a pier's points stay with its arms
    t.points_stay = true;
    o.points.clear(), o.scale = 0.5f;
    fit = x4::fit_ship(g, t, o);
    CHECK(near(fit.points[0].place.pos, {0, 0, 50}));
}

TEST(weapon_pieces_go_to_the_parts_of_their_names) {
    const auto like = turret();
    x4::ShipImportOptions o;
    const auto g = pieces();
    const auto placed = x4::place_named_points(g, like, o);
    CHECK_EQ(placed.size(), std::size_t(3));  // rotator, gun and barrel; the socket turns about nothing
    const auto fit = x4::fit_ship(g, like, o);
    CHECK_EQ(fit.pieces.size(), std::size_t(4));
    CHECK_EQ(fit.pieces[0].part, std::string("part_socket"));  // "Part_Socket.001"
    // the foot stands where the template turns, not the middle of the whole
    CHECK(near(fit.parts[1].place.pos, {0, 1, 0}));
    CHECK(near(fit.parts[2].place.pos, {0, 2.5f, 0}));
    CHECK(near(fit.parts[3].place.pos, {0, 2.5f, 1}));
    CHECK(fit.checks.empty());
    CHECK_EQ(fit.group_part.size(), fit.hull.groups.size());
    // a choice of one's own goes before the name
    o.pieces["part_barrel"] = "part_gun";
    CHECK_EQ(x4::fit_ship(g, like, o).pieces[3].part, std::string("part_gun"));
}

TEST(weapon_in_one_piece) {
    auto like = turret();
    x4::GltfFile g;
    piece(g, "Cube", {0, 0, 0}, {-1, 0, -2}, {1, 1, 8});
    x4::ShipImportOptions o;
    auto fit = x4::fit_ship(g, like, o);
    CHECK_EQ(fit.pieces[0].part, std::string("part_rotator"));
    CHECK_EQ(fit.checks.size(), std::size_t(1));  // it cannot aim up
    like.cls = "weapon";
    fit = x4::fit_ship(g, like, o);
    CHECK_EQ(fit.pieces[0].part, std::string("part_gun"));
    CHECK(fit.checks.empty());
}

TEST(weapon_component_and_animations) {
    const auto like = turret();
    x4::ShipImportOptions o;
    const auto g = pieces();
    x4::place_named_points(g, like, o);
    const auto fit = x4::fit_ship(g, like, o);
    pugi::xml_document doc;
    CHECK(doc.load_string(kTurret));
    auto c = doc.child("component");
    // no mesh for the rotator: it must stay, hidden, or the gun could not turn; none for the barrel: it goes
    const auto kept = x4::build_weapon_connections(c, like, fit, {{"part_socket", true}, {"part_gun", true}});
    CHECK_EQ(kept.size(), std::size_t(3));
    auto by = [&](const char* name) { return c.child("connections").find_child_by_attribute("connection", "name", name); };
    CHECK(!by("Connection04") && !by("Connection05"));
    CHECK_EQ(std::string(by("Connection02").attribute("hidden").value()), std::string("true"));
    CHECK(!by("Connection03").attribute("hidden"));
    CHECK(by("Connection02").child("restrictions").child("restriction"));
    CHECK_EQ(std::string(by("Connection03").attribute("parent").value()), std::string("part_rotator"));
    CHECK(std::abs(by("Connection03").child("offset").child("position").attribute("y").as_float() - 1.5f) < 1e-3f);
    CHECK_EQ(std::string(by("con_laser").attribute("parent").value()), std::string("part_gun"));  // the barrel is gone
    CHECK(by("Connection01").child("animations").child("animation"));
    CHECK_EQ(std::string(by("Connection01").attribute("tags").value()), std::string("part animation "));
    CHECK(by("position"));

    pugi::xml_document again;
    CHECK(again.load_string(kTurret));
    c = again.child("component");
    const auto all = x4::build_weapon_connections(c, like, fit, {{"part_socket", true}, {"part_rotator", true}, {"part_gun", true}, {"part_barrel", true}});
    CHECK_EQ(all.size(), std::size_t(4));
    const auto tracks = x4::build_weapon_animations(like, all, c, 0.5f);
    CHECK_EQ(tracks.size(), std::size_t(8));
    std::size_t moving = 0;
    for (auto& t : tracks)
        if (!t.keys[0].empty()) {
            ++moving;
            CHECK_EQ(t.part, std::string("part_barrel"));
            CHECK_EQ(t.keys[0].size(), std::size_t(3));
            CHECK(std::abs(t.keys[0][1].value[2] + 0.5f) < 1e-4f);  // half as far as the template's metre
        }
    CHECK_EQ(moving, std::size_t(1));
}

namespace {

// a ship by hand: a hull that names the landing gear's animation, a dummy that swings the leg, a hatch, a light on the leg
const char* kGear = R"(<component name="ship_test" class="ship_s"><source geometry="x"/><connections>
  <connection name="C1" tags="part animation "><animations><animation name="landinggears_inactive" start="1" end="2"/><animation name="landinggears_activating" start="3" end="62"/></animations><parts><part name="anim_main"/></parts></connection>
  <connection name="C2" tags="part animation detail_xs nocollision " parent="anim_main"><offset><position x="0" y="-1" z="4"/></offset><parts><part name="dummy"/></parts></connection>
  <connection name="C3" tags="part iklink detail_xl nocollision " parent="dummy"><offset><position x="0" y="-1" z="0"/></offset><parts><part name="leg"/></parts></connection>
  <connection name="C4" tags="part animation anim_dockdoor "><offset><position x="2" y="0" z="0"/></offset><animations><animation name="dockingbay_opening" start="3" end="63"/></animations><parts><part name="hatch"/></parts></connection>
  <connection name="C5" tags="part animation door "><animations><animation name="doors_opening" start="3" end="63"/></animations><parts><part name="cabin_door"/></parts></connection>
  <connection name="con_lamp" tags="lamp" parent="leg"><offset><position x="0" y="0" z="1"/></offset></connection>
</connections></component>)";

x4::AniTrack slide(const char* part, const char* animation, V3 to) {
    auto t = x4::ani_track(part, animation, 2);
    x4::AniKey a, b;
    b.value = to, b.time = 2;
    const float handle = to[1];
    std::memcpy(b.rest.data() + 16 + 12, &handle, 4);  // (y: the value of the handle before the key)
    t.keys[0] = {a, b};
    return t;
}

}  // namespace

TEST(ship_moving_parts) {
    pugi::xml_document doc;
    CHECK(doc.load_string(kGear));
    const auto from = doc.child("component");
    const x4::Transform dummy{{0, -1, 4}, {0, 0, 0, 1}}, leg{{0, -2, 4}, {0, 0, 0, 1}}, hatch{{2, 0, 0}, {0, 0, 0, 1}};
    const std::vector<x4::AniTrack> tracks = {x4::ani_track("dummy", "landinggears_inactive", 0), slide("dummy", "landinggears_activating", {0, -1, 0}),
                                              slide("leg", "landinggears_activating", {0, -2, 0}), slide("hatch", "dockingbay_opening", {1, 0, 0}),
                                              slide("cabin_door", "doors_opening", {1, 0, 0})};
    CHECK(x4::moving_parts(from, {}, tracks, {"anim_main"}).empty());  // only the hull is seen: nothing to take over
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Ship, t.cls = "ship_s", t.size = "s";
    hull(t, {-4, -2, -10}, {4, 2, 10});
    t.animations = tracks;
    t.parts = x4::moving_parts(from, {{"dummy", dummy}, {"leg", leg}, {"hatch", hatch}}, tracks, {"anim_main", "leg", "hatch", "cabin_door"});
    CHECK_EQ(t.parts.size(), std::size_t(4));  // the hull, the dummy the leg hangs on, both that are seen; no door
    CHECK_EQ(t.parts[0].name, std::string("part_main"));
    for (std::size_t i = 1; i < t.parts.size(); ++i) t.points.push_back(point("part:" + t.parts[i].name, x4::ShipPointKind::Joint, t.parts[i].place.pos));
    for (auto& p : t.points) p.place.rot = {0, 0, 0, 1};
    t.points.push_back(point("con_engine", x4::ShipPointKind::Engine, {0, 0, -10}));

    x4::GltfFile g;  // half as long; its leg's origin is where it hangs
    piece(g, "Body", {0, 0, 0}, {-2, -1, -5}, {2, 1, 5});
    piece(g, "Leg.001", {0, -0.5f, 3}, {-.1f, -.4f, -.1f}, {.1f, 0, .1f});
    x4::ShipImportOptions o;
    o.fit = false;
    x4::place_named_points(g, t, o);
    auto fit = x4::fit_ship(g, t, o);
    CHECK_EQ(fit.pieces[0].part, std::string("part_main"));
    CHECK_EQ(fit.pieces[1].part, std::string("leg"));
    CHECK(fit.checks.empty());
    CHECK_EQ(fit.points.size(), std::size_t(3));  // the hatch is not there, so its joint is not shown
    const auto kept = x4::kept_moving_parts(fit);
    CHECK_EQ(kept.size(), std::size_t(2));
    CHECK_EQ(kept[0].name, std::string("dummy"));
    CHECK(near(kept[1].place.pos, {0, -0.5f, 3}));

    const auto by = x4::moving_carriers(from, kept);
    CHECK_EQ(by.at("leg"), std::string("leg"));
    CHECK(!by.contains("anim_main") && !by.contains("hatch"));
    pugi::xml_document made;
    CHECK(made.load_string("<component><connections/></component>"));
    auto c = made.child("component");
    x4::build_moving_connections(c, from, kept, tracks, {"leg"});
    auto con = [&](const char* name) { return c.child("connections").find_child_by_attribute("connection", "name", name); };
    CHECK_EQ(std::string(con("C2").attribute("hidden").value()), std::string("true"));
    CHECK_EQ(std::string(con("C2").attribute("tags").value()), std::string("part nocollision animation "));
    CHECK(!con("C2").attribute("parent"));
    CHECK(con("C2").child("animations").find_child_by_attribute("animation", "name", "landinggears_activating"));  // named at the hull before
    CHECK_EQ(std::string(con("C3").attribute("parent").value()), std::string("dummy"));
    CHECK(!con("C3").child("animations") && !con("C4"));
    // where the leg ends up: the dummy's place and the offset below it
    CHECK(std::abs(con("C2").child("offset").child("position").attribute("y").as_float() + con("C3").child("offset").child("position").attribute("y").as_float() + 0.5f) < 1e-3f);
    const auto moved = x4::build_moving_animations(tracks, kept, 0.5f);
    CHECK_EQ(moved.size(), std::size_t(3));
    CHECK(near(moved[2].keys[0][1].value, {0, -1, 0}));
    float handle = 0;
    std::memcpy(&handle, moved[2].keys[0][1].rest.data() + 28, 4);
    CHECK(std::abs(handle + 1) < 1e-5f);

    // a choice by hand; nothing left for the hull is told; with the template's cockpit the hull stays in one piece
    o.pieces = {{"Body", "hatch"}};
    CHECK_EQ(x4::fit_ship(g, t, o).checks.size(), std::size_t(1));
    t.has_cockpit = true, o.cockpit = true;
    fit = x4::fit_ship(g, t, o);
    CHECK(fit.parts.empty() && fit.pieces.empty());
}

TEST(own_ware_ids) {
    x4::ShipTemplate t = turret();
    CHECK_EQ(x4::own_ware_id(t, "thorn"), std::string("turret_own_m_thorn"));
    t.cls = "missilelauncher";
    CHECK_EQ(x4::own_ware_id(t, "thorn"), std::string("weapon_own_m_thorn"));
    t.kind = x4::OwnKind::Module, t.size = "stor";
    CHECK_EQ(x4::own_ware_id(t, "x"), std::string("module_own_stor_x"));
    t.kind = x4::OwnKind::Ship, t.size = "s";
    CHECK_EQ(x4::own_ware_id(t, "x"), std::string("ship_own_s_x"));
    CHECK(x4::is_own_ware("module_own_stor_x") && !x4::is_own_ware("module_arg_stor_container_s_01"));
}

namespace {

// a dock by hand: a hull, its paint, a door that has keys, a scrap works' main hull without any, a trigger
const char* kDock = R"(<component name="dock_test" class="dockarea"><source geometry="assets\dock_test_data"/><connections>
  <connection name="position" tags="position"/><connection name="space" tags="positional"/>
  <connection name="C1" tags="part walk_exclude "><offset/><parts><part name="part_main"><lods><lod index="0"><materials><material id="1" ref="p1.metal"/></materials></lod></lods></part></parts></connection>
  <connection name="C2" tags="part nocollision "><offset/><parts><part name="detail_decals"><lods><lod index="0"><materials><material id="1" ref="p1paint.logo"/></materials></lod></lods></part></parts></connection>
  <connection name="C3" tags="part animation "><offset/><animations><animation name="door_open" start="0" end="9"/></animations><parts><part name="anim_door"/></parts></connection>
  <connection name="C4" tags="part animation "><offset/><animations><animation name="mode_on" start="0" end="9"/></animations><parts><part name="anim_main"/></parts></connection>
  <connection name="C5" tags="part trigger_ladder collisiononly "><offset/><parts><part name="trigger_1"/></parts></connection>
  <connection name="C6" tags="part " parent="part_main"><offset/><parts><part name="anim_lamp"/></parts></connection>
  <connection name="C7" tags="part "><offset/><parts><part name="part_xref" ref="pipe.part_main"/></parts></connection>
  <connection name="ConnectionSnap001" tags="snap"><offset/></connection>
</connections></component>)";

x4::ShipTemplate dock(pugi::xml_node component) {
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Module, t.cls = "dockarea", t.size = "dock", t.around = t.points_stay = true;
    t.ware = "module_test", t.macro = "module_test_macro", t.component = "dock_test";
    t.shell = x4::shell_parts(component, x4::Model{}, {}, t.cls, {"anim_door"});
    hull(t, {-50, -10, -50}, {50, 0, 50});
    x4::ShellZone pad;
    pad.name = "pad", pad.kind = x4::ShellZone::Kind::Pad;
    const float lo[] = {-10, 1, -10}, hi[] = {10, 5, 10}, top[] = {10, 40, 10};
    pad.box.add(lo), pad.box.add(hi);
    auto way = pad;
    way.kind = x4::ShellZone::Kind::Approach, way.box.add(top);
    t.zones = {pad, way};
    return t;
}
bool says(const x4::ShipFit& fit, const char* words) {
    return std::any_of(fit.checks.begin(), fit.checks.end(), [&](auto& c) { return c.text.find(words) != std::string::npos; });
}

}  // namespace

TEST(shell_parts_that_work_stay) {
    pugi::xml_document doc;
    CHECK(doc.load_string(kDock));
    auto c = doc.child("component");
    const auto t = dock(c);
    auto of = [&](const char* name) { return *std::find_if(t.shell.begin(), t.shell.end(), [&](auto& p) { return p.name == name; }); };
    using What = x4::ShellPart::What;
    CHECK_EQ(t.shell.size(), std::size_t(6));  // (another component's part is none of its own)
    CHECK(of("part_main").what == What::Skin && of("part_main").collides && of("part_main").fate == x4::ShellFate::Drop);
    CHECK(of("detail_decals").what == What::Paint && of("detail_decals").fate == x4::ShellFate::Drop);
    CHECK(of("anim_door").what == What::Works && of("trigger_1").what == What::Works);
    CHECK(of("anim_main").what == What::Skin);

    x4::ShipImportOptions o;
    o.shell = {{"anim_main", x4::ShellFate::Solid}, {"anim_door", x4::ShellFate::Drop}, {"anim_lamp", x4::ShellFate::Keep}};
    CHECK(x4::shell_fate(of("anim_door"), o) == x4::ShellFate::Keep);  // what works cannot be chosen away
    x4::build_shell(c, t, o, "module_own", "module_own_hull");
    auto by = [&](const char* name) { return c.child("connections").find_child_by_attribute("connection", "name", name); };
    auto tags = [&](const char* name) { return std::string(by(name).attribute("tags").value()); };
    CHECK_EQ(std::string(c.child("source").attribute("geometry").value()), std::string("assets\\dock_test_data"));  // where the door's mesh lies
    CHECK(!by("C2") && by("C3").child("animations") && by("C5") && by("C7") && by("ConnectionSnap001"));
    CHECK(by("C1") && tags("C1").find("geometryinvisible") != std::string::npos);  // the lamp hangs on it
    CHECK(tags("C4").find("collisiononly") != std::string::npos);
    CHECK_EQ(std::string(by("con_hull_x4kit").child("parts").child("part").attribute("ref").value()), std::string("module_own_hull.part_main"));
    CHECK(tags("con_hull_x4kit").find("nocollision") != std::string::npos);
    CHECK_THROWS(x4::parse_shell_fate("maybe"));
}

TEST(shell_checks_what_a_model_covers) {
    pugi::xml_document doc;
    CHECK(doc.load_string(kDock));
    const auto t = dock(doc.child("component"));
    x4::ShipImportOptions o;
    o.fit = o.centre = false;
    x4::GltfFile floor;
    piece(floor, "hull", {0, 0, 0}, {-50, -10, -50}, {50, 0, 50});
    auto fit = x4::fit_ship(floor, t, o);
    CHECK(!says(fit, "landing places"));
    x4::GltfFile over = floor;
    piece(over, "crate", {0, 0, 0}, {-3, 2, -3}, {3, 4, 3});
    CHECK(says(x4::fit_ship(over, t, o), "lies over"));
    x4::GltfFile roof = floor;
    piece(roof, "roof", {0, 0, 0}, {-50, 20, -50}, {50, 22, 50});
    CHECK(says(x4::fit_ship(roof, t, o), "closes the way"));
}

namespace {

// one landing place for small ships in the middle, which they come to and leave from above
x4::ShipTemplate landing_pad() {
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Pad, t.cls = "dockarea", t.size = "s", t.around = t.points_stay = true;
    t.macro = t.ware = "area_macro", t.component = "area";
    hull(t, {-20, -1, -20}, {20, 0, 20});
    t.whole = t.bounds;
    x4::ShipTemplate::PadBay b;
    b.connection = "b1", b.sizes = {"dock_s"};
    b.stand = b.dock = "stand", b.line = "in", b.leave = "out";
    t.points = {point("stand", x4::ShipPointKind::Dock, {0, 0, 0}), point("in", x4::ShipPointKind::Dock, {0, 60, 0}), point("out", x4::ShipPointKind::Dock, {0, 50, 0})};
    for (auto& p : t.points) b.places[p.name] = p.place;
    t.bays = {b};
    return t;
}

}  // namespace

TEST(pad_on_a_model) {
    const auto t = landing_pad();
    x4::ShipImportOptions o;
    o.fit = o.centre = false, o.bare = true;
    x4::GltfFile hangar;
    piece(hangar, "floor", {0, 0, 0}, {-30, -12, -40}, {30, -10, 40});
    auto fit = x4::fit_ship(hangar, t, o);
    CHECK_EQ(fit.points.size(), std::size_t(3));
    CHECK(near(fit.points[0].place.pos, {0, -10, 0}) && near(fit.points[1].place.pos, {0, 50, 0}));  // onto the floor, the ways with it
    CHECK(fit.checks.empty());
    CHECK_EQ(x4::pad_zones(fit, t).size(), std::size_t(3));
    piece(hangar, "roof", {0, 0, 0}, {-30, 40, -40}, {30, 42, 40});
    fit = x4::fit_ship(hangar, t, o);
    CHECK(near(fit.points[0].place.pos, {0, -10, 0}));  // the floor, not the roof
    CHECK(says(fit, "in the way"));
    o.points["in"].pos = {0, -5, 200}, o.points["out"].pos = {0, -5, 200};  // out at the front instead
    CHECK(x4::fit_ship(hangar, t, o).checks.empty());
    o.points["stand"].pos = {0, 5, 0};
    fit = x4::fit_ship(hangar, t, o);
    CHECK(says(fit, "no ground") && near(fit.points[1].place.pos, {0, -5, 200}));
    o.points.clear(), o.centre = true;  // its floor comes to where the template's is
    fit = x4::fit_ship(hangar, t, o);
    CHECK(near(fit.points[0].place.pos, {0, 0, 0}) && std::abs(fit.bounds.min[1] + 2) < 1e-3f);

    x4::ShipImportOptions none;
    none.invisible = true;
    none.points["in"].pos = {0, -80, 0};  // from below, for an opening in the belly
    fit = x4::fit_ship({}, t, none);
    CHECK(fit.hull.indices.empty() && near(fit.points[1].place.pos, {0, -80, 0}) && near(fit.points[2].place.pos, {0, 50, 0}));
    auto two = t;
    two.bays.push_back(two.bays[0]);
    CHECK_THROWS(x4::fit_ship({}, two, none));
    // of several landing places one is taken by its size, into the middle and facing ahead
    two.bays[1].sizes = {"dock_m"}, two.points.clear();
    const x4::Transform aside{{70, 5, -30}, {0, 1, 0, 0}};
    for (auto& [name, place] : two.bays[1].places) place = aside * place;
    CHECK_EQ(x4::pad_sizes(two).size(), std::size_t(2));
    CHECK_EQ(x4::pad_template(two, none).size, std::string("s"));
    none.size = "m", none.points.clear();
    const auto m = x4::pad_template(two, none);
    CHECK_EQ(m.size + *m.bays.at(0).sizes.begin(), std::string("mdock_m"));
    fit = x4::fit_ship({}, m, none);
    CHECK(near(fit.points.at(0).place.pos, {0, 0, 0}) && near(fit.points.at(1).place.pos, {0, 60, 0}));
    CHECK_THROWS(x4::pad_template(t, none));
    none.invisible = false;
    CHECK_THROWS(x4::fit_ship({}, t, none));
}

TEST(shell_checks_the_pilots_view) {
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Cockpit, t.cls = "cockpit", t.size = "l", t.around = t.points_stay = true;
    hull(t, {-5, -2, -5}, {5, -1, 5});  // a floor: all open ahead
    x4::ShellPart floor;
    floor.name = "floor", floor.collides = true, floor.fate = x4::ShellFate::Solid;
    t.shell = {floor};
    x4::ShellZone eye;
    eye.kind = x4::ShellZone::Kind::Eye;
    t.zones = {eye};
    x4::ShipImportOptions o;
    o.fit = o.centre = false;
    x4::GltfFile open, wall;
    piece(open, "floor", {0, 0, 0}, {-5, -2, -5}, {5, -1, 5});
    CHECK(!says(x4::fit_ship(open, t, o), "view"));
    wall = open;
    piece(wall, "wall", {0, 0, 0}, {-5, -5, 3}, {5, 5, 4});
    CHECK(says(x4::fit_ship(wall, t, o), "view from the helm"));
    CHECK(!says(x4::fit_ship(wall, t, o), "floor stays"));
    o.shell["floor"] = x4::ShellFate::Drop;
    CHECK(says(x4::fit_ship(open, t, o), "floor stays"));
}

TEST(exported_template_leaves_its_reference_out) {
    pugi::xml_document doc;
    CHECK(doc.load_string(kDock));
    const auto t = dock(doc.child("component"));
    x4::ShipImportOptions o;  // (fit and centre are on: the file's own size and place count nevertheless)
    x4::GltfFile g;
    piece(g, "hull", {0, 0, 0}, {-20, -10, -20}, {20, 0, 30});
    x4::GltfNode reference;
    reference.name = std::string(x4::kReferenceNode) + ".001";
    g.nodes.push_back(reference);
    piece(g, "kept", {0, 0, 0}, {-500, -500, -500}, {500, 500, 500});
    g.nodes.back().parent = 1;
    const auto fit = x4::fit_ship(g, t, o);
    CHECK(fit.on_template);
    CHECK_EQ(fit.triangles, std::size_t(12));
    CHECK(std::abs(fit.bounds.max[2] - 30) < 1e-3f && std::abs(fit.bounds.min[2] + 20) < 1e-3f);
}

TEST(own_cockpit_notes) {
    const auto root = std::filesystem::temp_directory_path() / "x4kit-own-cockpit-notes";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / ".x4kit" / "cockpits");
    auto put = [&](const char* file, const char* text) { std::ofstream(root / ".x4kit" / "cockpits" / file, std::ios::binary) << text; };
    put("a.json", R"({"id":"a","kind":"cockpit","ware":"cockpit_own_s_a","like":"ship_x","component":"ship_x_01","folder":"assets/units/size_s","source":"m.glb",
                      "shell":{"part_window":"keep"},"ships":["ship_x_a_macro"],"cockpit":false})");
    put("b.json", R"({"id":"b","kind":"cockpit","ware":"cockpit_own_s_b","folder":"assets/units/size_s","shell":{"p":"maybe"}})");  // broken: left alone
    put("c.json", R"({"id":"c","kind":"cockpit","ware":"bridge_arg_l_01","folder":"assets/interiors/bridges"})");  // not of an import
    const auto mine = x4::project_ships(root, x4::OwnKind::Cockpit);
    CHECK_EQ(mine.size(), std::size_t(1));
    if (mine.size() == 1) {
        CHECK(mine[0].options.shell.at("part_window") == x4::ShellFate::Keep);
        CHECK_EQ(mine[0].options.ships.size(), std::size_t(1));
    }
    CHECK_EQ(x4::own_cockpits(root).at("cockpit_own_s_a"), std::string("ship_x_01"));
    std::filesystem::remove_all(root);
}

// the connection turns a key's place, too, and the key stands in for what the part says of itself (X4.exe 9.00)
TEST(a_key_is_turned_with_its_connection) {
    const float h = std::sqrt(0.5f);
    x4::Model m;
    x4::ModelPart arm, gun;
    arm.name = "arm", gun.name = "gun", gun.parent = "arm";
    arm.within.pos = {5, 5, 5};  // folded
    arm.local = x4::Transform{{0, 1, 0}, {0, h, 0, h}} * arm.within;
    gun.local.pos = {0, 0, 1};
    m.parts = {arm, gun};
    auto key = x4::ani_track("arm", "turret_active", 1);
    key.keys[0] = {x4::AniKey{.value = {0, 0, 2}}};
    const auto pose = x4::weapon_pose(m, {key});
    const auto& a = pose.at("arm").pos;
    CHECK(std::abs(a[0] - 2) < 1e-4f && std::abs(a[1] - 1) < 1e-4f && std::abs(a[2]) < 1e-4f);
    CHECK(std::abs(pose.at("gun").pos[0] - 3) < 1e-4f);
}
