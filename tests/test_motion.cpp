// motions (.xsm / .xpm), clips, moving an animation onto another rig, and animations in a mod (docs/ANIMATIONS.md)
#include <cmath>
#include <map>

#include "check.h"
#include "x4/animation.h"
#include "x4/error.h"
#include "x4/motion.h"
#include "x4/xml.h"

namespace {

// a little biped: root, pelvis, spine, head, an arm and two legs (left-handed, cm, facing -z as the game's)
struct Joint { const char* name; int parent; float x, y, z; };
const Joint kJoints[] = {
    {"Bip01", -1, 0, 94, 0},          {"Bip01 Pelvis", 0, 0, 94, 0},     {"Bip01 Spine", 1, 0, 106, 0},
    {"Bip01 Neck", 2, 0, 150, 0},     {"Bip01 Head", 3, 0, 160, 0},      {"Bip01 HeadNub", 4, 0, 180, 0},
    {"Bip01 L UpperArm", 3, 15, 146, 0}, {"Bip01 L Forearm", 6, 40, 146, 0}, {"Bip01 L Hand", 7, 65, 146, 0},
    {"Bip01 L Thigh", 2, 10, 94, 0},  {"Bip01 L Calf", 9, 10, 50, 0},    {"Bip01 L Foot", 10, 10, 8, 0}, {"Bip01 L Toe0", 11, 10, 1, -12},
    {"Bip01 R Thigh", 2, -10, 94, 0}, {"Bip01 R Calf", 13, -10, 50, 0},  {"Bip01 R Foot", 14, -10, 8, 0}, {"Bip01 R Toe0", 15, -10, 1, -12},
};

x4::XacActor skeleton() {
    x4::XacActor a;
    for (auto& j : kJoints) {
        x4::XacNode n;
        n.name = j.name;
        n.parent = j.parent;
        n.position = {j.x, j.y, j.z};
        if (j.parent >= 0) {
            auto& p = kJoints[j.parent];
            n.position = {j.x - p.x, j.y - p.y, j.z - p.z};
        }
        a.nodes.push_back(n);
    }
    return a;
}

x4::Motion sample(bool packed) {
    x4::Motion m;
    m.source_app = "test";
    m.bones.resize(2);
    m.bones[0].name = "Bip01";
    m.bones[0].positions = {{{0, 94, 0}, 0}, {{0, 90, -20}, 0.5f}, {{0, 94, -40}, 1}};
    m.bones[0].pose_position = {0, 94, 0};
    m.bones[1].name = "Bip01 Head";
    m.bones[1].rotations = {{{0, 0, 0, 1}, 0}, {{0, 0.38268343f, 0, 0.92387953f}, 1}};
    x4::set_motion_chunks(m);
    if (!packed) m.chunks[1].version = 1;
    return m;
}

}  // namespace

TEST(motion_write_and_read) {
    for (bool packed : {true, false}) {
        const auto file = x4::write_motion(sample(packed));
        const auto m = x4::read_motion(file);
        CHECK_EQ(m.bones.size(), 2u);
        CHECK_EQ(m.bones[0].positions.size(), 3u);
        CHECK(std::abs(m.bones[1].rotations[1].value[1] - 0.38268343f) < 1e-4f);
        CHECK(std::abs(m.duration() - 1) < 1e-6f);
        CHECK(x4::write_motion(m) == file);  // byte for byte, whatever the chunk declared
        for (std::size_t cut : {std::size_t(3), std::size_t(20), file.size() / 2, file.size() - 1})
            CHECK_THROWS(x4::read_motion(std::span(file).first(cut)));
    }
    x4::Motion f;
    f.skeletal = false;
    f.morphs.push_back({"arm.emote_blink", 0, 0, 1, 0, {{0, 0, 0}, {0.2f, 65535, 0}}});
    x4::set_motion_chunks(f);
    const auto file = x4::write_motion(f);
    CHECK(file[1] == 'P');
    const auto back = x4::read_motion(file);
    CHECK_EQ(back.morphs.size(), 1u);
    CHECK_EQ(back.morphs[0].name, std::string("arm.emote_blink"));
    CHECK(std::abs(back.morphs[0].weight(back.morphs[0].keys[1]) - 1) < 1e-6f);
    auto bad = file;
    bad[0] = 'Y';
    CHECK_THROWS(x4::read_motion(bad));
}

