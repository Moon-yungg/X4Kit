// actors written and read back, glTF in and out, models put on a game skeleton, the mod files of a character
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "x4/catalog.h"
#include "x4/character.h"
#include "x4/edited.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/gltf.h"
#include "x4/image.h"
#include "x4/text.h"
#include "x4/xac.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

bool near(double a, double b, double eps = 1e-3) { return std::abs(a - b) < eps; }

Bytes floats(std::initializer_list<float> v) {
    Bytes b(v.size() * 4);
    std::memcpy(b.data(), std::vector<float>(v).data(), b.size());
    return b;
}

struct Bone {
    const char* name;
    int parent;
    float x, y, z;  // in the actor's space
};

// the upright part of the game's skeleton, arms down and out; left is +x and the character faces -z, as in the game
const std::vector<Bone> kBones = {
    {"Bip01", -1, 0, 94, 0},           {"Bip01 Pelvis", 0, 0, 94, 0},      {"Bip01 Spine", 1, 0, 106, 0},
    {"Bip01 Spine1", 2, 0, 119, 0},    {"Bip01 Spine2", 3, 0, 132, 0},     {"Bip01 Neck", 4, 0, 153, 0},
    {"Bip01 Head", 5, 0, 161, 0},      {"Bip01 L UpperArm", 5, 15, 146, 0}, {"Bip01 L Forearm", 7, 30, 122, 0},
    {"Bip01 L Hand", 8, 44, 98, 0},    {"Bip01 R UpperArm", 5, -15, 146, 0}, {"Bip01 R Forearm", 10, -30, 122, 0},
    {"Bip01 R Hand", 11, -44, 98, 0},  {"Bip01 L Thigh", 2, 11, 94, 0},    {"Bip01 L Calf", 13, 14, 48, 0},
    {"Bip01 L Foot", 14, 17, 11, 0},   {"Bip01 R Thigh", 2, -11, 94, 0},   {"Bip01 R Calf", 16, -14, 48, 0},
    {"Bip01 R Foot", 17, -17, 11, 0},
};

x4::XacActor skeleton() {
    x4::XacActor a;
    for (auto& b : kBones) {
        x4::XacNode n;
        n.name = b.name;
        n.parent = b.parent;
        n.position = {b.x, b.y, b.z};
        if (b.parent >= 0) {
            auto& p = kBones[static_cast<std::size_t>(b.parent)];
            n.position = {b.x - p.x, b.y - p.y, b.z - p.z};
            ++a.nodes[static_cast<std::size_t>(b.parent)].children;
        }
        a.nodes.push_back(n);
    }
    a.root_nodes = 1;
    return a;
}

// one triangle per bone, at its joint and wholly weighted to it but for one corner, on the skeleton above
x4::XacActor body() {
    x4::XacActor a = skeleton();
    x4::XacMaterial m;
    m.name = "characters_bodies.test";
    m.layers.push_back({"test_diff", 2});
    a.materials.push_back(m);
    a.material_total = 1;
    a.material_kinds = {1, 0};
    x4::XacNode holder;
    holder.name = "mesh";
    a.nodes.push_back(holder);
    a.root_nodes = 2;
    x4::XacMesh mesh;
    mesh.node = static_cast<std::uint32_t>(kBones.size());
    x4::XacSkin skin;
    skin.node = mesh.node;
    x4::XacSubMesh sub;
    std::vector<float> pos, normal, uv, tangent;
    std::vector<std::uint32_t> original;
    for (std::size_t i = 0; i < kBones.size(); ++i) {
        auto& b = kBones[i];
        const float corner[3][2] = {{0, 0}, {1, 0}, {0, 1}};
        for (int k = 0; k < 3; ++k) {
            pos.insert(pos.end(), {b.x + corner[k][0], b.y + corner[k][1], b.z});
            normal.insert(normal.end(), {0, 0, 1});
            uv.insert(uv.end(), {corner[k][0], corner[k][1]});
            tangent.insert(tangent.end(), {1, 0, 0, 1});
            sub.indices.push_back(static_cast<std::uint32_t>(original.size()));
            original.push_back(static_cast<std::uint32_t>(skin.range_table.size()));
            const bool split = k == 2 && b.parent >= 0;
            skin.range_table.push_back({static_cast<std::uint32_t>(skin.table.size()), split ? 2u : 1u});
            skin.table.push_back({split ? 0.75f : 1.0f, static_cast<std::uint16_t>(i)});
            if (split) skin.table.push_back({0.25f, static_cast<std::uint16_t>(b.parent)});
        }
        sub.bone_ids.push_back(static_cast<std::uint32_t>(i));
    }
    sub.bones = static_cast<std::uint32_t>(sub.bone_ids.size());
    sub.vertex_count = mesh.vertex_count = static_cast<std::uint32_t>(original.size());
    mesh.index_count = static_cast<std::uint32_t>(sub.indices.size());
    mesh.range_count = skin.ranges = static_cast<std::uint32_t>(skin.range_table.size());
    skin.influences = static_cast<std::uint32_t>(skin.table.size());
    skin.local_bones = sub.bones;
    auto layer = [&](std::uint32_t type, std::uint32_t size, const void* data) {
        x4::XacAttribute at;
        at.type = type;
        at.size = size;
        at.data.resize(std::size_t(size) * mesh.vertex_count);
        std::memcpy(at.data.data(), data, at.data.size());
        mesh.attributes.push_back(at);
    };
    layer(x4::kXacInfluenceRange, 4, original.data());
    layer(x4::kXacPosition, 12, pos.data());
    layer(x4::kXacNormal, 12, normal.data());
    layer(x4::kXacUv, 8, uv.data());
    layer(x4::kXacTangent, 16, tangent.data());
    mesh.submeshes.push_back(sub);
    a.meshes.push_back(mesh);
    a.skins.push_back(skin);
    x4::set_xac_chunks(a);
    return a;
}

std::vector<float> layer_floats(const x4::XacMesh& m, std::uint32_t type) {
    auto* at = m.attribute(type);
    std::vector<float> v(at ? at->data.size() / 4 : 0);
    if (at) std::memcpy(v.data(), at->data.data(), at->data.size());
    return v;
}

