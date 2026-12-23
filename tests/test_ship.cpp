// own ships on small synthetic models: reading OBJ, FBX and glTF with their files, the XMF writer, collision shapes,
// fitting a model to a template (docs/SHIPS.md)
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "x4/collision.h"
#include "x4/error.h"
#include "x4/gltf.h"
#include "x4/inflate.h"
#include "x4/scene.h"
#include "x4/ship.h"
#include "x4/texture.h"
#include "x4/xmf.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

struct Folder {
    std::filesystem::path root;
    Folder() {
        root = std::filesystem::temp_directory_path() / ("x4kit-ship-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "model");
    }
    ~Folder() { std::filesystem::remove_all(root); }
    void put(const std::filesystem::path& rel, const std::string& text) const {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary) << text;
    }
    void put(const std::filesystem::path& rel, const Bytes& b) const {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    }
};

std::string as_text(const Bytes& b) { return {b.begin(), b.end()}; }

Bytes red_png() {
    x4::Image img{2, 2, {}};
    for (int i = 0; i < 4; ++i) img.rgba.insert(img.rgba.end(), {255, 0, 0, 255});
    return x4::write_png(img);
}

// a box of 2 x 1 x 4 (x y z), front faces counter-clockwise from outside (glTF, OBJ)
const char* kBoxObj =
    "mtllib box.mtl\n"
    "v -1 -0.5 -2\nv 1 -0.5 -2\nv 1 0.5 -2\nv -1 0.5 -2\nv -1 -0.5 2\nv 1 -0.5 2\nv 1 0.5 2\nv -1 0.5 2\n"
    "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
    "usemtl hull\n"
    "f 1/1 4/4 3/3 2/2\nf 5/1 6/2 7/3 8/4\nf 1/1 2/2 6/3 5/4\nf 4/1 8/4 7/3 3/2\nf 2/1 3/2 7/3 6/4\nf 1/1 5/2 8/3 4/4\n";

x4::GltfFile box_scene(bool inside_out = false) {
    x4::GltfFile g;
    x4::GltfPrimitive p;
    const float v[8][3] = {{-1, -.5f, -2}, {1, -.5f, -2}, {1, .5f, -2}, {-1, .5f, -2}, {-1, -.5f, 2}, {1, -.5f, 2}, {1, .5f, 2}, {-1, .5f, 2}};
    for (auto& q : v) p.positions.insert(p.positions.end(), {q[0], q[1], q[2]});
    const std::uint32_t quads[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {3, 7, 6, 2}, {1, 2, 6, 5}, {0, 4, 7, 3}};
    for (auto& q : quads) {
        if (inside_out) p.indices.insert(p.indices.end(), {q[0], q[2], q[1], q[0], q[3], q[2]});
        else p.indices.insert(p.indices.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
    }
    p.material = 0;
    g.materials.push_back({});
    g.materials[0].name = "hull";
    x4::GltfMesh m;
    m.primitives.push_back(p);
    g.meshes.push_back(m);
    x4::GltfNode n;
    n.mesh = 0;
    g.nodes.push_back(n);
    return g;
}

// a template by hand: a box hull 4 x 2 x 20 m around the origin, an engine at its back left, a cockpit inside
x4::ShipTemplate box_template() {
    x4::ShipTemplate t;
    t.ware = "ship_test_s_box", t.macro = "ship_test_s_box_macro", t.component = "ship_test_s_box", t.cls = "ship_s", t.size = "s";
    const auto g = box_scene();
    for (std::size_t i = 0; i < g.meshes[0].primitives[0].positions.size(); i += 3) {
        const float* q = &g.meshes[0].primitives[0].positions[i];
        // game space, from the glTF box: x mirrored, scaled to 4 x 2 x 20
        t.hull.positions.insert(t.hull.positions.end(), {-q[0] * 2, q[1] * 2, q[2] * 5});
    }
    t.hull.indices = g.meshes[0].primitives[0].indices;
    t.bounds = x4::bounds(t.hull);
    x4::ShipPoint e;
    e.name = "con_engine_01", e.tags = "engine small", e.kind = x4::ShipPointKind::Engine, e.place.pos = {-2, 0, -10};
    t.points.push_back(e);
    x4::ShipPoint c;
    c.name = "con_cockpit", c.tags = "cockpit", c.kind = x4::ShipPointKind::Cockpit, c.place.pos = {0, 0.5f, 5};
    t.points.push_back(c);
    return t;
}

}  // namespace