TEST(motion_through_gltf_and_back) {
    const auto a = skeleton();
    const auto m = sample(true);
    const auto clip = x4::clip_of(m);
    // glTF's space: z mirrored, metres
    CHECK(std::abs(clip.bones[0].positions[5] - 0.2f) < 1e-6f);
    x4::GltfFile g;
    for (std::size_t i = 0; i < a.nodes.size(); ++i) {
        auto& n = g.nodes.emplace_back();
        n.name = a.nodes[i].name;
        n.parent = a.nodes[i].parent;
        n.translation = {a.nodes[i].position[0] * 0.01f, a.nodes[i].position[1] * 0.01f, a.nodes[i].position[2] * -0.01f};
        n.local[12] = n.translation[0], n.local[13] = n.translation[1], n.local[14] = n.translation[2];
    }
    CHECK_EQ(x4::add_clip(g, clip), 0u);
    const auto back = x4::import_clip(x4::read_gltf(x4::write_glb(g), true), a, {});
    CHECK(!back.fitted);
    const auto again = x4::clip_of(x4::read_motion(x4::write_motion(x4::skeletal_motion(back.clip, a))));
    const auto d = x4::compare_clips(clip, again);
    CHECK(d.turn < 0.01 && d.place < 0.001 && d.missing == 0);
}

TEST(motion_is_fitted_to_who_plays_it) {
    const auto a = skeleton();
    auto m = sample(true);
    m.bones[1].bind_position = {1, 2, 3};  // made on a body whose head sits there
    m.bones[1].pose_position = {1, 2, 4};
    const auto own = x4::clip_of(m), fitted = x4::clip_of(m, nullptr, &a);
    CHECK(own.bones[0].positions == fitted.bones[0].positions);  // the root goes its own way
    const auto head = std::find_if(a.nodes.begin(), a.nodes.end(), [](auto& n) { return n.name == "Bip01 Head"; });
    CHECK(std::abs(fitted.bones[1].positions[1] - head->position[1] * 0.01f) < 1e-6f);
    CHECK(std::abs(fitted.bones[1].positions[2] - (head->position[2] + 1) * -0.01f) < 1e-6f);
    CHECK(std::abs(own.bones[1].positions[1] - 0.02f) < 1e-6f);
}

TEST(sounds_of_speech_share_a_shape) {
    x4::XacActor head;
    auto& targets = head.morphs.emplace_back().targets;
    targets.emplace_back().name = "phon_aa", targets.back().phonemes = 3;
    targets.emplace_back().name = "blink";
    x4::Motion m;
    m.skeletal = false;
    m.morphs.push_back({"", 1, 0, 1, 0, {{0, 65535, 0}}});
    m.morphs.push_back({"", 2, 0, 1, 0, {{0, 0, 0}}});
    m.morphs.push_back({"phon_aa", 0, 0, 1, 0, {{0, 65535, 0}}});
    m.morphs.push_back({"blink", 0, 0, 1, 0, {{0, 65535, 0}}});
    const auto c = x4::clip_of(m, &head);
    CHECK_EQ(c.morphs.size(), 2u);
    for (auto& x : c.morphs) CHECK(std::abs(x.weights[0] - (x.morph == "blink" ? 1.0f : 0.5f)) < 1e-3f);
}