// a tiny model of another rig: its bones, and one triangle at each
x4::GltfFile rig(const std::vector<Bone>& bones, float size = 0.01f, bool turned = false) {
    x4::GltfFile g;
    x4::GltfSkin skin;
    auto place = [&](const Bone& b) {  // metres, facing +z; `turned`: facing away
        const float s = turned ? -1.0f : 1.0f;
        return std::array<float, 3>{b.x * size * s, b.y * size, -b.z * size * s};
    };
    x4::GltfPrimitive p;
    p.influences = 4;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        x4::GltfNode n;
        n.name = bones[i].name;
        n.parent = bones[i].parent;
        const auto at = place(bones[i]);
        n.translation = at;
        if (n.parent >= 0) {
            const auto up = place(bones[static_cast<std::size_t>(n.parent)]);
            for (std::size_t k = 0; k < 3; ++k) n.translation[k] -= up[k];
        }
        g.nodes.push_back(n);
        skin.joints.push_back(static_cast<std::uint32_t>(i));
        auto inverse = x4::GltfNode{}.local;
        for (std::size_t k = 0; k < 3; ++k) inverse[12 + k] = -at[k];
        skin.inverse_bind.push_back(inverse);
        const float corner[3][2] = {{0, 0}, {0.001f, 0}, {0, 0.001f}};
        for (auto& c : corner) {
            p.indices.push_back(static_cast<std::uint32_t>(p.positions.size() / 3));
            p.positions.insert(p.positions.end(), {at[0] + c[0], at[1] + c[1], at[2]});
            p.normals.insert(p.normals.end(), {0, 0, 1});
            p.uvs.insert(p.uvs.end(), {c[0] * 1000, c[1] * 1000});
            p.joints.insert(p.joints.end(), {static_cast<std::uint16_t>(i), 0, 0, 0});
            p.weights.insert(p.weights.end(), {1, 0, 0, 0});
        }
    }
    g.skins.push_back(skin);
    x4::GltfMesh m;
    m.name = "Body";
    m.primitives.push_back(p);
    g.meshes.push_back(m);
    x4::GltfNode holder;
    holder.name = "Body";
    holder.mesh = 0;
    holder.skin = 0;
    g.nodes.push_back(holder);
    return x4::read_gltf(x4::write_glb(g));  // (which works out each node's matrix)
}

// the same rig in a T-pose under Mixamo's names, a finger bone the game's skeleton here lacks among them
const std::vector<Bone> kMixamo = {
    {"mixamorig:Hips", -1, 0, 100, 0},         {"mixamorig:Spine", 0, 0, 110, 0},       {"mixamorig:Spine1", 1, 0, 121, 0},
    {"mixamorig:Spine2", 2, 0, 133, 0},        {"mixamorig:Neck", 3, 0, 150, 0},        {"mixamorig:Head", 4, 0, 160, 0},
    {"mixamorig:LeftArm", 3, 17, 145, 0},      {"mixamorig:LeftForeArm", 6, 45, 145, 0}, {"mixamorig:LeftHand", 7, 70, 145, 0},
    {"mixamorig:RightArm", 3, -17, 145, 0},    {"mixamorig:RightForeArm", 9, -45, 145, 0}, {"mixamorig:RightHand", 10, -70, 145, 0},
    {"mixamorig:LeftUpLeg", 0, 9, 95, 0},      {"mixamorig:LeftLeg", 12, 9, 52, 0},     {"mixamorig:LeftFoot", 13, 9, 9, 0},
    {"mixamorig:RightUpLeg", 0, -9, 95, 0},    {"mixamorig:RightLeg", 15, -9, 52, 0},   {"mixamorig:RightFoot", 16, -9, 9, 0},
    {"mixamorig:LeftHandIndex1", 8, 78, 145, 0},
};

const x4::BoneMatch* match(const x4::CharacterImport& r, const std::string& source) {
    for (auto& b : r.bones)
        if (b.source == source) return &b;
    return nullptr;
}

// where the first corner of a bone's triangle came to lie: the vertex wholly weighted to `bone` at its joint
bool at_joint(const x4::CharacterImport& r, const char* bone, float x, float y, float z, double eps = 0.05) {
    const auto pos = layer_floats(r.actor.meshes[0], x4::kXacPosition);
    auto* range = r.actor.meshes[0].attribute(x4::kXacInfluenceRange);
    for (std::size_t i = 0; i < pos.size() / 3; ++i) {
        std::uint32_t k = 0;
        std::memcpy(&k, range->data.data() + i * 4, 4);
        const auto& w = r.actor.skins[0].table[r.actor.skins[0].range_table[k].first];
        if (r.actor.nodes[w.bone].name == bone && near(pos[i * 3], x, eps) && near(pos[i * 3 + 1], y, eps) && near(pos[i * 3 + 2], z, eps)) return true;
    }
    return false;
}

struct Folder {
    std::filesystem::path root = std::filesystem::temp_directory_path() / ("x4kit-character-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
    Folder() { std::filesystem::remove_all(root), std::filesystem::create_directories(root); }
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void put(const std::filesystem::path& p, std::string_view text) const {
        std::filesystem::create_directories((root / p).parent_path());
        std::ofstream(root / p, std::ios::binary) << text;
    }
    std::vector<std::string> list(const std::filesystem::path& p) const {
        std::vector<std::string> out;
        for (auto& e : std::filesystem::recursive_directory_iterator(root / p)) out.push_back(std::filesystem::relative(e.path(), root).generic_string());
        std::sort(out.begin(), out.end());
        return out;
    }
};

}  // namespace

TEST(xac_write_reproduces_the_file) {
    auto a = body();
    // what the writer must carry without understanding it: morph targets, a level of detail, an unknown chunk, padding
    x4::XacMorphs morphs;
    x4::XacMorphTarget t;
    t.name = "smile";
    t.transforms.push_back({});
    x4::XacDeform d;
    d.vertices = {0, 2};
    d.positions = {1, 2, 3, 65535, 0, 7};
    d.normals = {1, 2, 3, 4, 5, 6};
    d.tangents = {6, 5, 4, 3, 2, 1};
    t.deforms.push_back(d);
    morphs.targets.push_back(t);
    a.morphs.push_back(morphs);
    a.lods.push_back({1, {'X', 'A', 'C'}});
    a.meshes[0].padding = {1, 2, 3};
    a.meshes[0].attributes[1].flags = {1, 0, 143, 50};
    a.skins[0].table[0].padding = 77;
    x4::set_xac_chunks(a);
    x4::XacChunkInfo unknown{};
    unknown.type = 99;
    unknown.raw = {9, 8, 7};
    a.chunks.push_back(unknown);
    a.chunks[0].raw = {5};  // a byte the reader does not expect behind the metadata
    const auto file = x4::write_xac(a);
    const auto b = x4::read_xac(file);
    CHECK(x4::write_xac(b) == file);
    CHECK_EQ(b.nodes.size(), a.nodes.size());
    CHECK_EQ(b.morphs[0].targets[0].deforms[0].positions[3], std::uint16_t(65535));
    CHECK_EQ(b.lods[0].file.size(), std::size_t(3));
    CHECK_EQ(b.meshes[0].submeshes[0].bone_ids.size(), kBones.size());
    CHECK_EQ(int(b.skins[0].table[0].padding), 77);
    for (std::size_t n = 0; n < file.size(); n += 7) {  // cut anywhere: an error or a shorter actor, never a crash
        try {
            x4::write_xac(x4::read_xac({file.data(), n}));
        } catch (const x4::Error&) {
        }
    }
    a.skins[0].range_table.pop_back();
    CHECK_THROWS(x4::write_xac(a));  // the reader would lose its place behind such a skin
}