TEST(scene_obj_with_mtl_and_picture) {
    Folder f;
    f.put("model/box.obj", kBoxObj);
    f.put("model/box.mtl", "newmtl hull\nKd 0.5 0.25 1\nmap_Kd textures/red.png\n");
    f.put("model/textures/red.png", red_png());
    const auto g = x4::read_scene(f.root / "model" / "box.obj");
    CHECK_EQ(g.materials.size(), std::size_t(1));
    std::size_t tris = 0;
    for (auto& m : g.meshes)
        for (auto& p : m.primitives) tris += p.indices.size() / 3;
    CHECK_EQ(tris, std::size_t(12));
    CHECK(std::abs(g.materials[0].base_color[0] - 0.5f) < 1e-3f);
    CHECK(g.materials[0].base_image >= 0 && !g.images[static_cast<std::size_t>(g.materials[0].base_image)].bytes.empty());
    CHECK(!x4::scene_has_skeleton(g));
}

TEST(scene_refuses_files_outside_the_model_folder) {
    Folder f;
    f.put("model/box.obj", kBoxObj);
    f.put("model/box.mtl", "newmtl hull\nmap_Kd ../secret.png\n");
    f.put("secret.png", red_png());
    const auto g = x4::read_scene(f.root / "model" / "box.obj");
    CHECK(g.materials[0].base_image < 0 || g.images[static_cast<std::size_t>(g.materials[0].base_image)].bytes.empty());
    bool named = false;
    for (auto& n : g.notes) named |= n.str().find("outside its folder") != std::string::npos;
    CHECK(named);
    x4::SceneOptions allow;
    allow.allow_outside = true;
    allow.find_textures = false;
    const auto h = x4::read_scene(f.root / "model" / "box.obj", allow);
    CHECK(h.materials[0].base_image >= 0 && !h.images[static_cast<std::size_t>(h.materials[0].base_image)].bytes.empty());
}

TEST(scene_finds_pictures_by_their_names) {
    Folder f;
    f.put("model/box.obj", std::string(kBoxObj).substr(std::string(kBoxObj).find('\n') + 1));  // no mtllib
    f.put("model/box_BaseColor.png", red_png());
    f.put("model/box_normal.png", red_png());
    const auto g = x4::read_scene(f.root / "model" / "box.obj");
    CHECK_EQ(g.materials.size(), std::size_t(1));
    CHECK(g.materials[0].base_image >= 0);
    CHECK(g.materials[0].normal_image >= 0);
}

TEST(scene_gltf_with_its_own_files) {
    Folder f;
    const auto glb = x4::write_glb(box_scene());
    // the .glb's binary chunk as a buffer file beside a .gltf, and a picture by uri
    const std::uint32_t json_len = glb[12] | glb[13] << 8 | glb[14] << 16 | glb[15] << 24;
    std::string json = as_text(Bytes(glb.begin() + 20, glb.begin() + 20 + json_len));
    const Bytes bin(glb.begin() + 20 + json_len + 8, glb.end());
    const auto buffers = json.find("\"buffers\":[{");
    CHECK(buffers != std::string::npos);
    json.insert(buffers + 12, "\"uri\":\"box%20data.bin\",");
    f.put("model/box.gltf", json);
    f.put("model/box data.bin", bin);
    const auto g = x4::read_scene(f.root / "model" / "box.gltf");
    CHECK_EQ(g.meshes.size(), std::size_t(1));
    CHECK_EQ(g.meshes[0].primitives[0].indices.size(), std::size_t(36));
    // the same .gltf alone, its buffer missing: a message, no crash
    std::filesystem::remove(f.root / "model" / "box data.bin");
    CHECK_THROWS(x4::read_scene(f.root / "model" / "box.gltf"));
}

