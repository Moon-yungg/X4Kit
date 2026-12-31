// own ships on small synthetic models: reading OBJ, FBX and glTF with their files, the XMF writer, collision shapes,
// fitting a model to a template (docs/SHIPS.md)
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../core/src/own_meshes.h"
#include "../core/src/own_motion.h"
#include "../core/src/weapon_parts.h"
#include "check.h"
#include "x4/ani.h"
#include "x4/catalog.h"
#include "x4/collision.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/gltf.h"
#include "x4/index.h"
#include "x4/map_edit.h"
#include "x4/inflate.h"
#include "x4/model.h"
#include "x4/scene.h"
#include "x4/ship.h"
#include "x4/texture.h"
#include "x4/xmf.h"
#include "x4/xml.h"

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

// a game with one ship and one landing pad, and a mod
struct Yard : Folder {
    std::shared_ptr<const x4::GameFs> game, base;
    Yard() {
        put("version.dat", std::string("900"));
        std::vector<x4::CatalogInput> in;
        auto add = [&](const char* path, const std::string& text) {
            const auto src = "src/" + std::to_string(in.size());
            put(src, text);
            in.push_back({path, root / src});
        };
        add("libraries/wares.xml", "<wares><ware id='ship_test_s_box' name='{20101,1}' transport='ship'><component ref='ship_test_s_box_macro'/></ware></wares>");
        add("libraries/material_library.xml", "<materiallibrary/>");
        add("libraries/icons.xml", "<icons/>");
        add("t/0001-l044.xml", "<language id='44'><page id='20101'><t id='1'>Box</t></page></language>");
        add("index/macros.xml", "<index><entry name='ship_test_s_box_macro' value='assets\\units\\size_s\\macros\\ship_test_s_box_macro'/><entry name='area_macro' value='assets\\macros\\area_macro'/>"
                                "<entry name='bay_macro' value='assets\\macros\\bay_macro'/><entry name='big_macro' value='assets\\macros\\big_macro'/><entry name='large_macro' value='assets\\macros\\large_macro'/></index>");
        add("index/components.xml", "<index><entry name='ship_test_s_box' value='assets\\units\\size_s\\ship_test_s_box'/><entry name='area' value='assets\\dock\\area'/><entry name='bay' value='assets\\bay'/></index>");
        add("assets/units/size_s/macros/ship_test_s_box_macro.xml", "<macros><macro name='ship_test_s_box_macro' class='ship_s'><component ref='ship_test_s_box'/><properties><identification name='{20101,1}'/><hull max='1'/></properties></macro></macros>");
        add("assets/units/size_s/ship_test_s_box.xml", "<components><component name='ship_test_s_box' class='ship_s'><source geometry='assets\\units\\size_s\\ship_test_s_box_data'/><connections>"
                                                       "<connection name='space' tags='ship '/><connection name='con_hull' tags='part '><parts><part name='part_main'/></parts></connection>"
                                                       "<connection name='con_engine_01' tags='engine small '/><connection name='con_cockpit' tags='cockpit '/></connections></component></components>");
        const auto area = [](const char* name, const char* bay) {
            return std::string("<macros><macro name='") + name + "' class='dockarea'><component ref='area'/><connections><connection ref='b1'><macro ref='" + bay + "' connection='x'/></connection></connections></macro></macros>";
        };
        const auto bay = [](const char* name, const char* size) {
            return std::string("<macros><macro name='") + name + "' class='dockingbay'><component ref='bay'/><properties><dock external='1'/><docksize tags='" + size + "'/></properties></macro></macros>";
        };
        add("assets/macros/area_macro.xml", area("area_macro", "bay_macro"));
        add("assets/macros/large_macro.xml", area("large_macro", "big_macro"));
        add("assets/macros/bay_macro.xml", bay("bay_macro", "dock_s"));
        add("assets/macros/big_macro.xml", bay("big_macro", "dock_m"));
        add("assets/dock/area.xml", "<components><component name='area' class='dockarea'><source geometry='assets\\area_data'/><connections><connection name='root' tags='part component '><parts><part name='part_main'/></parts></connection>"
                                    "<connection name='b1' tags='dockingbay' parent='part_main'/></connections></component></components>");
        add("assets/bay.xml", "<components><component name='bay' class='dockingbay'><source geometry='assets\\bay_data'/><connections><connection name='x' tags='component '/><connection name='floor' tags='part '><parts><part name='part_floor'/></parts></connection>"
                              "<connection name='stand' tags='dockpos ' parent='part_floor'/><connection name='in' tags='todock '><offset><position x='0' y='30' z='0'/></offset></connection>"
                              "<connection name='out' tags='launchpos '><offset><position x='0' y='20' z='0'/></offset></connection></connections></component></components>");
        x4::write_catalog(root / "01.cat", in);
        put("mod/content.xml", std::string("<content id='my_mod'/>"));
        reload();
    }
    void reload() {
        x4::GameFsOptions o;
        o.game = root;
        base = x4::GameFs::open(o);
        o.extension_folders = {root / "mod"};
        game = x4::GameFs::open(o);
    }
    x4::EntityStore store() const {
        return {game, base, std::make_shared<const x4::AssetIndex>(x4::AssetIndex::load(*game)), "my_mod", [g = game](int l) { return std::make_shared<const x4::TextDb>(x4::TextDb::load(*g, l)); }};
    }
    void save(const x4::EditedFiles& files) {
        x4::write_project_files(*base, root / "mod", files);
        reload();
    }
    void import(const x4::GltfFile& model, const x4::ShipTemplate& like, const x4::ShipImportOptions& o) {
        const auto files = x4::import_ship(store(), *game, "my_mod", model, like, o);
        x4::ProjectShip notes;
        notes.id = o.id, notes.ware = files.ware, notes.like = like.ware, notes.options = o;
        x4::write_ship(*base, root / "mod", files, notes);
        reload();
    }
    std::shared_ptr<const pugi::xml_document> component(const char* name) const { return store().document(store().index().components.resolve(name)->path); }
};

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

