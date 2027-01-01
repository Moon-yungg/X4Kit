// model readers on synthetic data: inflate, XMF (written by write_xmf, read back), XAC (hand-built chunks), OBJ
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "x4/ani.h"
#include "x4/ship_motion.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/index.h"
#include "x4/inflate.h"
#include "x4/material.h"
#include "x4/mesh.h"
#include "x4/model.h"
#include "x4/xac.h"
#include "x4/xmf.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

void put_f(Bytes& b, float v) {
    std::uint32_t u;
    std::memcpy(&u, &v, 4);
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(u >> (8 * i)));
}
void put_u(Bytes& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put_s(Bytes& b, const std::string& s) {
    put_u(b, static_cast<std::uint32_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
}

// every prefix of a valid file must fail with x4::Error, never crash or read past the end
template <typename F>
void every_prefix_throws(const Bytes& file, F&& read) {
    std::size_t bad = 0;
    for (std::size_t n = 0; n < file.size(); ++n) {
        Bytes cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(n));
        try {
            read(cut);
            ++bad;  // a shorter file that still reads is wrong for these layouts
        } catch (const x4::Error&) {
        }
    }
    CHECK_EQ(bad, std::size_t(0));
}

// a quad (two triangles) with position, D3DCOLOR normal, UV; 16-bit indices zlib-compressed; two materials
x4::XmfFile quad_xmf() {
    x4::XmfFile f;
    f.vertex_count = 4;
    f.index_count = 6;
    f.primitive = 4;
    x4::XmfBuffer vb;
    vb.format = x4::kXmfDeclared;
    vb.item_count = 4;
    vb.item_size = 24;
    vb.compressed = true;
    vb.elements = {{x4::kFloat3, x4::kPosition, 0, 0}, {x4::kD3dColor, x4::kNormal, 0, 12}, {x4::kFloat2, x4::kTexcoord, 0, 16}};
    const float pos[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 0, 2}, {0, 0, 2}};
    for (int v = 0; v < 4; ++v) {
        for (float c : pos[v]) put_f(vb.data, c);
        // normal (0, -1, 0) as the game stores it: bytes B G R A = z y x w, each byte/127.5 - 1
        vb.data.insert(vb.data.end(), {0x7f, 0x00, 0x7f, 0xff});
        put_f(vb.data, pos[v][0]);
        put_f(vb.data, pos[v][2] / 2);
    }
    x4::XmfBuffer ib;
    ib.type = x4::kXmfIndex16;
    ib.format = x4::kXmfIndex16;
    ib.item_count = 6;
    ib.item_size = 2;
    ib.compressed = true;
    for (std::uint8_t i : std::to_array<std::uint8_t>({0, 1, 2, 0, 2, 3})) ib.data.insert(ib.data.end(), {i, std::uint8_t(0)});
    f.buffers = {vb, ib};
    f.materials = {{0, 3, "lib.first"}, {3, 3, "lib.second"}};
    return f;
}

}  // namespace

TEST(inflate_fixed_and_stored) {
    const Bytes z = {0x78, 0xda, 0x4b, 0x4c, 0x4a, 0x4e, 0xc4, 0x86, 0x14, 0x32, 0x52, 0x73, 0x72,
                     0xf2, 0x91, 0x49, 0x00, 0x54, 0xbe, 0x0f, 0xcd};  // zlib.compress(..., 9): fixed Huffman
    std::string want = "abcabcabcabcabcabcabcabc hello hello hello";
    auto out = x4::zlib_inflate(z, want.size());
    CHECK_EQ(std::string(out.begin(), out.end()), want);
    CHECK_THROWS(x4::zlib_inflate(z, want.size() - 1));  // more data than declared
    CHECK_THROWS(x4::zlib_inflate(z, want.size() + 1));  // less
    Bytes bad = z;
    bad.back() ^= 1;
    CHECK_THROWS(x4::zlib_inflate(bad, want.size()));  // checksum
    every_prefix_throws(z, [&](const Bytes& b) { x4::zlib_inflate(b, want.size()); });

    Bytes big(70000);
    for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<std::uint8_t>(i * 7);
    CHECK(x4::zlib_inflate(x4::zlib_store(big), big.size()) == big);  // two stored blocks
    CHECK(x4::zlib_inflate(x4::zlib_store({}), 0).empty());
}

TEST(xmf_roundtrip_and_mesh) {
    auto file = x4::write_xmf(quad_xmf());
    auto f = x4::read_xmf(file);
    CHECK_EQ(f.version, 3);
    CHECK_EQ(f.buffers.size(), std::size_t(2));
    CHECK(f.buffers[0].compressed);
    CHECK_EQ(f.buffers[0].elements.size(), std::size_t(3));
    CHECK_EQ(f.buffers[0].elements[2].offset, std::uint32_t(16));
    CHECK(f.buffers[1].is_index());
    CHECK_EQ(f.materials.size(), std::size_t(2));
    CHECK_EQ(f.materials[1].name, std::string("lib.second"));
    CHECK(f.notes.empty());
    auto m = x4::xmf_mesh(f);
    CHECK_EQ(m.vertex_count(), std::size_t(4));
    CHECK_EQ(m.indices.size(), std::size_t(6));
    CHECK(near(m.positions[6], 1) && near(m.positions[8], 2));
    CHECK(near(m.normals[0], 0, 0.01f) && near(m.normals[1], -1, 0.01f) && near(m.normals[2], 0, 0.01f));
    CHECK(near(m.uvs[4], 1) && near(m.uvs[5], 1));
    CHECK_EQ(m.groups.size(), std::size_t(2));
    CHECK_EQ(m.groups[1].first, std::uint32_t(3));
    auto b = x4::bounds(m);
    CHECK(near(b.max[2], 2) && near(b.min[0], 0));

    auto head = x4::read_xmf(file, false);  // descriptors only
    CHECK(head.buffers[0].data.empty());
    CHECK_THROWS(x4::xmf_mesh(head));
}

TEST(xmf_single_value_buffer_and_32bit_indices) {
    // collision files: a position buffer without elements (format = FLOAT3) and 32-bit indices, no materials
    x4::XmfFile f;
    f.primitive = 4;
    x4::XmfBuffer vb;
    vb.format = x4::kFloat3;
    vb.item_count = 3;
    vb.item_size = 12;
    for (float c : {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f}) put_f(vb.data, c);
    x4::XmfBuffer ib;
    ib.type = ib.format = x4::kXmfIndex32;
    ib.item_count = 3;
    ib.item_size = 4;
    for (std::uint32_t i : {0u, 2u, 1u}) put_u(ib.data, i);
    f.buffers = {vb, ib};
    auto r = x4::read_xmf(x4::write_xmf(f));
    CHECK_EQ(r.buffers[0].layout().size(), std::size_t(1));
    CHECK_EQ(int(r.buffers[0].layout()[0].usage), int(x4::kPosition));
    auto m = x4::xmf_mesh(r);
    CHECK_EQ(m.indices[1], std::uint32_t(2));
    CHECK(m.normals.empty() && m.uvs.empty() && m.groups.empty());
}