TEST(xac_global_and_right_handed_mesh) {
    auto a = body();
    const auto g = x4::xac_global(a);
    CHECK(near(g[9][12], 44) && near(g[9][13], 98));  // the left hand, through all its parents
    CHECK(!x4::xac_rigid(a, a.meshes[0]));
    a.meshes[0].attributes[1].data = floats({0, 0, 0, 1, 0, 0, 0, 1, 5});
    auto rigid = a;
    rigid.skins.clear();
    rigid.nodes.back().parent = 9;  // hangs on the left hand
    rigid.meshes[0].vertex_count = 3;
    rigid.meshes[0].attributes.resize(2);
    rigid.meshes[0].submeshes[0].indices = {0, 1, 2};
    const auto m = x4::xac_mesh_right_handed(rigid, rigid.meshes[0]);
    CHECK(near(m.positions[0], 44) && near(m.positions[1], 98));  // placed by its node
    CHECK(near(m.positions[8], -5));                              // z negated
    CHECK_EQ(m.indices[1], std::uint32_t(2));                     // corners turned round
    a.nodes[0].parent = 3;
    CHECK_THROWS(x4::xac_global(a));  // a cycle
}

TEST(gltf_write_and_read) {
    auto g = rig(kMixamo);
    x4::GltfMaterial m;
    m.name = "Cloth";
    m.base_color = {0.5f, 1, 1, 1};
    m.roughness = 0.25f;
    m.base_image = 0;
    m.double_sided = true;
    g.materials.push_back(m);
    g.images.push_back({"cloth", {1, 2, 3, 4, 5}});
    g.meshes[0].primitives[0].material = 0;
    const auto file = x4::write_glb(g);
    const auto r = x4::read_gltf(file);
    CHECK_EQ(r.nodes.size(), g.nodes.size());
    CHECK_EQ(r.nodes[7].parent, 6);
    CHECK(r.meshes[0].primitives[0].positions == g.meshes[0].primitives[0].positions);
    CHECK(r.meshes[0].primitives[0].joints == g.meshes[0].primitives[0].joints);
    CHECK(r.meshes[0].primitives[0].indices == g.meshes[0].primitives[0].indices);
    CHECK(r.skins[0].inverse_bind == g.skins[0].inverse_bind);
    CHECK_EQ(r.materials[0].name, std::string("Cloth"));
    CHECK(near(r.materials[0].roughness, 0.25) && r.materials[0].double_sided);
    CHECK(r.images[0].bytes == g.images[0].bytes);
    const auto global = x4::gltf_global(r);
    CHECK(near(global[8][12], 0.7) && near(global[8][13], 1.45));  // the left hand
    for (std::size_t n = 0; n < file.size(); n += 11) CHECK_THROWS(x4::read_gltf({file.data(), n}));
}

TEST(gltf_text_file_and_hostile_input) {
    auto read = [](const std::string& s) { return x4::read_gltf({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); };
    // three float3 positions in a data URI, a triangle strip without indices
    const std::string data = "AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA";
    auto doc = [&](const std::string& count, const std::string& nodes, const std::string& more = "") {
        return R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,)" + data +
               R"("}],"bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3","count":)" + count +
               R"(}],"meshes":[{"primitives":[{"mode":5,"attributes":{"POSITION":0}}]}],"nodes":)" + nodes + more + "}";
    };
    const auto g = read(doc("3", R"([{"mesh":0,"scale":[2,2,2]}])"));
    CHECK_EQ(g.meshes[0].primitives[0].indices.size(), std::size_t(3));
    CHECK(near(g.meshes[0].primitives[0].positions[3], 1));
    CHECK(near(g.nodes[0].local[0], 2));
    CHECK_THROWS(read(doc("4", "[]")));                                           // past the buffer
    CHECK_THROWS(read(doc("4000000000", "[]")));                                  // far past it
    CHECK_THROWS(read(doc("-1", "[]")));
    CHECK_THROWS(read(doc("3", R"([{"mesh":7}])")));                              // no such mesh
    CHECK_THROWS(read(doc("3", R"([{"children":[1]},{"children":[0]}])")));       // a cycle
    CHECK_THROWS(read(doc("3", R"([{"children":[2]},{"children":[2]},{}])")));    // two parents
    CHECK_THROWS(read(doc("3", "[]", R"(,"extensionsRequired":["KHR_draco_mesh_compression"])")));
    CHECK_THROWS(read(R"({"asset":{"version":"1.0"}})"));
    CHECK_THROWS(read("not json"));
    CHECK_THROWS(read(R"({"asset":{"version":"2.0"},"buffers":[{"uri":"../secret.bin","byteLength":4}]})"));  // no second file
}

TEST(character_export_and_import_keep_the_model) {
    const auto a = body();
    const auto g = x4::read_gltf(x4::write_glb(x4::export_character(a, {}, {})));
    CHECK_EQ(g.nodes[9].name, std::string("Bip01 L Hand"));
    CHECK(near(x4::gltf_global(g)[9][12], 0.44));  // metres, the left hand on the left
    x4::CharacterImportOptions o;
    o.id = "copy";
    o.game_material = [](const std::string& n) { return n == "characters_bodies.test"; };
    const auto r = x4::import_character(g, a, o);
    CHECK(!r.fitted);
    CHECK_EQ(r.bones.size(), kBones.size());
    CHECK(std::all_of(r.bones.begin(), r.bones.end(), [](auto& b) { return b.how == x4::BoneMatch::How::Same && b.moved < 0.01f; }));
    CHECK(r.materials[0].from_game);
    CHECK_EQ(r.actor.materials[0].name, std::string("characters_bodies.test"));
    CHECK_EQ(r.actor.nodes.size(), a.nodes.size());  // the old mesh's node is gone, the new one's came
    CHECK_EQ(r.actor.nodes.back().name, std::string("copy"));
    CHECK_EQ(r.actor.root_nodes, std::uint32_t(2));
    const auto want = layer_floats(a.meshes[0], x4::kXacPosition), have = layer_floats(r.actor.meshes[0], x4::kXacPosition);
    CHECK_EQ(have.size(), want.size());
    std::size_t same = 0;  // (the corners of a triangle may start with another one)
    for (std::size_t i = 0; i + 2 < want.size(); i += 3)
        for (std::size_t k = i / 9 * 9; k < i / 9 * 9 + 9 && k + 2 < have.size(); k += 3)
            same += near(want[i], have[k]) && near(want[i + 1], have[k + 1]) && near(want[i + 2], have[k + 2]);
    CHECK_EQ(same, want.size() / 3);
    const auto file = x4::write_xac(r.actor);
    const auto back = x4::read_xac(file);
    CHECK(x4::write_xac(back) == file);
    CHECK(back.notes.empty());
    // the box around the left hand's vertices, in the bone's axes
    const auto& hand = back.nodes[9].obb;
    CHECK(near(hand[3], 0.5) && near(hand[7], 0.5) && near(hand[12], 0.5));
}