TEST(scene_reads_the_games_own_models) {
    Folder f;
    x4::Mesh m;
    m.positions = {0, 0, 0, 0, 2, 0, 3, 0, 0, 0, 0, 1}, m.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1}, m.uvs = {0, 0, 0, 1, 1, 0, 0, 0};
    m.indices = {0, 1, 2, 0, 2, 3}, m.groups = {{"", 0, 6}};
    m.colors = {10, 20, 30, 255, 1, 2, 3, 4, 5, 6, 7, 8, 9, 9, 9, 9}, m.masks = {200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    f.put("mod/content.xml", std::string("<content id='other'/>"));
    f.put("mod/libraries/material_library.xml", std::string("<diff><add sel='/materiallibrary'><collection name='own'><material name='skin' shader='P1_complex_surface.fx' blendmode='NONE'><properties/></material></collection></add></diff>"));
    f.put("mod/assets/units/hull_data/part_main-lod0.xmf", x4::hull_xmf(m, {"own.skin"}));
    f.put("mod/assets/units/hull_data/part_box-lod0.xmf", x4::hull_xmf(m, {"nobody.knows"}));
    f.put("mod/assets/units/hull.xml", std::string(
        "<components><component name='hull' class='ship_s'><source geometry='extensions\\other\\assets\\units\\hull_data'/><connections>"
        "<connection name='c1' tags='part'><offset><position x='10' y='0' z='0'/></offset><parts><part name='part_main'/></parts></connection>"
        "<connection name='c2' tags='part' parent='part_main'><offset><position x='0' y='5' z='0'/></offset><parts><part name='part_box'/><part name='part_gone'/><part name='../../../x'/></parts></connection>"
        "<connection name='c3' tags='part collisiononly'><parts><part name='part_box'/></parts></connection>"
        "<connection name='con_engine_01' tags='engine' parent='part_main'><offset><position x='1' y='0' z='-4'/></offset></connection></connections></component></components>"));
    f.put("mod/assets/units/macros/hull_macro.xml", std::string("<macros><macro name='hull_macro' class='ship_s'><component ref='hull'/></macro></macros>"));
    for (auto file : {"hull.xml", "macros/hull_macro.xml"}) {
        const auto g = x4::read_scene(f.root / "mod/assets/units" / file);
        CHECK_EQ(g.meshes.size(), std::size_t(2));
        const auto& p = g.meshes.at(0).primitives.at(0);
        CHECK(p.positions[0] == -10 && p.positions[3] == -10 && p.positions[4] == 2 && p.positions[6] == -13);  // x mirrored
        CHECK(p.indices == std::vector<std::uint32_t>({0, 1, 2, 0, 2, 3}));
        CHECK(p.colors == m.colors && p.masks == m.masks);
        CHECK(g.meshes[1].primitives.at(0).positions[1] == 5 && g.meshes[1].primitives[0].positions[0] == -10);  // on its parent
        const auto at = std::ranges::find_if(g.nodes, [](auto& n) { return n.name == "con_engine_01"; });
        CHECK(at != g.nodes.end() && at->mesh < 0 && at->local[12] == -11 && at->local[14] == -4);
        CHECK_EQ(g.notes.size(), std::size_t(2));  // a part without a file, a material nobody has
    }
    const auto alone = x4::read_scene(f.root / "mod/assets/units/hull_data/part_main-lod0.xmf");
    CHECK(alone.nodes.size() == 1 && alone.nodes[0].name == "part_main" && alone.materials.at(0).name == "own.skin");
    f.put("lone.xml", std::string("<components><component name='a'><connections><connection name='x'><parts><part name='p'/></parts></connection></connections></component></components>"));
    CHECK_THROWS(x4::read_scene(f.root / "lone.xml"));
    f.put("other.xml", std::string("<wares/>"));
    CHECK_THROWS(x4::read_scene(f.root / "other.xml"));
    f.put("bad.xmf", std::string("XUMF"));
    CHECK_THROWS(x4::read_scene(f.root / "bad.xmf"));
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
    for (auto& note : g.notes)
        for (auto& arg : note.args) CHECK(arg.find(".mtl") == arg.npos);  // (none is named, so none is missed)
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
    // room for a cockpit in a hull that has none: cut along the box's faces, and no group's own hull reaches into it
    {
        x4::Mesh m;
        for (int i = 0; i < 8; ++i) m.positions.insert(m.positions.end(), {i & 1 ? 2.0f : -2.0f, i >> 1 & 1 ? 1.0f : -1.0f, i >> 2 ? 5.0f : -5.0f});
        m.indices.assign(idx.begin(), idx.begin() + 36);
        x4::Bounds box;
        box.min = {-0.8f, -0.5f, 1}, box.max = {0.8f, 3, 4}, box.empty = false;
        const auto groups = x4::outside_boxes(m, std::vector{box});
        CHECK(groups.size() > 3);
        double area = 0;
        for (auto& g : groups) {
            bool apart = false;
            for (std::size_t k = 0; k < 3; ++k) {
                float lo = 1e9f, hi = -1e9f;
                for (std::size_t v = 0; v < g.vertex_count(); ++v) lo = std::min(lo, g.positions[v * 3 + k]), hi = std::max(hi, g.positions[v * 3 + k]);
                apart |= hi <= box.min[k] || lo >= box.max[k];
            }
            CHECK(apart);
            for (std::size_t t = 0; t + 2 < g.indices.size(); t += 3) {
                auto at = [&](std::size_t c, std::size_t k) { return double(g.positions[g.indices[t + c] * 3 + k]); };
                double u[3], w[3];
                for (std::size_t k = 0; k < 3; ++k) u[k] = at(1, k) - at(0, k), w[k] = at(2, k) - at(0, k);
                area += std::hypot(u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]) / 2;
            }
        }
        CHECK(std::abs(area - (2 * (4 * 2 + 4 * 10 + 2 * 10) - 1.6 * 3)) < 0.01);  // all of it but the hole in the roof
        CHECK_EQ(x4::outside_boxes(m, {}).size(), std::size_t(1));
        box.min = {-9, -9, -9}, box.max = {9, 9, 9};
        CHECK(x4::outside_boxes(m, std::vector{box}).empty());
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

    // 9.00 keeps them in another layout: there and back nothing is lost, and Jolt reads the same from both
    for (const auto& old : {x4::write_hull_jcs(pieces), x4::write_hull_jcs({pos}), x4::write_mesh_jcs(pos, idx)}) {
        CHECK_EQ(x4::jcs_layout(old), 800);
        const auto now = x4::jcs_for(old, 900);
        CHECK_EQ(x4::jcs_layout(now), 900);
        CHECK(x4::jcs_for(now, 900) == now && x4::jcs_for(now, 800) == old);
        CHECK_EQ(x4::read_trusted_jcs(now).triangles, x4::read_trusted_jcs(old).triangles);
        CHECK_EQ(x4::jcs_layout(std::span(now).first(now.size() - 1)), 0);
    }
    CHECK_THROWS(x4::jcs_for(std::vector<std::uint8_t>(40, 0xff), 900));
}