TEST(xmf_hostile_input) {
    auto file = x4::write_xmf(quad_xmf());
    every_prefix_throws(file, [](const Bytes& b) { x4::read_xmf(b); });

    auto patched = [&](std::size_t at, std::uint32_t v) {
        Bytes b = file;
        for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
        return b;
    };
    const std::size_t d0 = 0x40;                              // first descriptor
    CHECK_THROWS(x4::read_xmf(patched(d0 + 0x1c, 0x7fffffff)));  // item count: far more than the stream can hold
    CHECK_THROWS(x4::read_xmf(patched(d0 + 0x08, 0x10000)));     // data offset past the end
    CHECK_THROWS(x4::read_xmf(patched(d0 + 0x38, 17)));          // element count
    CHECK_THROWS(x4::read_xmf(patched(d0 + 0x3c, 99)));          // unknown element type
    CHECK_THROWS(x4::read_xmf(patched(d0 + 0x20, 8)));           // items smaller than their elements
    CHECK_THROWS(x4::read_xmf(patched(d0 + 0x0c, 2)));           // compression flag
    Bytes magic = file;
    magic[0] = 'Y';
    CHECK_THROWS(x4::read_xmf(magic));
    Bytes be = file;
    be[5] = 1;
    CHECK_THROWS(x4::read_xmf(be));
    Bytes trailing = file;
    trailing.push_back(0);
    CHECK_EQ(x4::read_xmf(trailing).notes.size(), std::size_t(1));

    auto f = quad_xmf();  // an index past the vertices
    f.buffers[1].data[0] = 9;
    CHECK_THROWS(x4::xmf_mesh(x4::read_xmf(x4::write_xmf(f))));
    f = quad_xmf();  // a material range past the indices is clamped, not trusted
    f.materials[1].count = 1000;
    CHECK_EQ(x4::xmf_mesh(x4::read_xmf(x4::write_xmf(f))).groups[1].count, std::uint32_t(3));
    f = quad_xmf();  // a triangle no material covers lands in an unnamed group
    f.materials.pop_back();
    auto g = x4::xmf_mesh(x4::read_xmf(x4::write_xmf(f))).groups;
    CHECK_EQ(g.size(), std::size_t(2));
    CHECK_EQ(g[1].material, std::string());
    CHECK_EQ(g[1].first, std::uint32_t(3));
    CHECK_EQ(g[1].count, std::uint32_t(3));
}

TEST(inflate_refuses_impossible_sizes) {
    const auto z = x4::zlib_store(Bytes(100, 7));
    CHECK_THROWS(x4::zlib_inflate(z, std::size_t(1) << 40));  // refused before allocating a terabyte
    CHECK_THROWS(x4::raw_inflate({}, 0));                     // no stream at all
    std::size_t used = 0;
    Bytes raw(z.begin() + 2, z.end());  // raw deflate followed by the 4 checksum bytes: not consumed
    CHECK_EQ(x4::raw_inflate(raw, 100, &used).size(), std::size_t(100));
    CHECK_EQ(used, raw.size() - 4);
}

TEST(transform_and_obj) {
    x4::Transform t;
    t.pos = {10, 0, 0};
    t.rot = {0, std::sqrt(0.5f), 0, std::sqrt(0.5f)};  // 90 degrees about +y: +z turns to +x
    auto p = t.apply({0, 0, 1});
    CHECK(near(p[0], 11) && near(p[1], 0) && near(p[2], 0));
    auto tt = t * t;  // 180 degrees; the child's offset (10,0,0) turned by the parent to (0,0,-10), then moved
    auto q = tt.apply({0, 0, 1});
    CHECK(near(q[0], 10) && near(q[1], 0) && near(q[2], -11));

    auto m = x4::xmf_mesh(x4::read_xmf(x4::write_xmf(quad_xmf())));
    x4::ObjWriter w;
    w.add(m, "quad part");
    CHECK_EQ(w.vertices(), std::size_t(4));
    CHECK_EQ(w.triangles(), std::size_t(2));
    CHECK(near(w.bounds().min[2], -2));  // game z negated
    auto obj = w.obj("x.mtl");
    CHECK(obj.find("mtllib x.mtl\n") != std::string::npos);
    CHECK(obj.find("o quad_part\n") != std::string::npos);
    CHECK(obj.find("v 1 0 -2\n") != std::string::npos);
    CHECK(obj.find("vt 1 0\n") != std::string::npos);    // v flipped: game v 1 -> 0
    CHECK(obj.find("f 1/1/1 2/2/2 3/3/3\n") != std::string::npos);
    CHECK(obj.find("usemtl lib.second\n") != std::string::npos);
    CHECK(w.mtl().find("newmtl lib.first\n") != std::string::npos);
    x4::ObjWriter rh;
    rh.add(m, "q", {}, false);  // already right-handed: unmirrored
    CHECK(near(rh.bounds().max[2], 2));
}