TEST(character_import_fits_another_rig) {
    for (const bool turned : {false, true}) {
        const auto r = x4::import_character(rig(kMixamo, 0.013f, turned), skeleton(), {.id = "mix"});
        CHECK(r.fitted);
        CHECK(near(r.scale, 1 / 1.3, 0.1));
        auto* arm = match(r, "mixamorig:LeftArm");
        CHECK(arm && arm->target == "Bip01 L UpperArm" && arm->how == x4::BoneMatch::How::Known);
        auto* finger = match(r, "mixamorig:LeftHandIndex1");  // the skeleton has no fingers: with the hand
        CHECK(finger && finger->target == "Bip01 L Hand" && finger->how == x4::BoneMatch::How::Parent);
        // every joint lies on the game's, whatever pose, size and direction the model had
        for (auto& b : kBones)
            if (std::string(b.name) != "Bip01") CHECK(at_joint(r, b.name, b.x, b.y, b.z));
    }
    // a spine of another length, Unreal's names
    std::vector<Bone> ue = {{"root", -1, 0, 0, 0},         {"pelvis", 0, 0, 96, 0},     {"spine_01", 1, 0, 100, 0}, {"spine_02", 2, 0, 110, 0},
                            {"spine_03", 3, 0, 120, 0},    {"spine_04", 4, 0, 128, 0},  {"spine_05", 5, 0, 136, 0}, {"neck_01", 6, 0, 150, 0},
                            {"head", 7, 0, 160, 0},        {"upperarm_l", 6, 16, 145, 0}, {"lowerarm_l", 9, 40, 130, 0}, {"hand_l", 10, 60, 115, 0},
                            {"upperarm_twist_01_l", 9, 24, 140, 0}, {"thigh_r", 1, -9, 92, 0}, {"calf_r", 13, -9, 50, 0}, {"foot_r", 14, -9, 9, 0}};
    const auto r = x4::import_character(rig(ue), skeleton(), {.id = "ue"});
    auto target = [&](const char* s) { auto* b = match(r, s); return b ? b->target : std::string(); };
    CHECK_EQ(target("spine_01"), std::string("Bip01 Spine"));
    CHECK_EQ(target("spine_03"), std::string("Bip01 Spine1"));
    CHECK_EQ(target("spine_05"), std::string("Bip01 Spine2"));
    CHECK_EQ(target("upperarm_twist_01_l"), std::string("Bip01 L UpperArm"));
    CHECK_EQ(target("calf_r"), std::string("Bip01 R Calf"));
    CHECK(match(r, "root")->how == x4::BoneMatch::How::Root);
    CHECK(at_joint(r, "Bip01 L Hand", 44, 98, 0));

    // a pelvis of an unknown name: once it is named, the spine above it is known, too
    auto odd = kMixamo;
    odd[0].name = "Zeta";
    CHECK(match(x4::import_character(rig(odd), skeleton(), {.id = "odd"}), "mixamorig:Spine")->how == x4::BoneMatch::How::Root);
    const auto named = x4::import_character(rig(odd), skeleton(), {.id = "odd", .bones = {{"Zeta", "Bip01 Pelvis"}}});
    CHECK_EQ(match(named, "mixamorig:Spine1")->target, std::string("Bip01 Spine1"));
}

TEST(character_import_reports_what_does_not_fit) {
    const auto bones = std::vector<Bone>{{"a", -1, 0, 90, 0}, {"b", 0, 0, 150, 0}};
    CHECK_THROWS(x4::import_character(rig(bones), skeleton(), {.id = "x"}));  // no bone it knows
    auto r = x4::import_character(rig(bones), skeleton(), {.id = "x", .bones = {{"a", "Bip01 Pelvis"}, {"B", "bip01 head"}}});
    CHECK(match(r, "b")->how == x4::BoneMatch::How::Given && match(r, "b")->target == "Bip01 Head");
    CHECK_THROWS(x4::import_character(rig(bones), skeleton(), {.id = "x", .bones = {{"a", "no bone"}}}));
    CHECK_THROWS(x4::import_character(rig(bones), skeleton(), {.id = "x", .bones = {{"none", "Bip01 Head"}}}));
    // a mesh without a skeleton: refused, unless one bone is to carry it
    auto loose = rig(bones);
    loose.skins.clear();
    for (auto& n : loose.nodes) n.skin = -1;
    CHECK_THROWS(x4::import_character(loose, skeleton(), {.id = "x"}));
    r = x4::import_character(loose, skeleton(), {.id = "x", .rigid_bone = "Bip01 Head"});
    CHECK_EQ(r.actor.skins[0].local_bones, std::uint32_t(1));
    const auto report = x4::import_character(rig(bones), skeleton(), {.id = "x", .report = true});  // only looking: no error
    CHECK(match(report, "b")->how == x4::BoneMatch::How::Root);
    x4::XacActor squid;  // shares one name with the rig
    squid.nodes.push_back({"mixamorig:Hips"});
    CHECK_THROWS(x4::import_character(rig(kMixamo), squid, {.id = "x"}));
    x4::GltfFile nothing;
    CHECK_THROWS(x4::import_character(nothing, skeleton(), {.id = "x"}));
}