TEST(scene_fbx_ascii) {
    const std::string fbx =
        "; FBX 7.4.0 project file\nFBXHeaderExtension:  {\n FBXHeaderVersion: 1003\n FBXVersion: 7400\n}\n"
        "GlobalSettings:  {\n Version: 1000\n Properties70:  {\n  P: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
        "  P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",100\n }\n}\nObjects:  {\n"
        " Geometry: 1, \"Geometry::tri\", \"Mesh\" {\n  Vertices: *9 {\n   a: 0,0,0,1,0,0,0,1,0\n  }\n"
        "  PolygonVertexIndex: *3 {\n   a: 0,1,-3\n  }\n  GeometryVersion: 124\n }\n"
        " Model: 2, \"Model::tri\", \"Mesh\" {\n  Version: 232\n }\n}\nConnections:  {\n C: \"OO\",1,2\n C: \"OO\",2,0\n}\n";
    const auto g = x4::read_scene(Bytes(fbx.begin(), fbx.end()), x4::SceneFormat::Fbx);
    CHECK_EQ(g.meshes.size(), std::size_t(1));
    // a unit scale of 100: centimetres, so the 1-unit triangle is 1 m in the scene, through the root's placement
    const auto global = x4::gltf_global(g);
    CHECK(std::abs(global[0][0] - 1.0f) < 1e-4f || std::abs(global[0][0] - 0.01f) < 1e-6f);
    CHECK_THROWS(x4::read_scene(Bytes{'n', 'o'}, x4::SceneFormat::Fbx));
}

TEST(xmf_writer_keeps_odd_slots) {
    x4::XmfFile f;
    f.primitive = 4, f.vertex_count = 3, f.index_count = 3, f.culling_cw = 1, f.optimization = 1;
    x4::XmfBuffer v;
    v.format = x4::kXmfDeclared, v.compressed = true, v.item_count = 3, v.item_size = 12, v.sections = 1;
    v.elements = {{x4::kFloat3, x4::kPosition, 0, 0}};
    v.data.assign(36, 0);
    v.unknown = {0, 0x40000000u, 0, 0, 0x3f800000u};
    x4::XmfBuffer ix;
    ix.type = 30, ix.format = x4::kXmfIndex16, ix.compressed = true, ix.item_count = 3, ix.item_size = 2, ix.sections = 1;
    ix.data = {0, 0, 1, 0, 2, 0};
    f.buffers = {v, ix};
    auto bytes = x4::write_xmf(f);
    bytes[0x40 + 0x3c + 6] = 0x5a;  // padding of the first element, as some exporters leave it
    bytes[0x40 + 0x3c + 8 * 15] = 7;  // an unused slot that is not "0xffffffff, 0"
    const auto r = x4::read_xmf(bytes);
    CHECK_EQ(r.buffers[0].odd_slots.size(), std::size_t(128));
    CHECK(x4::write_xmf(r) == bytes);
    CHECK_EQ(r.culling_cw, std::uint8_t(1));
}