// a frame of eight sides round a hole, 10 to 12 m from the middle, 2 m deep; front faces outwards
static x4::GltfFile frame_scene() {
    x4::GltfPrimitive p;
    const float ring[4][2] = {{10, -1}, {12, -1}, {12, 1}, {10, 1}};
    for (int i = 0; i < 8; ++i)
        for (auto& [r, z] : ring) p.positions.insert(p.positions.end(), {r * std::cos(float(i) * 0.785398f), r * std::sin(float(i) * 0.785398f), z});
    for (std::uint32_t i = 0; i < 8; ++i)
        for (std::uint32_t k = 0; k < 4; ++k) {
            const std::uint32_t a = i * 4 + k, b = i * 4 + (k + 1) % 4, c = (i + 1) % 8 * 4 + (k + 1) % 4, d = (i + 1) % 8 * 4 + k;
            p.indices.insert(p.indices.end(), {a, d, c, a, c, b});
        }
    auto g = box_scene();
    g.meshes[0].primitives[0].positions = p.positions, g.meshes[0].primitives[0].indices = p.indices;
    return g;
}

TEST(collision_leaves_a_ring_open) {
    const auto g = frame_scene();
    const auto& p = g.meshes[0].primitives[0];
    // a piece leaves the middle free when all of it lies to one side of a circle of 5 m
    auto across = [](const std::vector<float>& q) {
        for (int k = 0; k < 32; ++k) {
            float near = 1e30f;
            for (std::size_t i = 0; i < q.size(); i += 3) near = std::min(near, q[i] * std::cos(float(k) * 0.19635f) + q[i + 1] * std::sin(float(k) * 0.19635f));
            if (near > 5) return false;
        }
        return true;
    };
    CHECK(across(x4::convex_pieces(p.positions, p.indices, 48).at(0)));  // by volume alone it is a disc
    const auto pieces = x4::convex_pieces(p.positions, p.indices, 48, across);
    CHECK(pieces.size() > 3 && pieces.size() <= 48);
    for (auto& q : pieces) CHECK(!across(q));
}

TEST(own_highway_sign) {
    Yard y;
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Gate, t.cls = "adsignobject", t.size = "highwaysign", t.around = t.points_stay = true;
    t.ware = t.macro = "old_sign_macro", t.component = "old_sign", t.component_file = "extensions/my_mod/assets/props/signs/old_sign.xml", t.folder = "assets/props/signs";
    t.hull = x4::fit_ship(frame_scene(), box_template(), [] { x4::ShipImportOptions o; o.fit = o.centre = false; return o; }()).hull;
    t.bounds = x4::bounds(t.hull);
    x4::ShellPart frame;
    frame.name = "part_main", frame.connection = "con_main", frame.fate = x4::ShellFate::Drop, frame.bounds = t.bounds;
    t.shell = {frame};
    x4::ShipImportOptions o;
    o.id = "mast", o.like = t.ware, o.name = "Star Mast";
    y.put("mod/assets/props/signs/old_sign.xml", "<components><component name='old_sign' class='adsignobject'><source geometry='assets\\old_sign_data'/><connections><connection name='space' tags='object '/>"
          "<connection name='con_main' tags='part '><parts><part name='part_main'/></parts></connection><connection name='con_ad' tags='adspot '/></connections></component></components>");
    y.put("mod/assets/props/signs/macros/old_sign_macro.xml", "<macros><macro name='old_sign_macro' class='adsignobject'><component ref='old_sign'/></macro></macros>");
    y.put("mod/index/macros.xml", "<diff><add sel='/index'><entry name='old_sign_macro' value='extensions\\my_mod\\assets\\props\\signs\\macros\\old_sign_macro'/></add></diff>");
    y.put("mod/index/components.xml", "<diff><add sel='/index'><entry name='old_sign' value='extensions\\my_mod\\assets\\props\\signs\\old_sign'/></add></diff>");
    y.reload();
    y.import(frame_scene(), t, o);
    // where pictures hang stays; it is one of a highway's, and no gate
    CHECK(static_cast<bool>(y.component("highwaysign_own_mast")->select_node("//connection[@name='con_ad']")));
    const auto models = x4::own_highway_models(y.store(), 44);
    CHECK_EQ(models.size(), std::size_t(1));
    CHECK(models.at(0).macro == "highwaysign_own_mast_macro" && models[0].label == "Star Mast");
    CHECK(x4::own_gate_models(y.store(), 44).empty());
    x4::remove_ship(y.store(), *y.base, y.root / "mod", "mast", x4::OwnKind::Gate);
    y.reload();
    CHECK(x4::own_highway_models(y.store(), 44).empty() && std::filesystem::exists(y.root / "mod/assets/props/signs/old_sign.xml"));
}