TEST(character_import_respects_the_game_limits) {
    // 120 bones and vertices on 6 of them each: submeshes of at most 50 bones, vertices of at most 4
    x4::XacActor big;
    std::vector<std::string> names;
    for (int i = 0; i < 120; ++i) names.push_back("bone" + std::to_string(i));
    std::vector<Bone> bones;
    for (int i = 0; i < 120; ++i) {
        bones.push_back({names[static_cast<std::size_t>(i)].c_str(), i ? 0 : -1, float(i), 0, 0});
        x4::XacNode n;
        n.name = names[static_cast<std::size_t>(i)];
        n.parent = i ? 0 : -1;
        n.position = {float(i), 0, 0};
        big.nodes.push_back(n);
    }
    auto g = rig(bones);
    auto& p = g.meshes[0].primitives[0];
    std::vector<std::uint16_t> joints(p.vertex_count() * 8);
    std::vector<float> weights(joints.size());
    for (std::size_t v = 0; v < p.vertex_count(); ++v)
        for (std::size_t k = 0; k < 6; ++k) joints[v * 8 + k] = static_cast<std::uint16_t>((v / 3 + k) % 120), weights[v * 8 + k] = 0.3f - 0.04f * float(k);
    p.influences = 8;
    p.joints = joints;
    p.weights = weights;
    const auto r = x4::import_character(g, big, {.id = "big"});
    CHECK(r.actor.meshes[0].submeshes.size() >= 3);
    std::size_t triangles = 0;
    for (auto& s : r.actor.meshes[0].submeshes) {
        CHECK(s.bone_ids.size() <= x4::kActorSubMeshBones);
        triangles += s.indices.size() / 3;
    }
    CHECK_EQ(triangles, std::size_t(120));
    for (auto& range : r.actor.skins[0].range_table) {
        float sum = 0;
        for (std::uint32_t k = 0; k < range.count; ++k) sum += r.actor.skins[0].table[range.first + k].weight;
        CHECK(range.count <= x4::kActorInfluences && near(sum, 1));
    }
}

TEST(image_and_dds_writing) {
    x4::Image img{40, 24, {}};
    for (std::uint32_t y = 0; y < img.height; ++y)
        for (std::uint32_t x = 0; x < img.width; ++x)
            for (int v : {int(x * 6), int(y * 10), 90, int(255 - x * 2)}) img.rgba.push_back(static_cast<std::uint8_t>(v));
    const auto png = x4::write_png(img);
    const auto back = x4::decode_image(png);
    CHECK(back.width == 40 && back.height == 24 && back.rgba == img.rgba);
    CHECK_THROWS(x4::decode_image({png.data(), png.size() / 2}));
    CHECK_THROWS(x4::decode_image({png.data(), 20}));
    auto huge = png;
    huge[16] = 0, huge[17] = 0, huge[18] = 0x1f, huge[19] = 0xff;  // 8191 x 24 in a few bytes
    CHECK_THROWS(x4::decode_image(huge));
    for (auto kind : {x4::TextureKind::Color, x4::TextureKind::ColorAlpha, x4::TextureKind::Gray, x4::TextureKind::Normal}) {
        const auto dds = x4::write_dds(img, kind);
        const auto info = x4::dds_info(dds);
        CHECK(info.width == 32 && info.height == 32);  // the nearer powers of two
        CHECK_EQ(info.mips, std::uint32_t(6));
        const auto want = x4::resample(img, 32, 32), have = x4::decode_dds(dds);
        double off = 0;
        for (std::size_t i = 0; i < want.rgba.size(); i += 4) off = std::max(off, std::abs(double(want.rgba[i]) - have.rgba[i]));
        CHECK(off < 20);
        CHECK_EQ(x4::decode_dds(dds, 5).width, std::uint32_t(1));
        CHECK(x4::gunzip(x4::gzip(dds)) == dds);
    }
    CHECK_EQ(x4::dds_info(x4::write_dds(img, x4::TextureKind::Normal)).format_name, std::string("dxgi 83"));
    CHECK_EQ(x4::dds_info(x4::write_dds(img, x4::TextureKind::Gray, 16)).width, std::uint32_t(16));
}

TEST(character_macro_follows_its_base) {
    auto doc = x4::parse_xml(std::string_view(
        "<macros><macro name='a_macro' class='npc'><component ref='c'/><properties><identification race='argon' female='true'/>"
        "<models><model type='head' ref='h'/><model type='props'><select ref='x'/><select ref='none'/></model></models></properties></macro>"
        "<macro name='b_macro' ref='a_macro'><properties><identification race='teladi'/></properties></macro></macros>"), "m");
    const auto b = x4::read_character_macro(*doc, "B_macro");
    CHECK(b && b->component == "c" && b->race == "teladi" && b->cls == "npc" && b->base == "a_macro");
    CHECK_EQ(b->models.size(), std::size_t(2));
    CHECK_EQ(b->models[1].refs.size(), std::size_t(2));
    CHECK(!x4::read_character_macro(*doc, "c_macro"));
    CHECK_EQ(x4::character_model_path("Assets\\characters\\x"), std::string("assets/characters/x.xac"));
}