TEST(animation_of_another_rig) {
    // the same little body, 20 % larger, with other names, whose left arm swings down: it must swing down in the game, too,
    // and the feet, which stand still, must stay
    const auto a = skeleton();
    std::map<std::string, std::string> names{{"Bip01 Pelvis", "Hips"}, {"Bip01 Spine", "Spine"}, {"Bip01 Neck", "Neck"}, {"Bip01 Head", "Head"},
                                             {"Bip01 L UpperArm", "LeftArm"}, {"Bip01 L Forearm", "LeftForeArm"}, {"Bip01 L Hand", "LeftHand"},
                                             {"Bip01 L Thigh", "LeftUpLeg"}, {"Bip01 L Calf", "LeftLeg"}, {"Bip01 L Foot", "LeftFoot"}, {"Bip01 L Toe0", "LeftToeBase"},
                                             {"Bip01 R Thigh", "RightUpLeg"}, {"Bip01 R Calf", "RightLeg"}, {"Bip01 R Foot", "RightFoot"}, {"Bip01 R Toe0", "RightToeBase"}};
    x4::GltfFile g;
    std::map<std::string, int> at;
    for (auto& j : kJoints) {
        if (!names.contains(j.name)) continue;
        auto& n = g.nodes.emplace_back();
        n.name = "mixamorig:" + names[j.name];
        int up = j.parent;
        while (up >= 0 && !names.contains(kJoints[up].name)) up = kJoints[up].parent;
        n.parent = up < 0 ? -1 : at[kJoints[up].name];
        const float px = up < 0 ? 0 : kJoints[up].x, py = up < 0 ? 0 : kJoints[up].y, pz = up < 0 ? 0 : kJoints[up].z;
        n.translation = {(j.x - px) * 0.012f, (j.y - py) * 0.012f, (j.z - pz) * -0.012f};
        n.local[12] = n.translation[0], n.local[13] = n.translation[1], n.local[14] = n.translation[2];
        at[j.name] = static_cast<int>(g.nodes.size()) - 1;
    }
    // a quarter turn about z (forwards) brings the arm from out sideways to down
    g.clips.push_back({"swing", {{at["Bip01 L UpperArm"], x4::GltfChannel::Path::Rotation, {0, 1}, {0, 0, 0, 1, 0, 0, -0.70710678f, 0.70710678f}}}});
    const auto r = x4::import_clip(x4::read_gltf(x4::write_glb(g), true), a, {});
    CHECK(r.fitted);
    CHECK(std::abs(r.scale - 1 / 1.2f) < 0.01f);
    CHECK(r.slide < 0.01);
    const auto* arm = &r.clip.bones[0];
    for (auto& b : r.clip.bones)
        if (b.bone == "Bip01 L UpperArm") arm = &b;
    CHECK_EQ(arm->bone, std::string("Bip01 L UpperArm"));
    const std::size_t last = arm->rotation_times.size() - 1;
    // the arm pointed along +x; turned by the local rotation it must point along -y
    const float x = arm->rotations[last * 4], y = arm->rotations[last * 4 + 1], z = arm->rotations[last * 4 + 2], w = arm->rotations[last * 4 + 3];
    const float dx = 1 - 2 * (y * y + z * z), dy = 2 * (x * y + z * w);
    CHECK(std::abs(dx) < 0.02f && dy < -0.99f);

    // Split and Teladi: the flesh of the arm hangs on a helper beside the bone, which has to come along
    auto split = a;
    auto helper = *std::find_if(split.nodes.begin(), split.nodes.end(), [](auto& n) { return n.name == "Bip01 L UpperArm"; });
    helper.name = "Bip01 LUpArmTwist";
    split.nodes.push_back(helper);
    const auto with = x4::import_clip(x4::read_gltf(x4::write_glb(g), true), split, {});
    const x4::MotionClip::Bone* twist = nullptr;
    for (auto& b : with.clip.bones)
        if (b.bone == helper.name) twist = &b;
    CHECK(twist && twist->rotations.size() == arm->rotations.size());
    double off = 0;
    for (std::size_t i = 0; twist && i < twist->rotations.size(); ++i) off = std::max(off, std::abs(double(arm->rotations[i]) - twist->rotations[i]));
    CHECK(off < 1e-3);  // a swing without a turn about the arm: the same for both
}