namespace {

void chunk(Bytes& out, std::int32_t type, std::int32_t version, const Bytes& body, std::uint32_t declared = ~0u) {
    put_u(out, static_cast<std::uint32_t>(type));
    put_u(out, declared == ~0u ? static_cast<std::uint32_t>(body.size()) : declared);
    put_u(out, static_cast<std::uint32_t>(version));
    out.insert(out.end(), body.begin(), body.end());
}

// one node, one material with a texture layer, one mesh (triangle) with position/normal/uv/influence layers, a skin
Bytes tiny_xac(std::uint32_t last_index = 2) {
    Bytes f = {'X', 'A', 'C', ' ', 1, 0, 0, 1};
    Bytes meta(16, 0);
    for (auto s : {"exporter", "body.max", "today", "body"}) put_s(meta, s);
    chunk(f, 7, 2, meta);
    Bytes nodes;
    put_u(nodes, 1);
    put_u(nodes, 1);
    for (float v : {0.f, 0.f, 0.f, 1.f}) put_f(nodes, v);
    nodes.insert(nodes.end(), 16, 0);
    for (float v : {1.f, 2.f, 3.f, 1.f, 1.f, 1.f}) put_f(nodes, v);
    nodes.insert(nodes.end(), 20, 0);
    put_u(nodes, 0xffffffffu);  // parent -1
    put_u(nodes, 0);
    nodes.insert(nodes.end(), 72, 0);
    put_s(nodes, "root");
    chunk(f, 11, 1, nodes);
    Bytes totals;
    put_u(totals, 1);
    put_u(totals, 1);
    put_u(totals, 0);
    chunk(f, 13, 1, totals);
    Bytes mat(80, 0);
    mat.insert(mat.end(), {0, 0, 0, 1});  // one layer
    put_s(mat, "skin_mat");
    std::uint32_t declared = static_cast<std::uint32_t>(mat.size());  // the layers follow outside the length
    mat.insert(mat.end(), 26, 0);
    mat.insert(mat.end(), {2, 0});
    put_s(mat, "body_diff");
    chunk(f, 3, 2, mat, declared);
    Bytes mesh;
    for (std::uint32_t v : {0u, 1u, 3u, 3u, 1u, 4u}) put_u(mesh, v);  // node, ranges, verts, indices, subs, layers
    mesh.insert(mesh.end(), {0, 0, 0, 0});
    auto layer = [&](std::uint32_t type, std::uint32_t size, std::initializer_list<float> vals) {
        put_u(mesh, type);
        put_u(mesh, size);
        put_u(mesh, 0);
        for (float v : vals) put_f(mesh, v);
    };
    layer(x4::kXacPosition, 12, {0, 0, 0, 1, 0, 0, 0, 1, 0});
    layer(x4::kXacNormal, 12, {0, 0, 1, 0, 0, 1, 0, 0, 1});
    layer(x4::kXacUv, 8, {0, 0, 1, 0, 0, 1});
    put_u(mesh, x4::kXacInfluenceRange);
    put_u(mesh, 4);
    put_u(mesh, 0);
    for (int i = 0; i < 3; ++i) put_u(mesh, 0);
    for (std::uint32_t v : {3u, 3u, 0u, 1u, 0u, 1u, last_index, 0u}) put_u(mesh, v);  // submesh + indices + bone list
    chunk(f, 1, 1, mesh);
    Bytes skin;
    put_u(skin, 0);
    put_u(skin, 1);
    put_u(skin, 1);
    skin.insert(skin.end(), {0, 0, 0, 0});
    put_f(skin, 1.0f);
    put_u(skin, 0);
    put_u(skin, 0);  // range: first 0, count 1
    put_u(skin, 1);
    chunk(f, 2, 3, skin);
    return f;
}

}  // namespace

TEST(xac_read_and_mesh) {
    auto file = tiny_xac();
    auto a = x4::read_xac(file);
    CHECK_EQ(a.actor_name, std::string("body"));
    CHECK_EQ(a.nodes.size(), std::size_t(1));
    CHECK_EQ(a.nodes[0].name, std::string("root"));
    CHECK_EQ(a.nodes[0].parent, -1);
    CHECK(near(a.nodes[0].position[2], 3));
    CHECK_EQ(a.materials.size(), std::size_t(1));
    CHECK_EQ(a.materials[0].layers.size(), std::size_t(1));
    CHECK_EQ(a.materials[0].layers[0].texture, std::string("body_diff"));
    CHECK_EQ(a.meshes.size(), std::size_t(1));
    CHECK_EQ(a.skins.size(), std::size_t(1));
    CHECK_EQ(a.skins[0].ranges, std::uint32_t(1));
    CHECK(a.notes.empty());
    auto m = x4::xac_mesh(a, a.meshes[0]);
    CHECK_EQ(m.vertex_count(), std::size_t(3));
    CHECK_EQ(m.indices.size(), std::size_t(3));
    CHECK_EQ(m.groups[0].material, std::string("skin_mat"));
    CHECK(near(m.normals[2], 1) && near(m.uvs[2], 1));
    every_prefix_throws(file, [](const Bytes& b) {
        auto r = x4::read_xac(b);
        // a cut exactly between chunks reads, but then lacks the mesh or skin
        if (r.meshes.empty() || r.skins.empty()) throw x4::Error("incomplete");
    });
}

TEST(xac_hostile_input) {
    auto file = tiny_xac();
    Bytes b = file;
    const std::size_t nodes_at = 8 + 12 + 57 + 12;  // node count: after the header and the 57-byte metadata chunk
    CHECK_EQ(int(b[nodes_at]), 1);
    b[nodes_at + 3] = 0x40;  // a billion nodes
    CHECK_THROWS(x4::read_xac(b));
    CHECK_THROWS(x4::read_xac(tiny_xac(3)));  // submesh index past its 3 vertices
    b = file;
    b[4] = 2;  // version
    CHECK_THROWS(x4::read_xac(b));
    b = file;
    b[6] = 1;  // big endian
    CHECK_THROWS(x4::read_xac(b));
}

namespace {

// a game folder with a ship (hull, three slots in two groups), an engine whose joint sits 5 m in front of its origin
// and turned by 90 degrees, a turret, and a dock that contains itself
struct ShipGame {
    std::filesystem::path root;
    std::unique_ptr<x4::GameFs> fs;
    std::vector<x4::CatalogInput> in;