TEST(character_written_into_a_project) {
    Folder f;
    f.put("game/version.dat", "800");
    f.put("src/m", "<macros><macro name='old_macro' class='npc'><component ref='comp'/><properties><identification name='@random' race='argon'/>"
                   "<facemods/><models><model type='head' ref='h'/><model type='torso' ref='t'/><model type='props' ref='p'/></models></properties></macro></macros>");
    f.put("src/c", "<components><component name='comp'><properties><boneroot name='Bip01'/><skeleton><head name='bip01 head'/><lefteye name='left_eye'/></skeleton></properties></component></components>");
    f.put("src/l", "<materiallibrary><collection name='c'/></materiallibrary>");
    f.put("src/t", "<language id='44'/>");
    f.put("src/g", "<characters><character name='argon.pilot'/></characters>");
    std::vector<x4::CatalogInput> in;
    for (auto& [path, name] : std::map<std::string, std::string>{{"libraries/character_macros.xml", "m"}, {"libraries/character_components.xml", "c"},
                                                                 {"libraries/material_library.xml", "l"}, {"libraries/charactergroups.xml", "g"},
                                                                 {"t/0001-l044.xml", "t"}})
        in.push_back({path, f.root / "src" / name});
    x4::write_catalog(f.root / "game/01.cat", in);
    f.put("mod/content.xml", "<content id='mymod' version='100'/>");
    f.put("mod/libraries/character_macros.xml", "<diff><replace sel=\"/macros/macro[@name='old_macro']/@class\">mine</replace></diff>");  // theirs
    x4::GameFsOptions o;
    o.game = f.root / "game";
    const auto fs = x4::GameFs::open(o);

    auto model = rig(kMixamo);
    x4::GltfMaterial m;
    m.name = "My Cloth";
    m.metallic = 0;
    m.base_image = 0;
    model.materials.push_back(m);
    model.images.push_back({"cloth", x4::write_png({4, 4, std::vector<std::uint8_t>(64, 200)})});
    model.meshes[0].primitives[0].material = 0;
    const auto import = x4::import_character(model, skeleton(), {.id = "hero"});
    x4::ProjectCharacter hero_settings;
    auto& place = hero_settings.place;
    place = {.id = "hero", .title = "My (hero)", .like = "old_macro", .replace = {"old_macro"}, .groups = {"argon.pilot"}};
    hero_settings.bones = {{"a", "b"}};
    auto documents = [&](const x4::GameFs& project) -> x4::CharacterDocuments {
        return [&](const std::string& path, bool with) { return std::shared_ptr<const pugi::xml_document>((with ? project : *fs).merge_xml(path).doc); };
    };
    x4::GameFsOptions with = o;
    with.extension_folders = {f.root / "mod"};
    const auto import_it = [&] {
        const auto now = x4::GameFs::open(with);
        auto out = x4::place_character(documents(*now), "mymod", place, x4::kEnglish, &import.actor);
        x4::add_character_files(out, documents(*now), "mymod", import, model, hero_settings);
        x4::write_character(*fs, f.root / "mod", out, hero_settings);
        return out.notes;
    };
    const auto before = f.list("mod");
    CHECK_EQ(import_it().size(), std::size_t(1));  // the eye bone the skeleton lacks
    CHECK(std::filesystem::exists(f.root / "mod/assets/characters/hero/hero.xac"));
    CHECK(std::filesystem::exists(f.root / "mod/assets/characters/hero/textures/hero_my_cloth_diff.gz"));
    const auto noted = x4::project_character(f.root / "mod", "hero");
    CHECK(noted && noted->place.title == "My (hero)" && noted->bones.at("a") == "b" && noted->place.groups.size() == 1);

    // the game with the mod: the new macro, the replaced look, the material, the group
    const auto modded = x4::GameFs::open(with);
    const auto macros = modded->merge_xml("libraries/character_macros.xml");
    CHECK_EQ(macros.errors(), std::size_t(0));
    for (auto name : {"character_hero_macro", "old_macro"}) {
        const auto c = x4::read_character_macro(*macros.doc, name);
        CHECK(c && c->models.size() == 1 && c->models[0].slot == "head");
        CHECK(c && c->component == "comp" && modded->find(x4::character_model_path(c->models[0].refs[0])));
    }
    CHECK(!macros.doc->select_node("//macro[@name='old_macro']//facemods"));
    const auto library = x4::read_material_library(*modded->merge_xml("libraries/material_library.xml").doc);
    CHECK(library.contains("hero.my_cloth") && import.actor.materials[0].name == "hero.my_cloth");
    CHECK(library.contains("hero.my_cloth") && modded->find(library.at("hero.my_cloth").diffuse + ".gz"));
    CHECK(!!modded->merge_xml("libraries/charactergroups.xml").doc->select_node("//select[@macro='character_hero_macro']"));

    // the old list goes as a whole: a patch that names each old model would miss after another mod exchanged one
    CHECK(!!x4::load_xml_file(f.root / "mod/libraries/character_macros.xml")->select_node("/diff/replace[contains(@sel, 'old_macro') and contains(@sel, '/models')]"));

    // again, without the replacement and with a name of its own: what the first one changed is the game's again
    place.replace.clear();
    place.groups.clear();
    place.body_only = true;
    place.random_name = false;
    import_it();
    {
        const auto now = x4::GameFs::open(with);
        const auto again = now->merge_xml("libraries/character_macros.xml");
        const auto old = x4::read_character_macro(*again.doc, "old_macro");
        CHECK(old && old->models.size() == 3 && old->models[1].refs[0] == "t");
        CHECK(!!again.doc->select_node("//macro[@name='old_macro']//facemods"));
        CHECK_EQ(std::string(again.doc->select_node("//macro[@name='old_macro']").node().attribute("class").value()), std::string("mine"));
        const auto hero = x4::read_character_macro(*again.doc, "character_hero_macro");
        CHECK(hero && hero->models.size() == 3 && hero->models[1].refs[0] == "extensions/mymod/assets/characters/hero/hero");
        const std::string name = again.doc->select_node("//macro[@name='character_hero_macro']//identification/@name").attribute().value();
        CHECK(x4::parse_text_ref(name).has_value());
        CHECK(!now->merge_xml("libraries/charactergroups.xml").doc->select_node("//select"));
    }
    place.id = "Bad Id";
    CHECK_THROWS(import_it());
    place.id = "hero";

    // (the mod has texts in languages the game does not: a patch and a whole file)
    f.put("mod/t/0001-l007.xml", "<diff/>");
    f.put("mod/t/0001-l081.xml", "<language id='81'><page id='1'><t id='1'>x</t></page></language>");
    // out again: only what was there before is left
    {
        const auto now = x4::GameFs::open(with);
        x4::delete_character(*fs, f.root / "mod", x4::remove_character(documents(*now), "mymod", "hero", f.root / "mod"), "hero");
    }
    CHECK(std::filesystem::remove(f.root / "mod/t/0001-l007.xml") && std::filesystem::remove(f.root / "mod/t/0001-l081.xml"));
    std::filesystem::remove(f.root / "mod/t");
    CHECK(f.list("mod") == before);
    CHECK(!x4::project_character(f.root / "mod", "hero"));
    const auto patch = x4::load_xml_file(f.root / "mod/libraries/character_macros.xml");
    CHECK_EQ(patch->select_nodes("/diff/*").size(), std::size_t(1));  // the modder's own change
}