TEST(own_gate_model) {
    Yard y;
    // a template by hand: a frame of 24 m whose sheet has 16, and lies 3 m before the frame's middle
    x4::ShipTemplate t;
    t.kind = x4::OwnKind::Gate, t.cls = "gate", t.size = "gate", t.around = t.points_stay = true;
    t.ware = t.macro = "old_gate_macro", t.component = "old_gate", t.component_file = "assets/props/gates/old_gate.xml", t.folder = "assets/props/gates";
    t.hull = x4::fit_ship(frame_scene(), box_template(), [] { x4::ShipImportOptions o; o.fit = o.centre = false; return o; }()).hull;
    t.bounds = x4::bounds(t.hull);
    x4::ShellPart frame, sheet;
    frame.name = "part_main", frame.connection = "con_main", frame.fate = x4::ShellFate::Drop, frame.collides = true, frame.bounds = t.bounds;
    sheet.name = "triggerpart_eventhorizon", sheet.connection = "con_sheet", sheet.what = x4::ShellPart::What::Works;
    t.shell = {frame, sheet};
    x4::ShellZone z;
    z.kind = x4::ShellZone::Kind::Opening, z.name = sheet.name, z.place.pos = {0, 0, 3};
    z.box.min = {-5, -5, -2}, z.box.max = {5, 5, 2}, z.box.empty = false;
    t.zones = {z};
    x4::ShipImportOptions o;
    o.id = "ring", o.like = t.ware, o.name = "Star Ring";

    // as wide as the template and round its sheet; what fills the opening is told
    auto g = frame_scene();
    for (auto& v : g.meshes[0].primitives[0].positions) v /= 2;
    const auto fit = x4::fit_ship(g, t, o);
    CHECK(std::abs(fit.bounds.max[0] - 12) < 0.01f && std::abs((fit.bounds.max[2] + fit.bounds.min[2]) / 2 - 3) < 0.01f);
    CHECK(fit.checks.empty());
    CHECK_EQ(x4::fit_ship(box_scene(), t, o).checks.at(0).text, std::string("The model reaches into the opening: ships could not fly through."));

    y.put("mod/assets/props/gates/old_gate.xml", "<components><component name='old_gate' class='gate'><source geometry='assets\\old_gate_data'/><layers><layer><lights><omni name='lamp'><offset><position x='11' y='0' z='0'/></offset></omni>"
          "<omni name='glow'/></lights></layer></layers><connections><connection name='space' tags='gate '/><connection name='con_main' tags='part '><parts><part name='part_main'/></parts></connection>"
          "<connection name='con_sheet' tags='part triggerpart '><parts><part name='triggerpart_eventhorizon'/></parts></connection></connections></component></components>");
    y.put("mod/assets/props/gates/macros/old_gate_macro.xml", "<macros><macro name='old_gate_macro' class='gate'><component ref='old_gate'/><properties><hull invulnerable='1'/></properties></macro></macros>");
    y.put("mod/index/macros.xml", "<diff><add sel='/index'><entry name='old_gate_macro' value='extensions\\my_mod\\assets\\props\\gates\\macros\\old_gate_macro'/></add></diff>");
    y.put("mod/index/components.xml", "<diff><add sel='/index'><entry name='old_gate' value='extensions\\my_mod\\assets\\props\\gates\\old_gate'/></add></diff>");
    y.reload();
    t.component_file = "extensions/my_mod/assets/props/gates/old_gate.xml";
    y.import(g, t, o);
    const auto made = y.component("gate_own_ring");
    CHECK(made->select_node("//part[@name='triggerpart_eventhorizon']") && made->select_node("//part[@ref='gate_own_ring_hull.part_main']") && !made->select_node("//part[@name='part_main']"));
    CHECK(made->select_node("//omni[@name='glow']") && !made->select_node("//omni[@name='lamp']"));
    const auto models = x4::own_gate_models(y.store(), 44);
    CHECK_EQ(models.size(), std::size_t(1));
    CHECK(models.at(0).macro == "gate_own_ring_macro" && models[0].label == "Star Ring" && !models[0].accelerator);
    CHECK_EQ(x4::project_models(y.root / "mod").size(), std::size_t(1));

    x4::remove_ship(y.store(), *y.base, y.root / "mod", "ring", x4::OwnKind::Gate);
    y.reload();
    CHECK(x4::own_gate_models(y.store(), 44).empty());
    CHECK(!std::filesystem::exists(y.root / "mod/assets/textures") && !std::filesystem::exists(y.root / "mod/assets/props/gates/gate_own_ring_data") && std::filesystem::exists(y.root / "mod/assets/props/gates/old_gate.xml"));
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

// ---- moving parts of the modder's own (docs/SHIPS.md) ----

namespace {

using Quat = std::array<float, 4>;
constexpr float kPi = std::numbers::pi_v<float>;

Quat about(std::array<float, 3> axis, float degrees) {
    const float l = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]), a = degrees * kPi / 360;
    return {axis[0] / l * std::sin(a), axis[1] / l * std::sin(a), axis[2] / l * std::sin(a), std::cos(a)};
}
x4::GltfMatrix trs(std::array<float, 3> t, Quat q, std::array<float, 3> s) {
    x4::GltfMatrix m{};
    const x4::Transform r{{}, q};
    for (std::size_t c = 0; c < 3; ++c) {
        std::array<float, 3> e{};
        e[c] = s[c];
        const auto v = r.rotate(e);
        for (std::size_t k = 0; k < 3; ++k) m[c * 4 + k] = v[k];
    }
    m[12] = t[0], m[13] = t[1], m[14] = t[2], m[15] = 1;
    return m;
}
int add_node(x4::GltfFile& g, const char* name, int parent, int mesh, std::array<float, 3> t, Quat q = {0, 0, 0, 1}, std::array<float, 3> s = {1, 1, 1}) {
    x4::GltfNode n;
    n.name = name, n.parent = parent, n.mesh = mesh, n.translation = t, n.rotation = q, n.scale = s, n.local = trs(t, q, s);
    g.nodes.push_back(n);
    return static_cast<int>(g.nodes.size()) - 1;
}
x4::GltfChannel turning(int node, std::vector<float> times, std::vector<Quat> turns) {
    x4::GltfChannel c;
    c.node = node, c.times = std::move(times);
    for (auto& q : turns) c.values.insert(c.values.end(), q.begin(), q.end());
    return c;
}

// what is turned or mirrored in the file takes its light from the same side as its shape
TEST(ship_fit_turns_normals_with_the_object) {
    for (const float side : {1.0f, -1.0f})
        for (const Quat& turn : {about({1, 0, 0}, 90), about({1, 0, 0}, -90), about({1, 2, 3}, 40)}) {
            auto g = box_scene();
            auto& p = g.meshes[0].primitives[0];
            for (std::size_t i = 0; i < p.positions.size(); i += 3) {  // (every corner's points away from the middle)
                const float x = p.positions[i], y = p.positions[i + 1], z = p.positions[i + 2], l = std::sqrt(x * x + y * y + z * z);
                p.normals.insert(p.normals.end(), {x / l, y / l, z / l});
            }
            g.nodes.clear();
            add_node(g, "hull", -1, 0, {}, turn, {side, 1, 1});
            x4::ShipImportOptions o;
            o.id = "box";
            const auto fit = x4::fit_ship(g, box_template(), o);
            for (std::size_t i = 0; i < fit.hull.positions.size(); i += 3) {
                float along = 0, l = 0;
                for (std::size_t k = 0; k < 3; ++k) {
                    const float d = fit.hull.positions[i + k] - (fit.bounds.max[k] + fit.bounds.min[k]) / 2;
                    along += d * fit.hull.normals[i + k], l += d * d;
                }
                CHECK(along > 0.999f * std::sqrt(l));
            }
        }
}