    void file(const std::string& path, const std::string& bytes) {
        auto src = root / "src" / std::to_string(in.size());
        std::ofstream(src, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        in.push_back({path, src});
    }
    void component(const std::string& name, const std::string& connections) {
        file("a/" + name + ".xml", "<components><component name='" + name + "'><source geometry='a\\" + name +
                                       "_data'/><connections>" + connections + "</connections></component></components>");
        auto q = x4::write_xmf(quad_xmf());
        file("a/" + name + "_data/main-lod0.xmf", std::string(q.begin(), q.end()));
    }
    void macro(const std::string& name, const std::string& properties, const std::string& connections) {
        file("a/" + name + "_macro.xml", "<macros><macro name='" + name + "_macro' class='" + (name == "ship" ? "ship_s" : name) + "'><component ref='" + name +
                                             "'/><properties>" + properties + "</properties><connections>" + connections +
                                             "</connections></macro></macros>");
    }

    ShipGame(const std::string& own_loadout, const std::string& library,
             const std::vector<std::pair<std::string, std::string>>& more = {}) {
        root = std::filesystem::temp_directory_path() / ("x4kit-ship-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "src");
        std::ofstream(root / "version.dat") << "800";
        const std::string part = "<parts><part name='main'><lods><lod index='0'/></lods></part></parts>";
        component("ship", "<connection name='Hull' tags='part'><offset><position x='1'/></offset>" + part + "</connection>"
                          "<connection name='con_engine' tags='engine small standard' parent='main'>"
                          "<offset><position z='-10'/></offset></connection>"
                          "<connection name='con_t1' group='g_top ' tags='turret small standard'/>"
                          "<connection name='con_t2' group='g_top' tags='turret small standard'/>"
                          "<connection name='con_big' group='g_top' tags='turret large standard'/>"
                          "<connection name='con_dock' tags='dock'/><connection name='con_named' tags='engine'/>");
        const std::string turn = "<quaternion qx='0' qy='0.70710678' qz='0' qw='0.70710678'/>";
        component("engine", "<connection name='c' tags='part'>" + part + "</connection><connection name='joint' "
                            "tags='component engine small'><offset><position z='5'/>" + turn + "</offset></connection>");
        component("turret", "<connection name='c' tags='part'>" + part + "</connection>"
                            "<connection name='joint' tags='turret small component'/>");
        component("dock", "<connection name='c' tags='part collisiononly '>" + part + "</connection><connection name='b' tags='geometryinvisible part '>" + part + "</connection><connection name='in' tags='dock'/>"
                          "<connection name='ship' tags='component'/>");
        macro("ship", own_loadout, "<connection ref='con_dock'><macro ref='dock_macro' connection='ship'/></connection>"
                                   "<connection ref='con_named'><macro ref='engine_macro' connection='c'/></connection>"
                                   "<connection ref='con_gone'><macro ref='turret_macro' connection='joint'/></connection>");
        macro("engine", "", "");
        macro("turret", "", "");
        macro("dock", "", "<connection ref='in'><macro ref='dock_macro' connection='ship'/></connection>");
        std::string macros = "<index>", components = "<index>";
        for (std::string n : {"ship", "engine", "turret", "dock"}) {
            macros += "<entry name='" + n + "_macro' value='a\\" + n + "_macro'/>";
            components += "<entry name='" + n + "' value='a\\" + n + "'/>";
        }
        components += "<entry name='fold' value='a\\fold'/>";  // (its file comes with `more`)
        file("index/macros.xml", macros + "</index>");
        file("index/components.xml", components + "</index>");
        file("libraries/loadouts.xml", "<loadouts>" + library + "</loadouts>");
        for (auto& [path, text] : more) file(path, text);
        x4::write_catalog(root / "01.cat", in);
        x4::GameFsOptions o;
        o.game = root;
        fs = x4::GameFs::open(o);
    }
    ~ShipGame() {
        fs.reset();
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    const x4::ModelAttachment* at(const x4::Model& m, const std::string& slot) {
        for (auto& a : m.attachments)
            if (a.slot == slot) return &a;
        return nullptr;
    }
};

const std::string kEngine = "<macros><engine macro='engine_macro' path='../con_engine'/></macros>";

}  // namespace

TEST(model_connected_macros_and_loadout) {
    ShipGame g("<loadouts><loadout id='default'>" + kEngine +
                   "<groups><turrets macro='turret_macro' path='..' group='g_top'/></groups></loadout></loadouts>",
               "<loadout id='other' macro='ship_macro'><groups><turrets macro='turret_macro' path='..' group='g_top' "
               "exact='1'/></groups></loadout>");
    auto ix = x4::AssetIndex::load(*g.fs);
    // by default the component alone
    auto bare = x4::load_model(*g.fs, ix, "ship_macro");
    CHECK_EQ(bare.parts.size(), std::size_t(1));
    CHECK(bare.attachments.empty() && bare.loadout.empty());

    x4::ModelOptions o;
    o.connected = true;
    auto m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK_EQ(m.loadout, std::string("default (macro)"));
    CHECK_EQ(m.parts.size(), m.meshes.size());
    auto* e = g.at(m, "con_engine");
    CHECK(e && e->equipment && e->parts == 1 && e->error.empty());
    // the slot is at (1, 0, -10); the engine's joint, 5 m ahead of its origin, lands there, turned back by 90 degrees
    auto joint = e->world.apply({0, 0, 5});
    CHECK(near(joint[0], 1) && near(joint[1], 0) && near(joint[2], -10));
    auto dir = e->world.rotate({1, 0, 0});  // the joint's own z axis is the engine's +x: it must face the slot's +z
    CHECK(near(dir[0], 0) && near(dir[2], 1));
    // a macro naming another connection of the child still joins by the one tagged "component"
    CHECK(g.at(m, "con_named") && near(g.at(m, "con_named")->world.apply({0, 0, 5})[2], 0));
    // no count: one of the group's slots whose tags fit, as in the game
    CHECK(g.at(m, "con_t1") && !g.at(m, "con_t2") && !g.at(m, "con_big"));
    // a macro connection the component lacks is reported, a dock inside itself ends
    CHECK(g.at(m, "con_gone") && !g.at(m, "con_gone")->error.empty());
    CHECK(g.at(m, "con_dock/in") && g.at(m, "con_dock/in")->parts == 2);
    CHECK(m.attachments.size() < 20);
    x4::ObjWriter w;
    x4::add_model(w, m);
    CHECK(w.obj().find("o con_engine.main\n") != std::string::npos);

    o.loadout = "other";  // by id from the library, with a count
    m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK(g.at(m, "con_t1") && !g.at(m, "con_t2") && !g.at(m, "con_engine"));
    o.loadout = "none";
    m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK(!g.at(m, "con_t1") && g.at(m, "con_dock"));
    o.loadout = "missing";
    CHECK_THROWS(x4::load_model(*g.fs, ix, "ship_macro", o));
}

// a folding turret: as it fires by the key of "turret_active", at rest as its component has it
TEST(model_turrets_folded_or_ready) {
    auto track = x4::ani_track("gun", "turret_active", 0);
    x4::AniKey up;
    up.value = {0, 3, 0};
    track.keys[0] = {up};
    const auto ani = x4::write_ani({track});
    ShipGame g("", "", {{"a/fold.xml", "<components><component name='fold' class='turret'><source geometry='a\\turret_data'/><connections><connection name='c' tags='part animation'>"
                                       "<animations><animation name='turret_inactive'/><animation name='turret_active'/></animations>"
                                       "<parts><part name='gun'><lods><lod index='0'/></lods></part></parts></connection></connections></component></components>"},
                        {"a/turret_data.ani", std::string(ani.begin(), ani.end())}});
    const auto ix = x4::AssetIndex::load(*g.fs);
    x4::ModelOptions o;
    auto m = x4::load_model(*g.fs, ix, "fold", o);
    CHECK(m.parts.size() == 1 && near(m.parts[0].world.pos[1], 3));
    o.folded = true;
    m = x4::load_model(*g.fs, ix, "fold", o);
    CHECK(m.parts.size() == 1 && near(m.parts[0].world.pos[1], 0));
}

TEST(model_library_loadout_when_the_macro_has_none) {
    ShipGame g("", "<loadout id='lib' macro='SHIP_macro'>" + kEngine + "</loadout>");
    auto ix = x4::AssetIndex::load(*g.fs);
    x4::ModelOptions o;
    o.connected = true;
    auto m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK_EQ(m.loadout, std::string("lib (libraries/loadouts.xml)"));
    CHECK(g.at(m, "con_engine") != nullptr);
}

TEST(equipment_fit_rule) {
    using x4::equipment_fits;
    CHECK(equipment_fits("engine small platformcollision standard ", "component engine small standard"));
    CHECK(equipment_fits("engine small standard", "engine standard component"));       // a drone's engine names no size
    CHECK(!equipment_fits("engine small standard", "engine medium standard component"));
    CHECK(!equipment_fits("engine standard", "engine small standard component"));
    CHECK(!equipment_fits("large weapon arg_destroyer_01", "large weapon par_destroyer_01 component"));  // a ship's own gun
    CHECK(!equipment_fits("medium turret combat standard", "medium turret combat advanced component"));
    CHECK(!equipment_fits("medium turret combat standard", "medium turret missile standard component"));
    CHECK(!equipment_fits("", "engine component"));
    CHECK(!equipment_fits("engine", "component") && !equipment_fits("engine", ""));  // asks for nothing: no equipment
}

TEST(equipment_slots_and_choices) {
    ShipGame g("<loadouts><loadout id='default'>" + kEngine + "</loadout></loadouts>", "");
    auto ix = x4::AssetIndex::load(*g.fs);
    auto s = x4::equipment_slots(*g.fs, ix, "SHIP_macro");
    CHECK_EQ(s.loadout, std::string("default (macro)"));
    CHECK_EQ(s.slots.size(), std::size_t(5));  // not the hull, not the dock
    CHECK_EQ(s.slots[0].name, std::string("con_engine"));
    CHECK_EQ(s.slots[0].kind + " " + s.slots[0].size, std::string("engine small"));
    CHECK_EQ(s.slots[0].macro, std::string("engine_macro"));
    CHECK(s.slots[1].kind == "turret" && s.slots[1].group == "g_top" && s.slots[1].macro.empty());
    CHECK_EQ(s.slots[4].macro, std::string("engine_macro"));  // from the macro's own <connections>
    CHECK(x4::equipment_slots(*g.fs, ix, "engine_macro").slots.empty());  // its own side of the joint is no slot
    CHECK_THROWS(x4::equipment_slots(*g.fs, ix, "nothing_macro"));
    CHECK_THROWS(x4::equipment_slots(*g.fs, ix, "ship_macro", "missing"));

    x4::ModelOptions o;
    o.connected = true;
    o.equip = {{"con_engine", ""}, {"CON_T2", "turret_macro"}, {"con_named", ""}};
    auto m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK(!g.at(m, "con_engine") && !g.at(m, "con_named") && !g.at(m, "con_t1"));
    CHECK(g.at(m, "con_t2") && g.at(m, "con_t2")->equipment && g.at(m, "con_t2")->parts == 1);
    // one slot alone: nothing of the ship itself, and no dock
    o.only = {"con_t2"};
    m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK_EQ(m.parts.size(), std::size_t(1));
    CHECK_EQ(m.parts[0].slot, std::string("con_t2"));
    o.only = {"con_engine"};  // emptied
    CHECK(x4::load_model(*g.fs, ix, "ship_macro", o).parts.empty());

    auto refused = [&](std::map<std::string, std::string> equip) {
        x4::ModelOptions bad;
        bad.connected = true;
        bad.equip = std::move(equip);
        CHECK_THROWS(x4::load_model(*g.fs, ix, "ship_macro", bad));
    };
    refused({{"con_nowhere", "turret_macro"}});
    refused({{"con_dock", "dock_macro"}});       // a connection, but no equipment slot
    refused({{"con_t1", "missing_macro"}});
    refused({{"con_t1", "ship_macro"}});         // a macro, but no equipment
    refused({{"con_big", "turret_macro"}});      // too small
    o = {};
    o.equip = {{"con_t1", "turret_macro"}};      // without `connected`
    CHECK_THROWS(x4::load_model(*g.fs, ix, "ship_macro", o));
}

// a mod's equipment may leave "component" out of its own side of the joint ("engine mc75 large" in the Star Wars mod)
TEST(equipment_without_the_component_tag) {
    ShipGame g("", "", {{"a/turret.xml", "<components><component name='turret' class='turret'><connections>"
                                         "<connection name='c' tags='part'/><connection name='s' tags='shield small component'/>"
                                         "<connection name='joint' tags='turret small'><offset><position z='5'/></offset></connection>"
                                         "</connections></component></components>"}});
    auto ix = x4::AssetIndex::load(*g.fs);
    x4::ModelOptions o;
    o.connected = true;
    o.equip = {{"con_t2", "turret_macro"}};
    auto m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK(g.at(m, "con_t2") && std::abs(g.at(m, "con_t2")->world.pos[2] + 5) < 1e-4f);  // by the turret's joint, not by its shield's
    const auto s = x4::equipment_slots(*g.fs, ix, "turret_macro");  // the joint is no slot, the shield's place is one
    CHECK(s.slots.size() == 1 && s.slots[0].kind == "shield");
    o.equip = {{"con_big", "turret_macro"}};
    CHECK_THROWS(x4::load_model(*g.fs, ix, "ship_macro", o));
}

// places that are not saved yet stand in the model like those of the file
TEST(equipment_own_places) {
    ShipGame g("<loadouts><loadout id='default'>" + kEngine + "</loadout></loadouts>", "");
    auto ix = x4::AssetIndex::load(*g.fs);
    const std::string tags = x4::equipment_slots(*g.fs, ix, "ship_macro").slots[1].tags;
    std::vector<x4::ModelPlace> places{{"con_x4kit_turret_01", tags, "g_new", {1, 2, 3}, {0, 0, 0, 2}}};
    auto s = x4::equipment_slots(*g.fs, ix, "ship_macro", {}, places);
    CHECK_EQ(s.slots.size(), std::size_t(6));
    CHECK(s.slots[5].name == "con_x4kit_turret_01" && s.slots[5].kind == "turret" && s.slots[5].group == "g_new");
    x4::ModelOptions o;
    o.connected = true;
    o.places = places;
    o.equip = {{"con_x4kit_turret_01", "turret_macro"}};
    o.only = {"con_x4kit_turret_01"};
    auto m = x4::load_model(*g.fs, ix, "ship_macro", o);
    CHECK_EQ(m.parts.size(), std::size_t(1));
    CHECK(m.parts[0].slot_at == (std::array<float, 3>{1, 2, 3}) && m.parts[0].slot_turn == (std::array<float, 4>{0, 0, 0, 1}));
    o.places->clear();
    CHECK_THROWS(x4::load_model(*g.fs, ix, "ship_macro", o));  // gone, and its gun with it
    o.equip.clear();
    CHECK(x4::load_model(*g.fs, ix, "ship_macro", o).parts.empty());
    auto refused = [&](x4::ModelPlace p) {
        o.places = std::vector{p};
        CHECK_THROWS(x4::load_model(*g.fs, ix, "ship_macro", o));
    };
    refused({"con_t1", tags, "", {0, 0, 0}, {0, 0, 0, 1}});
    refused({"con_x4kit_a", tags, "", {0, 0, 0}, {0, 0, 0, 0}});
    refused({"con_x4kit_a", tags, "", {0, NAN, 0}, {0, 0, 0, 1}});
}

TEST(effect_material_rule) {
    x4::Mesh m;
    m.groups = {{"fx.Plume", 0, 3}, {"hull.metal", 3, 0}};
    const std::set<std::string> light = {"fx.plume"};
    CHECK(x4::is_effect(m, light));  // an empty range does not count
    m.groups[1].count = 3;
    CHECK(!x4::is_effect(m, light));
    CHECK(x4::is_effect(m.groups[0], light) && !x4::is_effect(m.groups[1], light));  // mixed: group by group
    CHECK(!x4::is_effect(x4::Mesh{}, light));
}

TEST(model_parts_never_drawn) {
    ShipGame g("", "");
    auto ix = x4::AssetIndex::load(*g.fs);
    CHECK(!x4::load_model(*g.fs, ix, "ship").parts[0].invisible);
    const auto dock = x4::load_model(*g.fs, ix, "dock");
    CHECK(dock.parts.size() == 2 && dock.parts[0].invisible && dock.parts[1].invisible);  // collisiononly, geometryinvisible
}

TEST(xmf_vertex_colors_and_masks) {
    // position, UV, COLOR0, COLOR1 as D3DCOLOR (B G R A in the file)
    x4::XmfFile f;
    f.version = 3;
    f.vertex_count = f.index_count = 3;
    f.primitive = 4;
    x4::XmfBuffer v;
    v.format = x4::kXmfDeclared;
    v.item_count = 3;
    v.elements = {{x4::kFloat3, x4::kPosition, 0, 0}, {x4::kFloat2, x4::kTexcoord, 0, 12}, {x4::kD3dColor, x4::kColor, 0, 20},
                  {x4::kD3dColor, x4::kColor, 1, 24}};
    v.item_size = 28;
    for (int i = 0; i < 3; ++i) {
        for (float c : {float(i), float(i * i), 0.0f, i * 0.25f, i * 3.0f}) put_f(v.data, c);
        for (int c : {10, 20, 30, 40, 1, 2, 3, i}) v.data.push_back(static_cast<std::uint8_t>(c));
    }
    x4::XmfBuffer ix;
    ix.type = ix.format = x4::kXmfIndex16;
    ix.item_count = 3;
    ix.item_size = 2;
    ix.data = {0, 0, 1, 0, 2, 0};
    f.buffers = {v, ix};
    auto m = x4::xmf_mesh(x4::read_xmf(x4::write_xmf(f)));
    CHECK_EQ(m.uvs.size(), std::size_t(6));
    CHECK(m.uvs.size() == 6 && near(m.uvs[4], 0.5f) && near(m.uvs[5], 6));
    CHECK((m.colors.size() == 12 && std::vector<std::uint8_t>(m.colors.begin(), m.colors.begin() + 4) == std::vector<std::uint8_t>{30, 20, 10, 40}));
    CHECK((m.masks.size() == 12 && m.masks[8] == 3 && m.masks[10] == 1 && m.masks[11] == 2));
    CHECK(m.finish.empty());
    x4::ObjWriter w;
    w.vertex_colors = true;
    w.add(m, "tri");
    CHECK(w.obj().find("v 0 0 -0 0.1176 0.07843 0.03922\n") != std::string::npos || w.obj().find("v 0 0 0 0.1176 0.07843 0.03922\n") != std::string::npos);
    CHECK(w.obj().find("vt 0.5 -5\n") != std::string::npos);  // v = 1 - v
    CHECK(w.mtl([](const std::string& n) { return "map_Kd " + n + ".png\n"; }).find("newmtl default\nmap_Kd default.png\n") != std::string::npos);
}

namespace {

// a DDS of block-compressed 8 x 8 pixels with 4 levels (BC1: 32 + 8 + 8 + 8 bytes), each block's first byte its level
Bytes small_dds(std::uint32_t width = 8, std::uint32_t levels = 4) {
    Bytes b = {'D', 'D', 'S', ' '};
    for (std::uint32_t v : {124u, 0x21007u, 8u, width, 32u, 0u, levels}) put_u(b, v);
    for (int i = 0; i < 11; ++i) put_u(b, 0);
    for (std::uint32_t v : {32u, 4u, 0x31545844u, 0u, 0u, 0u, 0u, 0u, 0x401008u, 0u, 0u, 0u, 0u}) put_u(b, v);
    for (std::uint32_t l = 0; l < levels; ++l)
        for (std::uint32_t n = std::max(1u, ((width >> l) + 3) / 4) * std::max(1u, ((8u >> l) + 3) / 4); n--;)
            b.insert(b.end(), {static_cast<std::uint8_t>(l), 0, 0, 0, 0, 0, 0, 0});
    return b;
}

}  // namespace

TEST(texture_levels_as_stored) {
    auto t = x4::texture_levels(small_dds());
    CHECK(t.format == x4::PixelFormat::BC1);
    CHECK_EQ(t.levels.size(), std::size_t(4));
    CHECK_EQ(t.data.size(), std::size_t(56));
    CHECK(t.levels[3].width == 1 && t.levels[3].offset == 48 && t.data[48] == 3);
    t = x4::texture_levels(small_dds(), 4);  // from the level that fits
    CHECK(t.levels.size() == 3 && t.levels[0].width == 4 && t.data[0] == 1);
    t = x4::texture_levels(small_dds(), 2);  // a 2 x 2 level is no whole block for WebGL: pixels
    CHECK(t.format == x4::PixelFormat::Masks && t.levels.size() == 1 && t.data.size() == 16);
    auto cut = small_dds();
    cut.resize(cut.size() - 4);  // the last level is not whole: the others still are
    CHECK_EQ(x4::texture_levels(cut).levels.size(), std::size_t(3));
    cut.resize(128 + 16);
    CHECK_THROWS(x4::texture_levels(cut));
    CHECK_THROWS(x4::texture_levels(Bytes{1, 2, 3}));
}

TEST(material_library_and_race_paint) {
    ShipGame g("", "", {
        {"t/hull_diff.gz", "x"},
        {"libraries/material_library.xml",
         "<materiallibrary><collection name='Hull'><material name='Plate' shader='P1_X.fx' blendmode='NONE'><properties>"
         "<property type='BitMap' name='diffuse_map' value='T\\hull_diff.tga'/><property type='BitMap' name='normal_map' value='t\\gone'/>"
         "<property type='Float' name='Smoothness' value='0.5'/><property type='Color' name='tone' r='255' g='0' b='51' a='255'/>"
         "</properties></material></collection></materiallibrary>"},
        {"libraries/material_library_1.xml",
         "<materiallibrary><collection name='fx'><material name='plume' blendmode='ADDITIVE'/></collection></materiallibrary>"},
        {"libraries/themes.xml",
         "<themes><theme id='painttheme_race_default'><group faction='argon' paintmod='p2'/><group faction='split' paintmod='lost'/></theme>"
         "<theme id='painttheme_race_ship'><group faction='argon' paintmod=''><select paintmod='p2'/><select paintmod='p3'/></group></theme></themes>"},
        {"libraries/factions.xml", "<factions><faction id='argon' name='A'><icon active='faction_x'/></faction><faction id='split'/><faction id='other'/></factions>"},
        {"libraries/paintmods.xml", "<paintmods><paint ware='p2' brightness='2' saturation='-0.1' metal='nan'/><paint ware='p3' pattern='t\\\\hull_diff' scale='10' invert='1' red='51'/></paintmods>"},
    });
    auto* fs = g.fs.get();
    auto lib = x4::MaterialLibrary::load(*fs);
    CHECK_EQ(lib.size(), std::size_t(2));
    auto* m = lib.find("HULL.plate");
    CHECK(m != nullptr);
    if (m) {
        CHECK_EQ(m->map("diffuse_map"), std::string("t/hull_diff.gz"));
        CHECK(m->map("normal_map").empty());  // no such file
        CHECK(near(m->value("smoothness", 0), 0.5f) && near(m->value("other", 7), 7));
        CHECK(near(m->colors.at("tone")[2], 0.2f));
    }
    CHECK(lib.effects() == std::set<std::string>{"fx.plume"});
    CHECK(x4::effect_materials(*fs) == lib.effects());
    auto p = x4::race_paint(*fs, "Argon");
    CHECK(p.id == "p2" && near(p.brightness, 2) && near(p.metal, 0));
    // unpainted places keep their colour, painted ones scale, a hue of 120 degrees turns red into blue (as the shader's matrix)
    auto c = x4::painted(p, {0.5f, 0.25f, 0.25f}, 0);
    CHECK(near(c[0], 0.5f, 0.01f) && near(c[1], 0.25f, 0.01f));
    CHECK(near(x4::painted(p, {0.9f, 0.9f, 0.9f}, 1)[1], 1));
    x4::Paint turn;
    turn.hue = 120;
    c = x4::painted(turn, {1, 0, 0}, 1);
    CHECK(near(c[0], 0, 0.02f) && near(c[1], 0, 0.02f) && near(c[2], 1, 0.02f));
    auto looks = x4::faction_looks(*fs);
    CHECK_EQ(looks.size(), std::size_t(1));  // split's paint does not exist, the third faction has none
    if (looks.size() == 1) {
        CHECK(looks[0].id == "argon" && looks[0].icon == "faction_x" && looks[0].paints.size() == 2);
        const auto& camo = looks[0].paints[1];
        CHECK(camo.id == "p3" && camo.pattern == "t/hull_diff.gz" && near(camo.scale, 10) && camo.invert && near(camo.color[0], 0.2f));
    }
    CHECK(x4::race_paint(*fs, "split").id.empty() && x4::race_paint(*fs, "boron").id.empty() && x4::race_paint(*fs, "").id.empty());
}

TEST(uv_animations_of_a_loop) {
    ShipGame g("", "", {{"b/fx.xml",
        "<components><component name='fx'><source geometry='a\\dock_data'/><connections>"
        "<connection name='c' tags='part'><animations><animation name='open' start='50' end='60'/><animation name='loop' start='1' end='10'/></animations>"
        "<parts><part name='main'><lods><lod index='0'/></lods><uv_animations>"
        "<uv_animation mapchannel='2'><uv_property name='u_offset'><key frame='10' value='3'/><key frame='0' value='0'/></uv_property>"
        "<uv_property name='rotation_angle'><key frame='0' value='180'/></uv_property></uv_animation>"
        "<uv_animation mapchannel='1'><uv_property name='v_offset'><key frame='0' value='1'/><key frame='9' value='1'/></uv_property></uv_animation>"
        "<uv_animation mapchannel='99'><uv_property name='v_offset'><key frame='0' value='1'/><key frame='9' value='2'/></uv_property></uv_animation>"
        "</uv_animations></part></parts></connection>"
        "<connection name='d' tags='part'><parts><part name='main'><uv_animations><uv_animation mapchannel='1'><uv_property name='u_offset'>"
        "<key frame='0' value='0'/><key frame='9' value='2'/></uv_property></uv_animation></uv_animations></part></parts></connection>"
        "</connections></component></components>"}});
    auto ix = x4::AssetIndex::load(*g.fs);
    ix.components.add("fx", "b\\fx", "");
    auto m = x4::load_model(*g.fs, ix, "fx");
    CHECK_EQ(m.parts.size(), std::size_t(2));
    CHECK_EQ(m.parts[0].uv_animations.size(), std::size_t(1));  // the second stands still, the third has no such set
    if (m.parts[0].uv_animations.size() == 1) {
        auto& a = m.parts[0].uv_animations[0];
        CHECK(a.set == 1 && near(a.start, 1) && near(a.end, 10) && a.u_offset.size() == 2);
        CHECK(near(a.u_offset[0].frame, 0) && near(a.u_offset[1].value, 3) && near(a.rotation[0].value, 3.14159f));
    }
    CHECK(m.parts[1].uv_animations.empty());  // no loop: it waits for the game
}

TEST(model_doors) {
    // a leaf that slides 2 m aside for whoever comes near, with a decal on it; a locker; one a script opens; one from another component
    auto slide = [](const char* part, float far, const char* state = "Activating") {
        auto t = x4::ani_track(part, state, 1.0f);
        x4::AniKey shut, open;
        shut.interpolation = open.interpolation = {2, 2, 2};
        shut.value = {0, 0, 1}, open.value = {far, 0, 1}, open.time = 1;
        t.keys[0] = {shut, open};
        return t;
    };
    auto sound = slide("switch", 0);  // stands still, for longer
    sound.duration = 3;
    const auto ani = x4::write_ani({slide("Leaf", 2), slide("locker", 1), slide("secret", 1), slide("lift", 3, "doors_opening"), sound});
    auto con = [](const char* name, const char* attributes, const char* ref = "") {
        return std::string("<connection name='c_") + name + "' " + attributes + "><offset><position y='5'/></offset><parts><part name='" + name + "' " + ref +
               "><offset><position z='1'/></offset></part></parts></connection>";
    };
    const std::string head = "<components><component name='", mid = "'><source geometry='", tail = "</connections></component></components>";
    ShipGame g("", "", {{"b/room.xml", head + "room" + mid + "b\\room_data'/><connections>" + con("leaf", "group=' g ' tags='part animation'") +
                                           con("switch", "group='g' tags='part trigger_nearby range_far'") + con("decal", "tags='part' parent='leaf'") +
                                           con("locker", "tags='part trigger_interact'") + con("secret", "tags='part'") +
                                           con("mine", "tags='part'", "ref='room.leaf'") + con("lift", "tags='part'") + tail},
                        {"b/room_data.ani", std::string(ani.begin(), ani.end())}});
    auto ix = x4::AssetIndex::load(*g.fs);
    ix.components.add("room", "b\\room", "");
    CHECK(!x4::load_model(*g.fs, ix, "room").parts[0].door);
    x4::ModelOptions o;
    o.doors = true;
    const auto m = x4::load_model(*g.fs, ix, "room", o);
    CHECK_EQ(m.parts.size(), std::size_t(7));
    if (m.parts.size() != 7) return;
    auto& leaf = m.parts[0].door;
    CHECK(leaf && leaf->nearby && near(leaf->seconds, 1));
    if (leaf) CHECK(near(leaf->way.front().pos[0], 0) && near(leaf->way.back().pos[0], 2) && near(leaf->way.back().pos[1], 0) && near(leaf->way.back().pos[2], 0));
    CHECK(!m.parts[1].door);
    CHECK(m.parts[2].door && leaf && m.parts[2].door->id == leaf->id && near(m.parts[2].door->way.back().pos[0], 2));  // goes along
    CHECK(m.parts[3].door && !m.parts[3].door->nearby && m.parts[3].door->handle);
    CHECK(!m.parts[4].door);
    CHECK(m.parts[5].door && m.parts[5].door->nearby);  // its trigger stands in the group of the part it is taken from
    CHECK(m.parts[6].door && m.parts[6].door->nearby && near(m.parts[6].door->way.back().pos[0], 3));
}

TEST(ship_motions) {
    // a leg that goes 2 m down and turns, held, and back slower; the door of a room and a turret are none of the hull's
    auto track = [](const char* part, const char* state, float seconds, float from, float to) {
        auto t = x4::ani_track(part, state, seconds);
        x4::AniKey a, b;
        a.interpolation = b.interpolation = {2, 2, 2};
        a.value = {0, from, 0}, b.value = {0, to, 0}, b.time = seconds;
        t.keys[0] = {a, b};
        a.value = {from / -4, 0, 0}, b.value = {to / -4, 0, 0};
        t.keys[1] = {a, b};
        return t;
    };
    const std::vector game{track("leg", "landinggears_activating", 1, 0, -2), track("leg", "landinggears_active", 1.0f / 30, -2, -2),
                           track("leg", "landinggears_deactivating", 2, -2, 0), track("leg", "doors_opening", 1, 0, 1)};
    CHECK(!x4::motion_state("doors_opening") && !x4::motion_state("turret_activating") && x4::motion_state("cockpit_open"));
    pugi::xml_document c, was;
    const char* xml = "<component name='s'><connections><connection name='c1'><animations><animation name='landinggears_activating' start='0' end='30'/>"
                      "<animation name='landinggears_active' start='31' end='32'/><animation name='landinggears_deactivating' start='33' end='93'/>"
                      "<animation name='other' start='100' end='110'/></animations><parts><part name='leg'/></parts></connection></connections></component>";
    c.load_string(xml), was.load_string(xml);
    auto doc = x4::motion_document(c.first_child(), game, game);
    auto row = doc->first_child().first_child();
    CHECK_EQ(std::string(row.attribute("name").value()), std::string("landinggears/leg"));
    CHECK(!row.next_sibling() && near(row.attribute("there").as_float(), 1) && near(row.attribute("back").as_float(), 2) && near(row.attribute("y").as_float(), -2));
    CHECK_EQ(std::string(row.attribute("turn").value()), std::string("28.65 0 0"));
    CHECK(x4::write_ani(x4::moved_tracks(game, *doc)) == x4::write_ani(game));
    x4::set_motion_frames(c.first_child(), was.first_child(), *doc, game);
    CHECK(c.select_node("//animation[@name='landinggears_deactivating'][@start='33'][@end='93']"));

    row.attribute("there").set_value("3");
    row.attribute("y").set_value("-4");
    row.attribute("turn").set_value("10 20 0");
    const auto now = x4::moved_tracks(game, *doc);
    CHECK_EQ(now.size(), game.size());
    CHECK(near(now[0].duration, 3) && near(now[0].keys[0].back().time, 3) && near(now[0].keys[0].back().value[1], -4) && near(now[0].keys[0].front().value[1], 0));
    CHECK(near(now[1].keys[0].front().value[1], -4) && near(now[2].duration, 2) && near(now[2].keys[0].front().value[1], -4) && near(now[2].keys[0].back().value[1], 0));
    CHECK(x4::write_ani({now[3]}) == x4::write_ani({game[3]}));
    x4::set_motion_frames(c.first_child(), was.first_child(), *doc, game);
    auto frames = [&](const char* name) {
        auto a = c.select_node((std::string("//animation[@name='") + name + "']").c_str()).node();
        return std::pair(a.attribute("start").as_int(), a.attribute("end").as_int());
    };
    CHECK(frames("landinggears_activating") == std::pair(0, 90) && frames("landinggears_active") == std::pair(91, 92));
    CHECK(frames("landinggears_deactivating") == std::pair(93, 153) && frames("other") == std::pair(160, 170));
    const auto again = x4::motion_document(c.first_child(), x4::read_ani(x4::write_ani(now)), game);
    auto r = again->first_child().first_child();
    CHECK(near(r.attribute("there").as_float(), 3) && near(r.attribute("y").as_float(), -4) && std::string(r.attribute("turn").value()) == "10 20 0");
    row.attribute("there").set_value("nothing");
    bool threw = false;
    try { x4::moved_tracks(game, *doc); } catch (const x4::Error&) { threw = true; }
    CHECK(threw);
}

TEST(model_inside_view) {
    const x4::GameFs none;
    auto view = [&](const char* text) {
        pugi::xml_document doc;
        doc.load_string(text);
        return x4::inside_view(none, doc.document_element());
    };
    // the pilot's head hangs on the part of another connection
    auto ship = view(R"(<component class="ship_s"><connections>
        <connection name="a" tags="part"><offset><position x="0" y="1" z="5"/></offset><parts><part name="anim_cockpit"/></parts></connection>
        <connection name="con_cockpit" tags="cockpit"/>
        <connection name="con_player01" tags="player " parent="anim_cockpit"><offset><position y="0.5" z="0.25"/></offset></connection>
        </connections></component>)");
    CHECK(ship && *ship == (std::array<float, 3>{0, 1.5f, 5.25f}));
    auto bridge = view(R"(<component class="cockpit"><connections><connection name="p" tags="player"><offset><position y="5"/></offset></connection>
        <connection name="con_cockpit" tags="cockpit component"><offset><position y="1.7" z="1"/></offset></connection></connections></component>)");
    CHECK(bridge && *bridge == (std::array<float, 3>{0, 1.7f, 1}));
    auto origin = view(R"(<component class="cockpit"><connections><connection name="con_cockpit" tags="cockpit component"/>
        <connection name="c" tags="pilot npc stand"><offset><position y="-1" z="9"/></offset></connection></connections></component>)");
    CHECK(origin && std::abs((*origin)[1] - 0.7f) < 1e-5f && (*origin)[2] == 9);
    auto room = view(R"(<component class="room"><connections><connection name="s" tags="npc sit"/>
        <connection name="n" tags="npc stand"><offset><position x="2"/><quaternion qx="0" qy="1" qz="0" qw="0"/></offset></connection></connections></component>)");
    CHECK(room && *room == (std::array<float, 3>{2, 1.7f, 0}));
    CHECK(!view(R"(<component class="turret"><connections/></component>)") && !view(R"(<component class="room"/>)"));
}