TEST(face_shapes_through_gltf_and_names) {
    auto g = rig(kMixamo);
    auto& p = g.meshes[0].primitives[0];
    g.meshes[0].targets = {"eyeBlinkLeft", "eyeBlinkRight", "arm.emote_smile", "jawOpen", "tongueOut", "empty"};
    p.targets.resize(6);
    for (std::size_t k = 0; k < 5; ++k) {
        p.targets[k].vertices = {static_cast<std::uint32_t>(15 + (k == 1)), 17};  // on the head
        p.targets[k].positions = {0, -0.01f, 0, 0, 0, 0.02f};
        p.targets[k].normals = {0, 0.5f, 0, 0, 0, 0};
    }
    const auto read = x4::read_gltf(x4::write_glb(g));
    CHECK(read.meshes[0].targets == g.meshes[0].targets);
    const auto& t = read.meshes[0].primitives[0].targets;
    CHECK(t.size() == 6 && t[1].vertices == p.targets[1].vertices && t[1].positions == p.targets[1].positions && t[5].vertices.empty());

    x4::CharacterImportOptions o{.id = "face", .fit = false};
    o.shapes = {{"arm.emote_blink", 0, 1, 0}, {"arm.emote_smile", 0, 1, 0}, {"arm.emote_lf_brow_down", 0, 1, 0}, {"arm.phon_aa", 0, 1, 4}, {"arm.deform_chin", -1, 1, 0}};
    const auto r = x4::import_character(read, skeleton(), o);
    CHECK_EQ(r.shapes.size(), std::size_t(3));
    CHECK(r.unused_shapes == (std::vector<std::string>{"tongueOut", "empty"}));
    CHECK_EQ(r.actor.morphs.size(), std::size_t(1));
    const auto back = x4::read_xac(x4::write_xac(r.actor));
    const x4::XacMorphTarget *blink = nullptr, *sound = nullptr;
    for (auto& m : back.morphs[0].targets) (m.name == "arm.emote_blink" ? blink : m.name == "arm.phon_aa" ? sound : blink) = m.name == "arm.emote_smile" ? blink : &m;
    CHECK(blink && blink->deforms[0].vertices.size() == 3);  // both lids: two corners alone, the third by both
    CHECK(sound && sound->phonemes == 4);
    if (blink) {
        const auto& d = blink->deforms[0];
        CHECK(near(d.max, 0) && near(d.min, -4));   // cm, z turned round, left and right added up where both move a point
        CHECK(std::count(d.normals.begin(), d.normals.end(), std::uint8_t(125 + 64)) + std::count(d.normals.begin(), d.normals.end(), std::uint8_t(126 + 63)) >= 2);
    }
    // out again: the same moves within what 16 bits over the range hold
    const auto again = x4::read_gltf(x4::write_glb(x4::export_character(r.actor, {}, {})));
    CHECK_EQ(again.meshes[0].targets.size(), std::size_t(3));

    std::vector<std::size_t> unused;
    auto one = [&](std::vector<std::string> model, const char* game, std::uint32_t sounds = 0) {
        return x4::match_shapes(model, {{game, 0, 1, sounds}}, unused);
    };
    CHECK_EQ(one({"Fcl_EYE_Close"}, "Ter_m_cau.mt_blink").size(), std::size_t(1));
    CHECK_EQ(one({"vrc.v_aa"}, "te.phon_AA", 4).size(), std::size_t(1));
    CHECK_EQ(one({"mouthSmileLeft"}, "arm.emote_smile").size(), std::size_t(0));  // half a smile is none
    CHECK_EQ(one({"mouthSmileLeft", "mouthSmileRight"}, "arm.emote_rt_smile").at(0).from.at(0).first, std::size_t(1));
    CHECK_EQ(one({"ter_m_cau.mt_nose_size"}, "arm.emote_blink").at(0).game.min, -1.0f);  // a slider under the game's own name stays
}

TEST(levels_of_detail_keep_seams_and_weights) {
    // a bent sheet of 60 x 60 squares between two bones, its texture cut in the middle
    x4::GltfFile g = rig({{"Bip01 Pelvis", -1, 0, 94, 0}, {"Bip01 Head", 0, 0, 161, 0}});
    auto& p = g.meshes[0].primitives[0];
    p = {};
    p.influences = 4;
    for (int half = 0; half < 2; ++half)
        for (int y = 0; y <= 60; ++y)
            for (int x = 0; x <= 30; ++x) {
                const float u = float(x + half * 30) / 60, v = float(y) / 60;
                p.positions.insert(p.positions.end(), {u - 0.5f, 0.94f + v * 0.67f, 0.1f * std::sin(u * 3.14159f)});
                p.uvs.insert(p.uvs.end(), {half ? u + 3 : u, v});
                p.joints.insert(p.joints.end(), {0, 1, 0, 0});
                p.weights.insert(p.weights.end(), {1 - v, v, 0, 0});
            }
    for (std::uint32_t half = 0; half < 2; ++half)
        for (std::uint32_t y = 0; y < 60; ++y)
            for (std::uint32_t x = 0; x < 30; ++x) {
                const std::uint32_t a = half * 61 * 31 + y * 31 + x;
                p.indices.insert(p.indices.end(), {a, a + 1, a + 32, a, a + 32, a + 31});
            }
    const auto r = x4::import_character(g, skeleton(), {.id = "sheet", .fit = false});
    CHECK_EQ(r.triangles, std::size_t(7200));
    CHECK_EQ(r.lod_triangles.size(), std::size_t(3));
    CHECK_EQ(r.actor.lods.size(), std::size_t(3));
    std::size_t last = r.triangles;
    for (auto& l : r.actor.lods) {
        const auto a = x4::read_xac(l.file);
        const std::size_t now = a.meshes[0].index_count / 3;
        CHECK(now < last && now > 1000);
        last = now;
        CHECK(a.nodes.size() == r.actor.nodes.size() && a.materials.size() == r.actor.materials.size() && a.lods.empty());
        const auto pos = layer_floats(a.meshes[0], x4::kXacPosition), uv = layer_floats(a.meshes[0], x4::kXacUv);
        bool kept = true;
        for (auto& s : a.meshes[0].submeshes)  // no triangle reaches over the cut
            for (std::size_t i = 0; i + 2 < s.indices.size(); i += 3) {
                const auto of = [&](std::size_t k) { return uv[(s.vertex_start + s.indices[i + k]) * 2]; };
                kept &= std::max({of(0), of(1), of(2)}) - std::min({of(0), of(1), of(2)}) < 1;
            }
        CHECK(kept);
        for (auto& range : a.skins[0].range_table) {
            float sum = 0;
            for (std::uint32_t k = 0; k < range.count; ++k) sum += a.skins[0].table[range.first + k].weight;
            CHECK(near(sum, 1));
        }
    }
    CHECK(x4::import_character(rig(kMixamo), skeleton(), {.id = "small"}).actor.lods.empty());  // nothing to gain
}