TEST(collision_shapes) {
    // two cubes far apart: one hull would fill the gap, pieces do not
    std::vector<float> pos;
    std::vector<std::uint32_t> idx;
    for (float off : {0.0f, 10.0f}) {
        const auto base = static_cast<std::uint32_t>(pos.size() / 3);
        for (int i = 0; i < 8; ++i) pos.insert(pos.end(), {off + float(i & 1), float(i >> 1 & 1), float(i >> 2)});
        const std::uint32_t q[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {1, 3, 7, 5}, {0, 4, 6, 2}};
        for (auto& f : q) idx.insert(idx.end(), {base + f[0], base + f[1], base + f[2], base + f[0], base + f[2], base + f[3]});
    }
    const auto pieces = x4::convex_pieces(pos, idx, 8);
    CHECK_EQ(pieces.size(), std::size_t(2));
    const auto hull = x4::read_trusted_jcs(x4::write_hull_jcs(pieces));
    CHECK_EQ(hull.type, 7);  // a compound
    CHECK_EQ(hull.children, std::size_t(2));
    const auto one = x4::read_trusted_jcs(x4::write_hull_jcs({pos}));
    CHECK_EQ(one.type, 6);
    CHECK(std::abs(one.max[0] - 11) < 0.01f);
    const auto mesh = x4::read_trusted_jcs(x4::write_mesh_jcs(pos, idx));
    CHECK_EQ(mesh.type, 12);
    CHECK_EQ(mesh.triangles, std::size_t(24));
    CHECK_THROWS(x4::write_mesh_jcs(pos, std::vector<std::uint32_t>{0, 1, 99}));
}

TEST(ship_fit_to_template) {
    const auto like = box_template();
    x4::ShipImportOptions o;
    o.id = "box";
    auto fit = x4::fit_ship(box_scene(), like, o);
    // 4 m long in the file, 20 m like the template
    CHECK(std::abs(fit.scale - 5) < 1e-4f);
    CHECK(std::abs((fit.bounds.max[2] - fit.bounds.min[2]) - 20) < 1e-3f);
    CHECK(std::abs(fit.bounds.max[0] - 5) < 1e-3f);  // 2 m wide, times 5
    CHECK(fit.checks.empty());
    // the file has no normals: the made ones point out of the box, those of a corner lie between its faces
    for (std::size_t v = 0; v < fit.hull.positions.size(); v += 3) {
        const auto* p = &fit.hull.positions[v];
        const auto* n = &fit.hull.normals[v];
        CHECK(p[0] * n[0] + p[1] * n[1] + p[2] * n[2] > 0);
    }
    // the engine at the back left of the template's box, at the back left of the new one, on its skin
    const auto& e = fit.points[0];
    CHECK(e.kind == x4::ShipPointKind::Engine);
    CHECK(std::abs(e.place.pos[0] + 5) < 1e-3f && std::abs(e.place.pos[2] + 10) < 1e-3f);
    // a point placed by hand stays where it was put
    o.points["con_cockpit"].pos = {1, 2, 3};
    fit = x4::fit_ship(box_scene(), like, o);
    CHECK(fit.points[1].place.pos == (std::array<float, 3>{1, 2, 3}));
    // and keeps the way the template has it (a turret below the hull), unless it is turned by hand; 0 0 0 -1 means straight
    auto below = like;
    below.points[1].place.rot = {0, 0, 1, 0};
    CHECK(x4::fit_ship(box_scene(), below, o).points[1].place.rot == (std::array<float, 4>{0, 0, 1, 0}));
    o.points["con_cockpit"].rot = {0, 0, 0, -1};
    CHECK(x4::fit_ship(box_scene(), below, o).points[1].place.rot == (std::array<float, 4>{0, 0, 0, -1}));
    // the file's front is -z: turned round, the same box
    o.forward = x4::Axis::MinusZ;
    fit = x4::fit_ship(box_scene(), like, o);
    CHECK(std::abs((fit.bounds.max[2] - fit.bounds.min[2]) - 20) < 1e-3f);
    // inside out is named
    o.forward = x4::Axis::PlusZ;
    fit = x4::fit_ship(box_scene(true), like, o);
    CHECK(!fit.checks.empty());
    // front and top on one axis
    o.up = x4::Axis::MinusZ;
    CHECK_THROWS(x4::fit_ship(box_scene(), like, o));
    // a node at x = +1 in the file (glTF: the ship's left when it looks along +z) lands left in the game, at x < 0
    o.up = x4::Axis::PlusY;
    const auto t = x4::ship_point_from_model({1, 0, 0}, x4::fit_ship(box_scene(), like, o), o);
    CHECK(t.pos[0] < 0);
}