// a hull, a wing (turned and mirrored in the file, as exporters leave them) with a flap and an empty for the engine below it
struct Winged {
    x4::GltfFile g = box_scene();
    int wing, flap, engine;
    Quat rest = about({0, 1, 0}, 30);
    Winged() {
        g.nodes[0].name = "hull";
        wing = add_node(g, "Wing.Left", 0, 0, {1.5f, 0.2f, -0.5f}, rest, {-0.5f, 0.2f, 0.3f});
        flap = add_node(g, "flap", wing, 0, {2, 0, 1}, about({1, 0, 0}, 10), {0.4f, 0.4f, 0.4f});
        engine = add_node(g, "con_engine_01", wing, -1, {1, 0, 0});
        x4::GltfAnimation fold;
        fold.name = "fold";
        auto then = [&](std::array<float, 3> axis, float degrees) { return (x4::Transform{{}, rest} * x4::Transform{{}, about(axis, degrees)}).rot; };
        fold.channels.push_back(turning(wing, {1, 1.5f, 2}, {rest, then({0, 0, 1}, 50), then({0.2f, 0, 1}, 120)}));
        x4::GltfChannel way;
        way.node = wing, way.path = x4::GltfChannel::Path::Translation, way.times = {1, 2}, way.values = {1.5f, 0.2f, -0.5f, 1.2f, 0.4f, -0.5f};
        fold.channels.push_back(way);
        g.clips.push_back(fold);
        x4::GltfAnimation wag;
        wag.name = "wag";
        wag.channels.push_back(turning(flap, {0, 0.5f, 1}, {about({1, 0, 0}, 10), about({1, 0, 0}, 50), about({1, 0, 0}, 10)}));
        g.clips.push_back(wag);
        x4::GltfAnimation still;  // baked, as some exporters do for every object: moves nothing
        still.name = "still";
        still.channels.push_back(turning(wing, {0, 1}, {rest, {-rest[0], -rest[1], -rest[2], -rest[3]}}));
        g.clips.push_back(still);
    }
};

const x4::ShipFit::OwnPart& own_part(const x4::ShipFit& fit, const std::string& object) {
    for (auto& p : fit.own)
        if (p.object == object) return p;
    throw std::runtime_error("no part " + object);
}

// how far the corners of `part` are, moved by its way (and `above`), from where a model standing so in the file has them
float farthest(const x4::ShipFit& fit, const std::string& part, const x4::Transform& move, const x4::ShipFit& standing) {
    float far = 0;
    for (std::size_t g = 0; g < fit.hull.groups.size(); ++g) {
        if (fit.group_part[g] != part) continue;
        for (std::uint32_t k = 0; k < fit.hull.groups[g].count; ++k) {
            const float* a = &fit.hull.positions[fit.hull.indices[fit.hull.groups[g].first + k] * 3];
            const float* b = &standing.hull.positions[fit.hull.indices[fit.hull.groups[g].first + k] * 3];
            const auto p = move.apply({a[0], a[1], a[2]});
            for (std::size_t c = 0; c < 3; ++c) far = std::max(far, std::abs(p[c] - b[c]));
        }
    }
    return far;
}

}  // namespace

TEST(ani_angles_and_back) {
    std::array<float, 3> before{};
    for (int i = 0; i < 400; ++i) {
        // a steady turn through a right angle about z, where two of the angles are one, and random ones
        const Quat q = i < 200 ? about({0, 0, 1}, static_cast<float>(i)) : about({std::sin(i * 1.7f), std::cos(i * 0.9f), std::sin(i * 0.3f) + 0.01f}, static_cast<float>(i * 37 % 360));
        const auto v = x4::ani_angles(q, before);
        auto t = x4::ani_track("p", "a", 1);
        t.keys[1].push_back({v, {1, 1, 1}, 0, {}});
        const auto r = x4::ani_pose(t).rot;
        CHECK(std::abs(std::abs(r[0] * q[0] + r[1] * q[1] + r[2] * q[2] + r[3] * q[3]) - 1) < 1e-4f);
        if (i > 0 && i < 200) CHECK(std::abs(v[0] - before[0]) + std::abs(v[1] - before[1]) < 1e-2f && std::abs(v[2] - before[2]) < 0.02f);
        before = v;
    }
}

TEST(ani_between_keys) {
    auto t = x4::ani_track("p", "a", 2);
    x4::AniKey a, b;
    a.interpolation = {1, 2, 5}, b.value = {4, 4, 4}, b.time = 2;
    const std::array<float, 4> level_a = {0.6f, 0, 0, 0}, level_b = {0, 0, 1.4f, 4};
    std::memcpy(a.rest.data() + 32, level_a.data(), 16);
    std::memcpy(b.rest.data() + 32, level_b.data(), 16);
    t.keys[0] = {a, b};
    CHECK(x4::ani_pose(t, 0.5f).pos[0] == 0);
    CHECK(std::abs(x4::ani_pose(t, 0.5f).pos[1] - 1) < 1e-5f);
    CHECK(std::abs(x4::ani_pose(t, 0.5f).pos[2] - 4 * (3 * 0.0625f - 2 * 0.015625f)) < 1e-5f);
    CHECK(std::abs(x4::ani_pose(t, 9).pos[0] - 4) < 1e-5f && x4::ani_pose(t).pos[1] == 0);
}