TEST(clip_trim_loop_and_reduce) {
    auto c = x4::clip_of(sample(true));
    x4::trim_clip(c, 0.25f, 0.75f, 2);
    CHECK(std::abs(c.duration - 0.25f) < 1e-6f);
    CHECK(std::abs(c.bones[0].positions[1] - 0.92f) < 1e-5f);  // half way down at 0.25 s of the source
    CHECK_THROWS(x4::trim_clip(c, 0.2f, 0.1f, 1));
    auto l = x4::clip_of(sample(true));
    x4::loop_clip(l, 0.4f);
    const auto& head = l.bones[1];
    const std::size_t n = head.rotations.size();
    CHECK(std::abs(head.rotations[n - 2] - head.rotations[1]) < 1e-5f);  // it ends where it began
    x4::MotionClip still;
    still.duration = 1;
    still.bones.push_back({"Bip01 Head", {0, 0.5f, 1}, {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, {}, {}});
    x4::reduce_clip(still);
    CHECK_EQ(still.bones[0].rotation_times.size(), 1u);
}

TEST(animation_into_a_mod_and_out) {
    const char* components = R"(<components>
  <component name="c_male"><properties>
    <animations><animation name="walking01" ref="assets/characters/animations/anim_walk" /></animations>
    <sequences><sequence type="walking" behavior="generic"><transitions><transition start="standing" end="standing" animation="walking01" /></transitions></sequence></sequences>
    <emotions><emotion name="smile" ref="assets/characters/animations/emote_smile" /></emotions>
  </properties></component>
  <component name="c_female"><properties>
    <animations><animation name="walking01" ref="assets/characters/animations/anim_walk" /></animations>
  </properties></component>
</components>)";
    const char* macros = R"(<macros><macro name="m_male" class="npc"><component ref="c_male" /></macro></macros>)";
    std::map<std::pair<std::string, bool>, std::shared_ptr<const pugi::xml_document>> docs;
    docs[{"libraries/character_components.xml", false}] = x4::parse_xml(std::string_view(components), "c");
    docs[{"libraries/character_macros.xml", true}] = docs[{"libraries/character_macros.xml", false}] = x4::parse_xml(std::string_view(macros), "m");
    docs[{"libraries/character_components.xml", true}] = docs[{"libraries/character_components.xml", false}];
    const x4::CharacterDocuments source = [&](const std::string& p, bool with) { return docs.at({p, with}); };
    const auto game = x4::game_animations(*docs[{"libraries/character_components.xml", false}], [](const std::string& p) {
        return p == "assets/characters/animations/anim_walk.xsm" || p == "assets/characters/animations/emote_smile.xpm";
    });
    CHECK_EQ(game.size(), 2u);
    CHECK_EQ(game[0].group, std::string("walk"));
    CHECK_EQ(game[0].uses.size(), 2u);
    CHECK(game[1].face && game[1].group == "face");

    x4::ProjectAnimation a;
    a.id = "my_walk";
    a.like = "m_male";
    a.replace = {"assets/characters/animations/anim_walk.xsm"};
    a.name = "my_wave";
    auto files = x4::place_animation(source, "mod", a, {});
    const std::string placed = x4::to_string(*files["libraries/character_components.xml"]);
    std::size_t refs = 0;  // both kinds of character walk so, and the name of its own is one more
    for (auto at = placed.find("own/my_walk"); at != std::string::npos; at = placed.find("own/my_walk", at + 1)) ++refs;
    CHECK_EQ(refs, 3u);
    CHECK(placed.find("type=\"my_wave\"") != std::string::npos);
    CHECK(x4::animation_script(a).find("'my_wave'") != std::string::npos);
    // a second one may not replace the same
    x4::ProjectAnimation b = a;
    b.id = "other", b.name.clear();
    CHECK_THROWS(x4::place_animation(source, "mod", b, {a}));
    // out again: the game's own document
    docs[{"libraries/character_components.xml", true}] = std::shared_ptr<const pugi::xml_document>(std::move(files["libraries/character_components.xml"]));
    auto back = x4::remove_animation(source, "mod", "my_walk");
    CHECK(x4::xml_equal(back["libraries/character_components.xml"]->document_element(), docs[{"libraries/character_components.xml", false}]->document_element()));
    // the notes keep a recorded clip
    a.recorded = x4::clip_of(sample(true));
    const auto again = x4::animation_from_json(x4::animation_to_json(a));
    CHECK(again.recorded && again.recorded->bones.size() == 2 && again.replace == a.replace);
}