TEST(character_parts_by_evidence) {
    Folder f;
    f.put("game/version.dat", "800");
    auto macro = [](const char* name, const char* head, const char* torso, const char* hair, const char* race = "argon") {
        return std::string("<macro name='") + name + "' class='npc'><component ref='comp'/><properties><identification race='" + race + "'/><models><model type='head' ref='" + head +
               "'/><model type='torso' ref='" + torso + "'/><model type='props2' animation='x' selection='random'><select index='1' weight='30' ref='" + hair +
               "'/><select index='2' weight='10' ref='none'/></model></models></properties></macro>";
    };
    f.put("src/m", "<macros>" + macro("a_macro", "h1", "t1", "x_hair_1") + macro("b_macro", "h1", "t2", "x_hair_2") + macro("c_macro", "h2", "t2", "x_hair_3") +
                   macro("d_macro", "h3", "t3", "x_hat_4", "split") + "<macro name='e_macro' ref='a_macro'><properties/></macro>" +
                   "<macro name='o_macro' class='npc'><component ref='other'/><properties><models><model type='head' ref='h9'/></models></properties></macro></macros>");
    f.put("src/c", "<components><component name='comp'/></components>");
    f.put("src/g", "<characters><character name='argon.pilot'/></characters>");
    f.put("src/l", "<materiallibrary/>");
    f.put("src/t", "<language id='44'/>");
    std::vector<x4::CatalogInput> in;
    for (auto& [path, name] : std::map<std::string, std::string>{{"libraries/character_macros.xml", "m"}, {"libraries/character_components.xml", "c"},
                                                                 {"libraries/charactergroups.xml", "g"}, {"libraries/material_library.xml", "l"}, {"t/0001-l044.xml", "t"}})
        in.push_back({path, f.root / "src" / name});
    x4::write_catalog(f.root / "game/01.cat", in);
    f.put("mod/content.xml", "<content id='mymod' version='100'/>");
    x4::GameFsOptions o;
    o.game = f.root / "game";
    const auto fs = x4::GameFs::open(o);
    o.extension_folders = {f.root / "mod"};
    auto documents = [&] {
        std::shared_ptr<const x4::GameFs> now = x4::GameFs::open(o);
        return x4::CharacterDocuments([&, now](const std::string& path, bool with) { return std::shared_ptr<const pugi::xml_document>((with ? *now : *fs).merge_xml(path).doc); });
    };
    constexpr const char* kMacros = "libraries/character_macros.xml";
    const auto game = documents()(kMacros, false);
    auto look = x4::character_look(*game, "E_macro");  // taken over from a_macro
    CHECK(look.size() == 3 && look[2].slot == "props2" && look[2].parts.size() == 2 && look[2].parts[0].weight == 30);

    std::map<std::string, x4::PartOffer::Proof> proof;
    for (auto& offer : x4::part_offers(*game, *game, "e_macro", look)) proof[offer.kind + " " + offer.ref] = offer.proof;
    CHECK(proof.at("torso t2") == x4::PartOffer::Proof::Together);     // b wears it with this head
    CHECK(proof.at("hair x_hair_2") == x4::PartOffer::Proof::Together);
    CHECK(proof.at("hair x_hair_3") == x4::PartOffer::Proof::Alike);
    CHECK(proof.at("head h2") == x4::PartOffer::Proof::Alike);
    CHECK(proof.at("headwear x_hat_4") == x4::PartOffer::Proof::Other);
    CHECK(!proof.contains("head h9"));                                 // another skeleton

    // one that took its look over gets a whole one; what is not touched keeps its attributes
    look[1].parts = {{"t2", 0}};
    look[2].parts[0].ref = "x_hair_2";
    look.push_back({"props", {{"x_glasses_1", 0}}});
    x4::write_project_files(*fs, f.root / "mod", x4::edit_character_look(documents(), "e_macro", &look));
    {
        const auto now = documents()(kMacros, true);
        CHECK(x4::same_look(x4::character_look(*now, "e_macro"), look));
        CHECK(x4::same_look(x4::character_look(*now, "a_macro"), x4::character_look(*game, "a_macro")));
        const auto hair = now->select_node("//macro[@name='e_macro']//model[@type='props2']").node();
        CHECK_EQ(std::string(hair.attribute("animation").value()), std::string("x"));
        CHECK_EQ(hair.select_nodes("select[@index]").size(), std::size_t(2));
    }
    // a variant of the changed one, in a group
    x4::ProjectCharacter mine;
    mine.place = {.id = "twin", .title = "Twin", .like = "e_macro", .groups = {"argon.pilot"}, .look = look};
    mine.place.look[0].parts[0].ref = "h2";
    x4::write_character(*fs, f.root / "mod", x4::place_character(documents(), "mymod", mine.place, x4::kEnglish), mine);
    {
        const auto now = documents()(kMacros, true);
        const auto twin = x4::read_character_macro(*now, "character_twin_macro");
        CHECK(twin && twin->base == "e_macro" && twin->component == "comp" && twin->race == "argon" && twin->models[0].refs[0] == "h2" && twin->models.size() == 4);
        const auto noted = x4::project_character(f.root / "mod", "twin");
        CHECK(noted && x4::same_look(noted->place.look, mine.place.look));
        CHECK(x4::same_look(x4::character_look(*now, "e_macro"), look));  // the original keeps its change
    }
    // each out again alone, then nothing is left
    x4::delete_character(*fs, f.root / "mod", x4::remove_character(documents(), "mymod", "twin", f.root / "mod"), "twin");
    CHECK(x4::same_look(x4::character_look(*documents()(kMacros, true), "e_macro"), look));
    x4::write_project_files(*fs, f.root / "mod", x4::edit_character_look(documents(), "e_macro", nullptr));
    CHECK(f.list("mod") == std::vector<std::string>{"mod/content.xml"} || f.list("mod") == (std::vector<std::string>{"mod/content.xml", "mod/libraries"}));
    // a variant of an imported one keeps the model when that is imported again, without its name now; the text goes, and it cannot be
    // removed below the variant
    {
        x4::ProjectCharacter hero, twin;
        hero.place = {.id = "hero", .title = "Hero", .like = "a_macro", .random_name = false};
        auto write = [&](const x4::ProjectCharacter& c) { x4::write_character(*fs, f.root / "mod", x4::place_character(documents(), "mymod", c.place, x4::kEnglish), c); };
        write(hero);
        CHECK_EQ(documents()("t/0001-l044.xml", true)->select_nodes("//t").size(), std::size_t(1));
        twin.place = {.id = "twin", .like = "character_hero_macro", .look = x4::character_look(*documents()(kMacros, true), "character_hero_macro")};
        write(twin);
        hero.place.random_name = true;
        write(hero);
        CHECK_EQ(documents()("t/0001-l044.xml", true)->select_nodes("//t").size(), std::size_t(0));
        const auto now = documents()(kMacros, true);
        CHECK(!!now->select_node("//macro[@name='character_twin_macro']/properties/models/model[contains(@ref, 'hero/hero')]"));
        CHECK(!!now->select_node("//macro[@name='character_hero_macro']/following-sibling::macro[@name='character_twin_macro']"));
        CHECK_THROWS(x4::remove_character(documents(), "mymod", "hero", f.root / "mod"));
        for (const std::string id : {"twin", "hero"}) x4::delete_character(*fs, f.root / "mod", x4::remove_character(documents(), "mymod", id, f.root / "mod"), id);
        CHECK(!documents()(kMacros, true)->select_node("//macro[starts-with(@name, 'character_')]"));
    }
    x4::CharacterLook empty;
    CHECK_THROWS(x4::set_character_look(pugi::xml_node(), empty));
}