TEST(ship_moves_by_its_own_animation) {
    const Winged w;
    const auto like = box_template();
    for (const auto forward : {x4::Axis::PlusZ, x4::Axis::MinusX}) {
        x4::ShipImportOptions o;
        o.fit = o.centre = false, o.scale = 2, o.offset = {1, 2, 3}, o.forward = forward;
        // nothing chosen: all of it is the hull, and the animations that move something are named
        const auto plain = x4::fit_ship(w.g, like, o);
        CHECK(plain.own.empty());
        CHECK_EQ(plain.clips.size(), std::size_t(2));
        CHECK_EQ(plain.clips[0].moves.size(), std::size_t(1));
        CHECK_EQ(plain.clips[0].moves[0], std::string("Wing.Left"));
        CHECK(std::abs(plain.clips[0].seconds - 1) < 1e-5f);

        o.clips["fold"] = {x4::MoveWhen::Landing};
        o.clips["wag"] = {x4::MoveWhen::Always};
        const auto fit = x4::fit_ship(w.g, like, o);
        CHECK_EQ(fit.own.size(), std::size_t(2));
        const auto &wing = own_part(fit, "Wing.Left"), &flap = own_part(fit, "flap");
        CHECK_EQ(wing.part, std::string("part_own_wing_left"));
        CHECK_EQ(wing.tracks.size(), std::size_t(4));
        CHECK_EQ(flap.tracks.size(), std::size_t(1));
        CHECK_EQ(flap.tracks[0].animation, std::string("loop"));
        for (auto& p : fit.parts)
            if (p.name == flap.part) CHECK_EQ(p.parent, wing.part);
        for (auto& p : fit.points)
            if (p.name == "con_engine_01") CHECK_EQ(p.on, wing.part);
        // every step of the way: the wing where the same model has it when it stands so in the file
        for (const float s : {0.0f, 0.3f, 0.5f, 0.8f, 1.0f}) {
            auto posed = w.g;
            auto& n = posed.nodes[static_cast<std::size_t>(w.wing)];
            const auto step = static_cast<std::size_t>(std::lround(s * static_cast<float>(wing.way.size() - 1)));
            const auto turned = [&] {  // as the file goes from key to key: evenly on the short way
                const auto& v = w.g.clips[0].channels[0].values;
                const std::size_t k = s < 0.5f ? 0 : 1;
                const float r = (s - 0.5f * static_cast<float>(k)) * 2;
                const Quat a = {v[k * 4], v[k * 4 + 1], v[k * 4 + 2], v[k * 4 + 3]}, b = {v[k * 4 + 4], v[k * 4 + 5], v[k * 4 + 6], v[k * 4 + 7]};
                const float d = std::acos(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
                Quat q;
                for (std::size_t i = 0; i < 4; ++i) q[i] = (a[i] * std::sin((1 - r) * d) + b[i] * std::sin(r * d)) / std::sin(d);
                return q;
            }();
            n.local = trs({1.5f - 0.3f * s, 0.2f + 0.2f * s, -0.5f}, turned, n.scale);
            const auto standing = x4::fit_ship(posed, like, [&] { auto x = o; x.clips.clear(); return x; }());
            CHECK(farthest(fit, wing.part, wing.way[step], standing) < 0.02f);
            CHECK(farthest(fit, flap.part, wing.way[step], standing) < 0.02f);  // (carried along)
        }
        CHECK(farthest(fit, wing.part, wing.way.front(), plain) < 1e-4f);
        // back again the same way, and out of the file as it went in
        const auto read = x4::read_ani(x4::write_ani(wing.tracks));
        for (const float t : {0.0f, 0.25f, 0.6f, 1.0f}) {
            const auto a = x4::ani_pose(read[1], t), b = x4::ani_pose(read[3], 1 - t);
            for (std::size_t k = 0; k < 3; ++k) CHECK(std::abs(a.pos[k] - b.pos[k]) < 1e-3f && std::abs(a.rot[k] - b.rot[k]) < 1e-3f);
        }
        CHECK(x4::ani_pose(read[0]).pos == x4::ani_pose(read[1], 0).pos && x4::ani_pose(read[2]).rot == x4::ani_pose(read[1], 1).rot);
        // the other way round: it flies as the animation ends
        o.clips["fold"].reverse = true;
        const auto back = x4::fit_ship(w.g, like, o);
        CHECK(farthest(fit, wing.part, wing.way.back(), back) < 0.02f);
    }
}

TEST(ship_moves_between_two_poses) {
    const Winged w;
    const auto like = box_template();
    x4::ShipImportOptions o;
    o.fit = o.centre = false;
    o.poses["flap"] = {x4::MoveWhen::Travel, {0, 0, 90}, {0, 1, 0}, 1.5f};
    auto fit = x4::fit_ship(w.g, like, o);
    CHECK_EQ(fit.own.size(), std::size_t(1));
    CHECK_EQ(fit.own[0].tracks[1].animation, std::string("activating"));
    CHECK(std::abs(fit.own[0].seconds - 1.5f) < 1e-5f);
    const auto end = x4::ani_pose(fit.own[0].tracks[2]);
    CHECK(std::abs(end.pos[1] - 1) < 1e-5f && std::abs(end.rot[2] - std::sqrt(0.5f)) < 1e-4f && std::abs(end.rot[3] - std::sqrt(0.5f)) < 1e-4f);
    // its turning point is a point like others, moved by hand
    CHECK(std::any_of(fit.points.begin(), fit.points.end(), [](auto& p) { return p.name == "part:part_own_flap" && p.kind == x4::ShipPointKind::Joint; }));
    o.points["part:part_own_flap"].pos = {5, 6, 7};
    fit = x4::fit_ship(w.g, like, o);
    const auto stays = fit.own[0].way.back().apply({5, 6, 7});  // (the place itself is only shifted)
    const auto up = fit.parts.back().place.rotate({0, 1, 0});
    for (std::size_t k = 0; k < 3; ++k) CHECK(std::abs(stays[k] - (std::array<float, 3>{5, 6, 7}[k] + up[k])) < 1e-3f);
    // always: a whole turn goes on and on, anything else there and back
    o.poses["flap"] = {x4::MoveWhen::Always, {0, 360, 0}, {}, 4};
    fit = x4::fit_ship(w.g, like, o);
    CHECK(std::abs(fit.own[0].seconds - 4) < 1e-5f && fit.own[0].tracks[0].keys[1].size() == 2);
    o.poses["flap"].turn = {30, 0, 0};
    fit = x4::fit_ship(w.g, like, o);
    CHECK(std::abs(fit.own[0].seconds - 8) < 1e-5f);
    CHECK(x4::ani_pose(fit.own[0].tracks[0], 8).rot == x4::ani_pose(fit.own[0].tracks[0], 0).rot);
}

TEST(ship_moves_refuse_what_cannot_be) {
    Winged w;
    const auto like = box_template();
    x4::ShipImportOptions o;
    o.clips["gone"] = {}, o.poses["nothing"] = {};
    CHECK_EQ(x4::fit_ship(w.g, like, o).checks.size(), std::size_t(2));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    o = {};
    o.poses["hull"] = {x4::MoveWhen::Landing, {nan, 1e30f, 0}, {nan, 0, 0}, nan};
    for (auto& t : x4::fit_ship(w.g, like, o).own[0].way)
        for (float v : t.rot) CHECK(std::isfinite(v));
    o = {};
    o.clips["fold"] = {};
    w.g.clips[0].channels[0].times.back() = 100;
    CHECK_THROWS(x4::fit_ship(w.g, like, o));
    // more objects than a ship may move
    Winged many;
    for (int i = 0; i < 70; ++i) add_node(many.g, "blade", 0, 0, {float(i), 0, 0});
    o = {};
    o.poses["blade"] = {};
    CHECK_THROWS(x4::fit_ship(many.g, like, o));
    many.g.nodes.resize(many.g.nodes.size() - 10);
    const auto fit = x4::fit_ship(many.g, like, o);  // (objects of one name: a part each)
    CHECK_EQ(fit.own.size(), std::size_t(60));
    CHECK(fit.own[0].part != fit.own[1].part);
    // parts on each other that a script moves on different occasions
    o = {};
    o.poses["Wing.Left"] = {x4::MoveWhen::Travel}, o.poses["flap"] = {x4::MoveWhen::Boost};
    CHECK(!x4::fit_ship(Winged().g, like, o).checks.empty());
    CHECK_THROWS(x4::parse_move_when("dusk"));
}

TEST(ship_moves_in_the_component) {
    x4::ShipImportOptions o;
    o.clips["fold"] = {x4::MoveWhen::Travel};
    const auto fit = x4::fit_ship(Winged().g, box_template(), o);
    pugi::xml_document doc;
    auto comp = doc.append_child("component");
    comp.append_child("connections");
    x4::build_own_connections(comp, x4::kept_moving_parts(fit), fit.own, {"part_own_wing_left"});
    const auto c = comp.child("connections").child("connection");
    CHECK_EQ(std::string(c.attribute("group").value()), std::string("x4kit_travel"));
    CHECK_EQ(std::string(c.child("animations").child("animation").attribute("name").value()), std::string("deactivated"));  // (the first is the one at rest)
    int end = 0;
    std::size_t i = 0;
    for (auto a : c.child("animations").children("animation")) {
        CHECK_EQ(a.attribute("start").as_int(), end + 1);
        end = a.attribute("end").as_int();
        CHECK(std::abs(static_cast<float>(end - a.attribute("start").as_int()) / 30 - fit.own[0].tracks[i++].duration) < 1e-4f);
    }
    CHECK_EQ(i, std::size_t(4));

    CHECK(x4::movement_script("w", {"w_macro"}, 0, 0).empty());
    const auto script = x4::movement_script("w", {"w_macro", "copy_macro"}, 2, 0);
    x4::parse_xml(std::string_view(script), "script");
    CHECK(script.find("x4kit_travel") != script.npos && script.find("x4kit_boost") == script.npos && script.find("2.10s") != script.npos);
    CHECK(script.find("@player.ship.macro == macro.w_macro or @player.ship.macro == macro.copy_macro") != script.npos);
}

TEST(ship_import_and_its_copies) {
    Yard y;
    const auto& ship = *x4::find_entity_kind("ship");
    auto like = box_template();
    like.component_file = "assets/units/size_s/ship_test_s_box.xml", like.folder = "assets/units/size_s";
    x4::ShipImportOptions o;
    o.id = "kes", o.like = like.ware, o.name = "Kes";
    auto model = box_scene();
    model.materials[0].base_color = {1, 0, 0, 1};
    y.import(model, like, o);
    y.save(y.store().duplicate(ship, "ship_own_s_kes", "ship_copy", "Copy", 44));
    // the copy has a component of its own on the import's meshes, as after a change of its places
    {
        const auto store = y.store();
        const auto at = store.index().macros.resolve("ship_copy_macro")->path;
        x4::EditedFiles files;
        auto copy = [&](const std::string& from, const std::string& to) -> pugi::xml_document& {
            files[to] = std::make_unique<pugi::xml_document>();
            files[to]->reset(*store.document(from));
            return *files[to];
        };
        const std::string own = "extensions/my_mod/assets/units/size_s/ship_copy.xml";
        copy(at, at).select_node("//component/@ref").attribute().set_value("ship_copy");
        copy("extensions/my_mod/assets/units/size_s/ship_own_s_kes.xml", own).select_node("//component/@name").attribute().set_value("ship_copy");
        auto entry = copy("index/components.xml", "index/components.xml").document_element().append_child("entry");
        entry.append_attribute("name") = "ship_copy", entry.append_attribute("value") = "extensions\\my_mod\\assets\\units\\size_s\\ship_copy";
        y.save(files);
    }
    auto refused = [&](auto&& f, const char* says) {
        try {
            f();
        } catch (const x4::Error& e) {
            return std::string(e.what()).find(says) != std::string::npos;
        }
        return false;
    };
    CHECK(refused([&] { x4::remove_ship(y.store(), *y.base, y.root / "mod", "kes"); }, "ship_copy_macro"));

    // another model: the copy's part wears what that one brings
    model.materials[0].name = "other";
    model.meshes[0].primitives[0].positions[1] = -2;
    y.import(model, like, o);
    const auto now = y.component("ship_own_s_kes"), copied = y.component("ship_copy");
    for (auto q : {"//part/lods//material/@ref", "//part/size/max/@y", "//part/size_raw/center/@y"}) {
        CHECK(!!now->select_node(q));
        CHECK_EQ(std::string(copied->select_node(q).attribute().value()), std::string(now->select_node(q).attribute().value()));
    }
    CHECK_EQ(std::string(copied->select_node("//part/lods//material/@ref").attribute().value()), std::string("ship_own_s_kes.other"));

    // another template under the same id, and the name of what is there without an import
    auto another = like;
    another.ware = "ship_test_s_other";
    CHECK(refused([&] { y.import(model, another, o); }, "ship_test_s_box"));
    y.save(y.store().duplicate(ship, "ship_own_s_kes", "ship_own_s_zz", "ZZ", 44));
    o.id = "zz";
    CHECK(refused([&] { y.import(model, like, o); }, "ship_own_s_zz"));

    y.save(y.store().remove(ship, "ship_own_s_zz"));
    y.save(y.store().remove(ship, "ship_copy"));
    x4::remove_ship(y.store(), *y.base, y.root / "mod", "kes");
}

// places for equipment changed on the page of an imported ship: another import keeps them, unless it moves them itself
TEST(ship_imported_again_keeps_its_places) {
    Yard y;
    const auto& ship = *x4::find_entity_kind("ship");
    auto like = box_template();
    like.component_file = "assets/units/size_s/ship_test_s_box.xml", like.folder = "assets/units/size_s";
    x4::ShipImportOptions o;
    o.id = "kes", o.like = like.ware, o.name = "Kes";
    y.import(box_scene(), like, o);
    const auto notes = [&] { return x4::project_ships(y.root / "mod").at(0); };
    CHECK(notes().options.points.empty() && notes().places.contains("con_engine_01"));

    auto places = [&] { return y.store().read(ship, "ship_own_s_kes", 44)->values.at("mounts"); };
    auto change = [&](auto&& f) {
        x4::EntityChange c;
        c.key = "mounts", c.value = places();
        f(c.value.rows);
        y.save(y.store().edit(ship, "ship_own_s_kes", {c}, 44));
    };
    CHECK(!places().rows.empty());
    change([&](auto& rows) {
        rows[0]["z"].text = "-7";
        auto gun = rows[0];
        gun["name"].text = "con_x4kit_weapon_01", gun["tags"].text = "weapon small standard", gun["x"].text = "1.5", gun["z"].text = "3";
        rows.push_back(gun);
    });
    const auto at = [&](const char* name) {
        const auto c = y.component("ship_own_s_kes");
        return c->select_node((std::string("//connection[@name='") + name + "']/offset/position/@z").c_str()).attribute().as_float();
    };
    CHECK_EQ(at("con_engine_01"), -7.0f);
    CHECK_EQ(notes().options.points.size(), 1u);  // (the import's page shows it where it is now)
    CHECK_EQ(notes().options.points.at("con_engine_01").pos[2], -7.0f);

    auto longer = box_scene();
    longer.meshes[0].primitives[0].positions[1] = -2;
    y.import(longer, like, notes().options);
    CHECK_EQ(at("con_engine_01"), -7.0f);
    CHECK_EQ(at("con_x4kit_weapon_01"), 3.0f);
    y.import(longer, like, notes().options);  // (and once more, with nothing changed between)
    CHECK_EQ(at("con_engine_01"), -7.0f);
    CHECK_EQ(at("con_x4kit_weapon_01"), 3.0f);
    CHECK_EQ(places().rows.size(), 2u);

    // the import has the last word on what is moved there
    auto options = notes().options;
    options.points.at("con_engine_01").pos[2] = -8;
    y.import(longer, like, options);
    CHECK_EQ(at("con_engine_01"), -8.0f);
    options.points.erase("con_engine_01");
    y.import(longer, like, options);
    CHECK(at("con_engine_01") < -8.5f && notes().options.points.empty());

    // taken away stays away
    change([&](auto& rows) { std::erase_if(rows, [](auto& r) { return r.at("name").text == "con_x4kit_weapon_01"; }); });
    y.import(longer, like, notes().options);
    CHECK_EQ(places().rows.size(), 1u);

    // all of it undone at once, for this import alone
    change([&](auto& rows) {
        auto gun = rows[0];
        gun["name"].text = "con_x4kit_weapon_01", gun["tags"].text = "weapon small standard";
        rows.push_back(gun);
    });
    options = notes().options, options.reset_places = true;
    y.import(longer, like, options);
    CHECK_EQ(places().rows.size(), 1u);
    CHECK(!notes().options.reset_places);
}

TEST(movement_script_names_the_copies) {
    Yard y;
    const std::string path = "extensions/my_mod/md/x4kit_ship_own_s_kes.xml";
    y.put("mod/md/x4kit_ship_own_s_kes.xml", x4::movement_script("ship_own_s_kes", {"ship_own_s_kes_macro"}, 2, 1));
    y.reload();
    auto named = [&](const x4::EditedFiles& files) {
        std::string out;
        for (auto& v : files.at(path)->select_nodes("//check_value[contains(@value, 'ship.macro')]/@value")) out += std::string(v.attribute().value()) + "|";
        return out;
    };
    x4::EditedFiles files;
    x4::join_movement(files, y.store(), "ship_test_s_box_macro", "copy_macro");
    CHECK(files.empty());
    x4::join_movement(files, y.store(), "ship_own_s_kes_macro", "copy_macro");
    const std::string both = "@player.ship.macro == macro.ship_own_s_kes_macro or @player.ship.macro == macro.copy_macro|";
    CHECK_EQ(named(files), both + both);
    x4::join_movement(files, y.store(), "", "copy_macro");
    CHECK_EQ(named(files), std::string("@player.ship.macro == macro.ship_own_s_kes_macro|@player.ship.macro == macro.ship_own_s_kes_macro|"));
}

TEST(pad_imported_again_keeps_its_ways) {
    Yard y;
    x4::ShipImportOptions o;
    o.id = "gap", o.name = "Gap", o.invisible = true;
    auto import = [&](const char* like) {
        o.like = like;
        y.import({}, x4::read_ship_template(*y.game, x4::AssetIndex::load(*y.game), like, x4::OwnKind::Pad), o);
    };
    auto copies = [&] {
        std::size_t n = 0;
        for (auto& f : std::filesystem::recursive_directory_iterator(y.root / "mod")) n += f.path().filename().string().find("_x4kit_") != std::string::npos;
        return n;
    };
    const std::string pad = "pad_own_s_gap_macro";
    import("area_macro");
    x4::EntityStore::PadPoints ways;
    ways.line = "0 60 100";
    y.save(y.store().edit_pad(pad, ways));
    CHECK_EQ(copies(), std::size_t(2));  // of the bay: component and macro
    import("area_macro");
    CHECK_EQ(y.store().pad_points(pad).line, std::string("0 60 100"));
    CHECK(y.store().pad_points(pad).leave.empty());
    CHECK_EQ(copies(), std::size_t(2));
    // for larger ships: the copy is of that size, too
    o.size = "m";
    import("large_macro");
    CHECK_EQ(y.store().pad_points(pad).line, std::string("0 60 100"));
    CHECK_EQ(x4::load_pad(*y.game, x4::AssetIndex::load(*y.game), pad).bays.at(0).size, std::string("dock_m"));
    const auto bay = y.store().document("extensions/my_mod/assets/structures/dock/macros/pad_own_s_gap_bay_x4kit_pad_own_s_gap_macro.xml");
    CHECK_EQ(std::string(bay->select_node("//docksize/@tags").attribute().value()), std::string("dock_m"));
    x4::remove_ship(y.store(), *y.base, y.root / "mod", "gap", x4::OwnKind::Pad);
    CHECK_EQ(copies(), std::size_t(0));
    y.reload();
    CHECK(!y.game->find("index/macros.xml")->patches.size());
}
