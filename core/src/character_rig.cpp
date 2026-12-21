// A glTF model onto a game skeleton (x4/character.h): which bone is which, moving the model into the skeleton's pose, and
// the actor's vertex, weight and submesh tables. docs/CHARACTERS.md
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <set>
#include <tuple>
#include <unordered_map>

#include <meshoptimizer.h>

#include "x4/character.h"
#include "x4/entity.h"  // L()
#include "x4/error.h"

namespace x4 {
namespace {

struct V3 {
    double x = 0, y = 0, z = 0;
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(double s) const { return {x * s, y * s, z * s}; }
};
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(const V3& a) { return std::sqrt(dot(a, a)); }
V3 unit(const V3& a, const V3& other = {}) {
    const double l = length(a);
    return l > 1e-12 ? a * (1 / l) : other;
}

struct M3 {  // columns
    V3 c[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    V3 operator*(const V3& v) const { return c[0] * v.x + c[1] * v.y + c[2] * v.z; }
    M3 operator*(const M3& o) const { return {{*this * o.c[0], *this * o.c[1], *this * o.c[2]}}; }
    M3 transposed() const { return {{{c[0].x, c[1].x, c[2].x}, {c[0].y, c[1].y, c[2].y}, {c[0].z, c[1].z, c[2].z}}}; }
    double det() const { return dot(c[0], cross(c[1], c[2])); }
    M3 cofactor() const { return {{cross(c[1], c[2]), cross(c[2], c[0]), cross(c[0], c[1])}}; }  // det * inverse transposed
};

M3 rotation_between(const V3& from, const V3& to) {  // the shortest turn; both unit
    const V3 v = cross(from, to);
    const double c = dot(from, to);
    if (c < -0.999999) {  // opposite: half a turn around any axis across
        const V3 a = unit(cross(from, std::abs(from.x) < 0.9 ? V3{1, 0, 0} : V3{0, 1, 0}));
        return {{a * (2 * a.x) - V3{1, 0, 0}, a * (2 * a.y) - V3{0, 1, 0}, a * (2 * a.z) - V3{0, 0, 1}}};
    }
    const double k = 1 / (1 + c);
    return {{{1 - k * (v.y * v.y + v.z * v.z), k * v.x * v.y + v.z, k * v.x * v.z - v.y},
             {k * v.x * v.y - v.z, 1 - k * (v.x * v.x + v.z * v.z), k * v.y * v.z + v.x},
             {k * v.x * v.z + v.y, k * v.y * v.z - v.x, 1 - k * (v.x * v.x + v.y * v.y)}}};
}

// ---- names ----

// letters and digits only, lower case, without a rig's own prefix: "mixamorig:LeftArm" -> "leftarm",
// "DEF-upper_arm.L" -> "upperarml", "Bip001_L_Hand" -> "bip01lhand", "J_Bip_L_Hand" -> "lhand"
std::string plain_name(std::string_view name) {
    if (auto c = name.rfind(':'); c != name.npos) name.remove_prefix(c + 1);
    std::string s;
    for (char ch : name)
        if (std::isalnum(static_cast<unsigned char>(ch))) s += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    auto strip = [&](std::string_view p) {
        const bool yes = s.size() > p.size() && s.starts_with(p);
        if (yes) s.erase(0, p.size());
        return yes;
    };
    if (strip("mixamorig"))
        while (s.size() > 1 && std::isdigit(static_cast<unsigned char>(s[0]))) s.erase(0, 1);
    if (name.starts_with("DEF-")) strip("def");
    if (!strip("jbipc")) strip("jbip");
    strip("ccbase");
    strip("valvebiped");
    if (s.starts_with("bip001")) s.erase(3, 1);
    return s;
}

// a name's side and the rest: "leftarm" and "upperarml" -> 'l' + "arm" / "upperarm"
std::vector<std::pair<char, std::string>> sided(const std::string& s) {
    std::vector<std::pair<char, std::string>> out;
    auto pre = [&](std::string_view p, char side) {
        if (s.size() > p.size() + 2 && s.starts_with(p)) out.push_back({side, s.substr(p.size())});
    };
    auto post = [&](std::string_view p, char side) {
        if (s.size() > p.size() + 2 && s.ends_with(p)) out.push_back({side, s.substr(0, s.size() - p.size())});
    };
    pre("left", 'l');
    pre("right", 'r');
    post("left", 'l');
    post("right", 'r');
    pre("l", 'l');
    pre("r", 'r');
    post("l", 'l');
    post("r", 'r');
    return out;
}

// what other rigs call a bone of one side -> the game's name for it, without "Bip01 L "
const std::map<std::string, std::string>& limb_names() {
    static const auto table = [] {
        std::map<std::string, std::string> t;
        auto add = [&](const char* game, std::initializer_list<const char*> names) {
            for (auto n : names) t.emplace(n, game);
        };
        add("Clavicle", {"shoulder", "clavicle", "collar", "collarbone"});
        add("UpperArm", {"arm", "upperarm", "uparm"});
        add("Forearm", {"forearm", "lowerarm", "lowarm"});
        add("Hand", {"hand", "wrist"});
        add("Thigh", {"upleg", "upperleg", "thigh"});
        add("Calf", {"leg", "lowerleg", "calf", "shin"});
        add("Foot", {"foot", "ankle"});
        add("Toe0", {"toebase", "toe", "toes", "ball", "toe0"});
        add("Toe0Nub", {"toeend"});
        const char* fingers[5][2] = {{"thumb", "thumb"}, {"index", "pointer"}, {"middle", "mid"}, {"ring", "ring"}, {"pinky", "little"}};
        const char* joints[3] = {"proximal", "intermediate", "distal"};
        for (int f = 0; f < 5; ++f)
            for (std::string n : fingers[f]) {
                for (int k = 1; k <= 4; ++k) {
                    // the game's finger: Finger1, Finger11, Finger12 and an end point Finger1Nub
                    const std::string game = std::format("Finger{}{}", f, k == 1 ? "" : k == 4 ? "Nub" : std::to_string(k - 1));
                    for (std::string form : {n, "hand" + n, "f" + n, n + "finger"})
                        for (std::string digits : {std::to_string(k), "0" + std::to_string(k)}) t.emplace(form + digits, game);
                    if (k < 4) t.emplace(n + joints[k - 1], game);
                }
            }
        t.emplace("thumbmetacarpal", "Finger0");
        return t;
    }();
    return table;
}

// the source node for each game bone name a known rig has, besides equal names. `out` starts with those already matched:
// once the pelvis is named, the spine above it is found by itself
std::map<std::string, std::size_t> known_rig(const GltfFile& g, std::map<std::string, std::size_t> out) {
    std::map<std::string, std::size_t> by_name;
    for (std::size_t i = 0; i < g.nodes.size(); ++i)
        if (g.nodes[i].mesh < 0) by_name.emplace(plain_name(g.nodes[i].name), i);
    auto first = [&](const char* game, std::initializer_list<const char*> names) {
        for (auto n : names)
            if (auto it = by_name.find(n); it != by_name.end()) {
                out.emplace(game, it->second);
                return true;
            }
        return false;
    };
    const bool rigify = by_name.contains("spine006") && !by_name.contains("head");
    if (rigify) {  // one chain "spine", "spine.001" ... "spine.006" from pelvis to head
        first("Bip01 Pelvis", {"spine"});
        first("Bip01 Neck", {"spine004"});
        first("Bip01 Head", {"spine006"});
    } else {
        first("Bip01 Pelvis", {"hips", "pelvis", "hip"});
        first("Bip01 Neck", {"neck", "neck01", "neck1", "necklower"});
        first("Bip01 Head", {"head"});
        first("Bip01 HeadNub", {"headtopend", "headend", "headtop"});
    }
    // whatever is between pelvis and neck is the spine, however many bones it has; the game has three
    if (auto p = out.find("Bip01 Pelvis"), n = out.contains("Bip01 Neck") ? out.find("Bip01 Neck") : out.find("Bip01 Head");
        p != out.end() && n != out.end()) {
        std::vector<std::size_t> chain;
        int i = g.nodes[n->second].parent;
        while (i >= 0 && static_cast<std::size_t>(i) != p->second) {
            chain.insert(chain.begin(), static_cast<std::size_t>(i));
            i = g.nodes[static_cast<std::size_t>(i)].parent;
        }
        const char* game[3] = {"Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2"};
        if (i >= 0 && !chain.empty()) {
            if (chain.size() == 1) out.emplace(game[1], chain[0]);
            else
                for (std::size_t k = 0; k < 3; ++k)
                    if (chain.size() > 2 || k != 1) out.emplace(game[k], chain[k * (chain.size() - 1) / 2]);
        }
    }
    for (std::size_t i = 0; i < g.nodes.size(); ++i) {
        if (g.nodes[i].mesh >= 0) continue;
        for (auto& [side, rest] : sided(plain_name(g.nodes[i].name)))
            if (auto it = limb_names().find(rest); it != limb_names().end()) {
                out.emplace(std::format("Bip01 {} {}", side == 'l' ? 'L' : 'R', it->second), i);
                break;
            }
    }
    return out;
}

// where a bone points, and what tells its twist: the first of these the model has, too
struct Aim {
    std::vector<const char*> at;
    const char *side_from = nullptr, *side_to = nullptr;
};
std::optional<Aim> aim_of(const std::string& bone) {
    static const std::map<std::string, Aim> fixed{
        {"bip01 pelvis", {{"bip01 spine", "bip01 spine1", "bip01 spine2", "bip01 neck", "bip01 head"}, "bip01 r thigh", "bip01 l thigh"}},
        {"bip01 spine", {{"bip01 spine1", "bip01 spine2", "bip01 neck", "bip01 head"}}},
        {"bip01 spine1", {{"bip01 spine2", "bip01 neck", "bip01 head"}}},
        {"bip01 spine2", {{"bip01 neck", "bip01 head"}, "bip01 r upperarm", "bip01 l upperarm"}},
        {"bip01 neck", {{"bip01 head"}}},
        {"bip01 head", {{"bip01 headnub"}}},
    };
    if (auto it = fixed.find(bone); it != fixed.end()) return it->second;
    for (int s = 0; s < 2; ++s) {
        const std::string side = s ? "bip01 r " : "bip01 l ";
        if (!bone.starts_with(side)) continue;
        static const std::map<std::string, std::array<Aim, 2>> limbs = [] {
            std::map<std::string, std::array<Aim, 2>> t;
            t["clavicle"] = {Aim{{"bip01 l upperarm"}}, Aim{{"bip01 r upperarm"}}};
            t["upperarm"] = {Aim{{"bip01 l forearm", "bip01 l hand"}}, Aim{{"bip01 r forearm", "bip01 r hand"}}};
            t["forearm"] = {Aim{{"bip01 l hand"}}, Aim{{"bip01 r hand"}}};
            t["hand"] = {Aim{{"bip01 l finger2", "bip01 l finger1"}, "bip01 l finger4", "bip01 l finger1"},
                         Aim{{"bip01 r finger2", "bip01 r finger1"}, "bip01 r finger4", "bip01 r finger1"}};
            t["thigh"] = {Aim{{"bip01 l calf", "bip01 l foot"}}, Aim{{"bip01 r calf", "bip01 r foot"}}};
            t["calf"] = {Aim{{"bip01 l foot"}}, Aim{{"bip01 r foot"}}};
            t["foot"] = {Aim{{"bip01 l toe0"}}, Aim{{"bip01 r toe0"}}};
            t["toe0"] = {Aim{{"bip01 l toe0nub"}}, Aim{{"bip01 r toe0nub"}}};
            return t;
        }();
        if (auto it = limbs.find(bone.substr(8)); it != limbs.end()) return it->second[static_cast<std::size_t>(s)];
    }
    return std::nullopt;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ---- the model in the game's space: centimetres, z negated (glTF is right-handed, actors are not) ----

struct Vertex {
    V3 p, n;
    std::array<float, 4> t{};  // tangent, w: side of the bitangent; all 0: to be worked out
    float u = 0, v = 0;
    std::array<std::pair<std::uint32_t, float>, kActorInfluences> w{};  // skeleton node, weight; by falling weight
    std::uint32_t influences = 0;
    std::uint32_t source = 0;  // its number in Part::vertices as read, by which shapes know it
};

struct Delta {  // what a face shape does to a vertex
    std::uint32_t vertex = 0;
    V3 p, n, t;
};

struct Part {  // one material's triangles
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::map<std::size_t, std::vector<Delta>> shapes;  // by CharacterImport::model_shapes; vertices rise
};

V3 to_game(const V3& p) { return {p.x * 100, p.y * 100, p.z * -100}; }

M3 linear(const GltfMatrix& m) { return {{{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}}}; }
V3 offset(const GltfMatrix& m) { return {m[12], m[13], m[14]}; }

// how each game bone's surroundings move from the model's pose to the game's
struct Move {
    V3 from, to;
    M3 turn;           // rotation
    M3 linear_part;    // rotation * scale: for positions
    M3 normal_part;    // its inverse transposed (up to length): for normals
};

}  // namespace

const char* const kNoWeights = L("The model is not connected to a skeleton: %1 has no bone weights. Bind it to an armature, or say which bone carries it.");

const char* to_string(BoneMatch::How how) {
    switch (how) {
    case BoneMatch::How::Given: return "given";
    case BoneMatch::How::Same: return "same name";
    case BoneMatch::How::Known: return "known name";
    case BoneMatch::How::Parent: return "with its parent";
    default: return "with the root";
    }
}

CharacterImport import_character(const GltfFile& model, const XacActor& skeleton, const CharacterImportOptions& opt) {
    CharacterImport out;
    out.notes = model.notes;
    if (skeleton.nodes.empty()) throw Error("the skeleton file has no bones");

    // ---- the skeleton: every tree a game mesh is weighted to; the other trees hold mesh objects ----
    const auto game_global = xac_global(skeleton);
    const auto root = xac_roots(skeleton);
    std::set<std::uint32_t> trees;
    for (auto& s : skeleton.skins)
        for (auto& w : s.table)
            if (w.weight > 0) trees.insert(root[w.bone]);
    std::vector<int> renumber(skeleton.nodes.size(), -1);
    XacActor& actor = out.actor;
    std::vector<V3> game_pos;  // per new node
    std::vector<M3> game_axes;
    for (std::size_t i = 0; i < skeleton.nodes.size(); ++i) {
        // look-at targets stand beside the skeleton, not in it
        const bool target = lower(skeleton.nodes[root[i]].name).find("target") != std::string::npos;
        if (!trees.empty() && !trees.contains(root[i]) && !target) continue;
        renumber[i] = static_cast<int>(actor.nodes.size());
        XacNode n = skeleton.nodes[i];
        n.obb = XacNode{}.obb;  // boxes of the old meshes
        actor.nodes.push_back(std::move(n));
        auto& m = game_global[i];
        game_pos.push_back({m[12], m[13], m[14]});
        game_axes.push_back({{{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}}});
    }
    if (actor.nodes.empty()) throw Error("the skeleton file has no bones");
    for (auto& n : actor.nodes)
        if (n.parent >= 0) n.parent = renumber[static_cast<std::size_t>(n.parent)];
    std::map<std::string, std::uint32_t> game_bone, game_plain;
    for (std::size_t i = 0; i < actor.nodes.size(); ++i) {
        game_bone.emplace(lower(actor.nodes[i].name), static_cast<std::uint32_t>(i));
        game_plain.emplace(plain_name(actor.nodes[i].name), static_cast<std::uint32_t>(i));
    }
    const std::uint32_t game_root = 0;  // parents come first in every game file; the first node is the skeleton's root
    auto find_game = [&](const std::string& name) -> std::optional<std::uint32_t> {
        auto it = game_bone.find(lower(name));
        return it == game_bone.end() ? std::nullopt : std::optional(it->second);
    };

    // ---- which bone is which ----
    const auto global = gltf_global(model);
    std::vector<int> match(model.nodes.size(), -1);
    std::vector<BoneMatch::How> how(model.nodes.size(), BoneMatch::How::Root);
    std::vector<int> joint_of(actor.nodes.size(), -1);  // game bone -> the model's joint for it
    auto pair = [&](std::size_t source, std::uint32_t target, BoneMatch::How h) {
        if (match[source] >= 0) return;
        match[source] = static_cast<int>(target);
        how[source] = h;
        if (joint_of[target] < 0) joint_of[target] = static_cast<int>(source);
    };
    for (auto& [from, to] : opt.bones) {
        const auto target = find_game(to);
        if (!target) throw MessageError({L("The game's skeleton has no bone %1."), {to}});
        bool found = false;
        for (std::size_t i = 0; i < model.nodes.size(); ++i)
            if (lower(model.nodes[i].name) == lower(from)) pair(i, *target, BoneMatch::How::Given), found = true;
        if (!found) throw MessageError({L("The model has no bone %1."), {from}});
    }
    for (std::size_t i = 0; i < model.nodes.size(); ++i)
        if (model.nodes[i].mesh < 0)
            if (auto t = find_game(model.nodes[i].name)) pair(i, *t, BoneMatch::How::Same);
    for (std::size_t i = 0; i < model.nodes.size(); ++i)  // "Bip001 L Hand", "Bip01_L_Hand"
        if (auto it = game_plain.find(plain_name(model.nodes[i].name)); model.nodes[i].mesh < 0 && it != game_plain.end())
            if (joint_of[it->second] < 0) pair(i, it->second, BoneMatch::How::Same);
    std::map<std::string, std::size_t> matched;
    for (std::size_t b = 0; b < joint_of.size(); ++b)
        if (joint_of[b] >= 0) matched.emplace(actor.nodes[b].name, static_cast<std::size_t>(joint_of[b]));
    for (auto& [name, source] : known_rig(model, std::move(matched)))
        if (auto t = find_game(name); t && joint_of[*t] < 0) pair(source, *t, BoneMatch::How::Known);
    const bool any_match = std::any_of(match.begin(), match.end(), [](int m) { return m >= 0; });
    // the rest follow the nearest matched bone above them
    auto resolve = [&](std::size_t node) -> std::uint32_t {
        int i = static_cast<int>(node);
        while (i >= 0 && match[static_cast<std::size_t>(i)] < 0) i = model.nodes[static_cast<std::size_t>(i)].parent;
        const auto target = i >= 0 ? static_cast<std::uint32_t>(match[static_cast<std::size_t>(i)]) : game_root;
        const bool parent = i >= 0 && how[static_cast<std::size_t>(i)] != BoneMatch::How::Root;
        for (int k = static_cast<int>(node); k != i && k >= 0; k = model.nodes[static_cast<std::size_t>(k)].parent) {
            match[static_cast<std::size_t>(k)] = static_cast<int>(target);
            how[static_cast<std::size_t>(k)] = parent ? BoneMatch::How::Parent : BoneMatch::How::Root;
        }
        return target;
    };

    // ---- vertices ----
    std::vector<char> is_joint(model.nodes.size(), 0);
    for (auto& s : model.skins)
        for (auto j : s.joints) is_joint[j] = 1;
    std::map<int, Part> parts;  // by the model's material
    std::vector<std::size_t> weighted(model.nodes.size(), 0);
    std::size_t weightless = 0, cut = 0, without_uv = 0;
    std::map<std::string, std::size_t> shape_number;  // several meshes of one head share their shapes
    std::vector<std::string> loose;
    for (std::size_t node = 0; node < model.nodes.size(); ++node) {
        const GltfNode& n = model.nodes[node];
        if (n.mesh < 0) continue;
        const GltfMesh& mesh = model.meshes[static_cast<std::size_t>(n.mesh)];
        std::vector<std::size_t> shape_of;
        for (auto& t : mesh.targets) {
            auto [it, fresh] = shape_number.emplace(t, out.model_shapes.size());
            if (fresh) out.model_shapes.push_back(t);
            shape_of.push_back(it->second);
        }
        const GltfSkin* skin = n.skin >= 0 ? &model.skins[static_cast<std::size_t>(n.skin)] : nullptr;
        std::vector<GltfMatrix> joint;
        if (skin)
            for (std::size_t j = 0; j < skin->joints.size(); ++j)
                joint.push_back(gltf_mul(global[skin->joints[j]], skin->inverse_bind[j]));
        // a mesh without weights hangs on the bone above it (a helmet on the head bone)
        std::optional<std::uint32_t> rigid;
        int rigid_source = -1;
        for (int i = static_cast<int>(node); i >= 0; i = model.nodes[static_cast<std::size_t>(i)].parent)
            if (is_joint[static_cast<std::size_t>(i)] || match[static_cast<std::size_t>(i)] >= 0) {
                rigid_source = i;
                break;
            }
        if (rigid_source < 0 && !opt.rigid_bone.empty()) {
            rigid = find_game(opt.rigid_bone);
            if (!rigid) throw MessageError({L("The game's skeleton has no bone %1."), {opt.rigid_bone}});
        }
        for (auto& p : mesh.primitives) {
            const bool skinned = skin && p.influences;
            if (!skinned && rigid_source < 0 && !rigid) {
                loose.push_back(n.name.empty() ? mesh.name : n.name);
                continue;
            }
            Part& part = parts[p.material];
            const std::uint32_t base = static_cast<std::uint32_t>(part.vertices.size());
            const std::size_t count = p.vertex_count();
            if (part.vertices.size() + count > 8'000'000) throw Error("the model has too many vertices");
            part.vertices.reserve(part.vertices.size() + count);
            without_uv += p.uvs.empty();
            bool mirrored = false;
            std::vector<std::size_t> next(p.targets.size(), 0);  // the targets' entries rise with the vertices
            for (std::size_t i = 0; i < count; ++i) {
                Vertex v;
                v.source = base + static_cast<std::uint32_t>(i);
                const V3 sp{p.positions[i * 3], p.positions[i * 3 + 1], p.positions[i * 3 + 2]};
                const V3 sn = p.normals.empty() ? V3{} : V3{p.normals[i * 3], p.normals[i * 3 + 1], p.normals[i * 3 + 2]};
                M3 l{{{}, {}, {}}};
                V3 o;
                std::vector<std::pair<std::uint32_t, double>> w;
                double sum = 0;
                if (skinned) {
                    for (std::uint32_t k = 0; k < p.influences; ++k) {
                        const double weight = p.weights[i * p.influences + k];
                        if (weight <= 1e-5) continue;
                        const std::size_t j = p.joints[i * p.influences + k];
                        const M3 m = linear(joint[j]);
                        for (int c = 0; c < 3; ++c) l.c[c] = l.c[c] + m.c[c] * weight;
                        o = o + offset(joint[j]) * weight;
                        sum += weight;
                        const std::uint32_t target = resolve(skin->joints[j]);
                        ++weighted[skin->joints[j]];
                        auto same = std::find_if(w.begin(), w.end(), [&](auto& x) { return x.first == target; });
                        if (same == w.end()) w.push_back({target, weight});
                        else same->second += weight;
                    }
                }
                if (sum > 0) {
                    for (auto& c : l.c) c = c * (1 / sum);
                    o = o * (1 / sum);
                } else {
                    weightless += skinned;
                    const GltfMatrix m = skinned && !joint.empty() ? joint[0] : global[node];
                    l = linear(m);
                    o = offset(m);
                    std::uint32_t target = game_root;
                    if (rigid_source >= 0) {
                        target = resolve(static_cast<std::size_t>(rigid_source));
                        ++weighted[static_cast<std::size_t>(rigid_source)];
                    } else if (rigid) {
                        target = *rigid;
                    }
                    w = {{target, 1}};
                }
                std::stable_sort(w.begin(), w.end(), [](auto& a, auto& b) { return a.second > b.second; });
                if (w.size() > kActorInfluences) {
                    ++cut;
                    w.resize(kActorInfluences);
                }
                sum = 0;
                for (auto& x : w) sum += x.second;
                for (std::size_t k = 0; k < w.size(); ++k) v.w[k] = {w[k].first, static_cast<float>(w[k].second / sum)};
                v.influences = static_cast<std::uint32_t>(w.size());

                const double det = l.det();
                if (i == 0) mirrored = det < 0;
                v.p = to_game(l * sp + o);
                V3 nn = unit(l.cofactor() * sn * (det < 0 ? -1.0 : 1.0));
                v.n = {nn.x, nn.y, -nn.z};
                if (!p.tangents.empty() && !p.uvs.empty()) {
                    const V3 t = unit(l * V3{p.tangents[i * 4], p.tangents[i * 4 + 1], p.tangents[i * 4 + 2]});
                    // mirroring z turns the bitangent of the file (up the picture) into minus the game's (down it), and
                    // the cross product with it: the sign stays
                    v.t = {static_cast<float>(t.x), static_cast<float>(t.y), static_cast<float>(-t.z),
                           (p.tangents[i * 4 + 3] < 0 ? -1.0f : 1.0f) * (det < 0 ? -1.0f : 1.0f)};
                }
                if (!p.uvs.empty()) v.u = p.uvs[i * 2], v.v = p.uvs[i * 2 + 1];
                if (!std::isfinite(v.p.x + v.p.y + v.p.z)) throw Error("the model has a vertex at infinity");
                for (std::size_t k = 0; k < p.targets.size(); ++k) {
                    const GltfTarget& t = p.targets[k];
                    if (next[k] >= t.vertices.size() || t.vertices[next[k]] != i) continue;
                    const std::size_t at = next[k]++ * 3;
                    Delta d;
                    d.vertex = v.source;
                    d.p = to_game(l * V3{t.positions[at], t.positions[at + 1], t.positions[at + 2]});
                    if (!t.normals.empty()) {
                        // the change as it stands, in the length of the vertex' own normal: the two need not add up to 1
                        const double own = length(l.cofactor() * sn);
                        const V3 turned = l.cofactor() * V3{t.normals[at], t.normals[at + 1], t.normals[at + 2]} * (own > 1e-12 ? (det < 0 ? -1.0 : 1.0) / own : 0.0);
                        d.n = {turned.x, turned.y, -turned.z};
                    }
                    if (!t.tangents.empty() && v.t[3] != 0) {
                        const double own = length(l * V3{p.tangents[i * 4], p.tangents[i * 4 + 1], p.tangents[i * 4 + 2]});
                        const V3 turned = l * V3{t.tangents[at], t.tangents[at + 1], t.tangents[at + 2]} * (own > 1e-12 ? 1 / own : 0.0);
                        d.t = {turned.x, turned.y, -turned.z};
                    }
                    if (!std::isfinite(d.p.x + d.p.y + d.p.z)) throw Error("the model has a vertex at infinity");
                    part.shapes[shape_of[k]].push_back(d);
                }
                part.vertices.push_back(v);
            }
            for (std::size_t i = 0; i + 2 < p.indices.size(); i += 3) {
                // z is mirrored, so the order of a triangle's corners turns round (once more under a mirrored node)
                const std::uint32_t a = base + p.indices[i], b = base + p.indices[i + 1], c = base + p.indices[i + 2];
                if (mirrored) part.indices.insert(part.indices.end(), {a, b, c});
                else part.indices.insert(part.indices.end(), {a, c, b});
            }
        }
    }
    if (parts.empty()) {
        if (loose.empty()) throw MessageError({L("The model has no triangles."), {}});
        throw MessageError({kNoWeights, {loose.front()}});
    }
    if (!any_match && opt.rigid_bone.empty() && !opt.report)
        throw MessageError({L("No bone of the model has a name X4Kit knows: say which bone is which."), {}});

    // ---- how far the pose is off, and moving it ----
    std::vector<V3> joint_pos(actor.nodes.size());
    for (std::size_t b = 0; b < actor.nodes.size(); ++b)
        if (joint_of[b] >= 0) joint_pos[b] = to_game(offset(global[static_cast<std::size_t>(joint_of[b])]));
    double worst = 0;
    std::string worst_bone;
    for (std::size_t i = 0; i < model.nodes.size(); ++i) {
        if (!weighted[i]) continue;
        BoneMatch b{model.nodes[i].name, actor.nodes[static_cast<std::size_t>(match[i])].name, how[i], weighted[i], 0};
        const auto t = static_cast<std::size_t>(match[i]);
        if (joint_of[t] == static_cast<int>(i)) {
            b.moved = static_cast<float>(length(joint_pos[t] - game_pos[t]));
            if (b.moved > worst) worst = b.moved, worst_bone = b.target;
        }
        out.bones.push_back(std::move(b));
    }
    // one shared name ("root") is no match: the whole model would hang on that bone
    const auto direct = std::count_if(out.bones.begin(), out.bones.end(), [](auto& b) { return b.how < BoneMatch::How::Parent; });
    if (static_cast<std::size_t>(direct) * 4 < out.bones.size() && opt.bones.empty() && !opt.report)
        throw MessageError({L("Only %1 of the model's %2 bones are in this skeleton: choose another one, or say which bone is which."),
                            {std::to_string(direct), std::to_string(out.bones.size())}});
    std::vector<Move> moves(actor.nodes.size());
    for (std::size_t b = 0; b < moves.size(); ++b) moves[b].linear_part = moves[b].normal_part = moves[b].turn;
    if (worst > 0.1 && !opt.fit)
        out.notes.push_back({L("The model's joints are up to %1 cm from the game's (%2). It was left as it is, so it will bend in the wrong places."),
                             {std::format("{:.1f}", worst), worst_bone}});
    if (worst > 0.1 && opt.fit) {
        out.fitted = true;
        auto mapped = [&](const char* name) -> int {
            auto t = find_game(name);
            return t && joint_of[*t] >= 0 ? static_cast<int>(*t) : -1;
        };
        // where each bone points, in the model and in the game
        std::vector<int> aim(actor.nodes.size(), -1);
        double source_sum = 0, game_sum = 0;
        for (std::size_t b = 0; b < aim.size(); ++b) {
            if (joint_of[b] < 0) continue;
            const std::string name = lower(actor.nodes[b].name);
            if (auto a = aim_of(name)) {
                for (auto n : a->at)
                    if (aim[b] < 0) aim[b] = mapped(n);
            } else {  // a finger, or a skeleton with other names: its only matched child
                int children = 0;
                for (std::size_t c = 0; c < aim.size(); ++c)
                    if (actor.nodes[c].parent == static_cast<int>(b) && joint_of[c] >= 0) aim[b] = static_cast<int>(c), ++children;
                if (children != 1) aim[b] = -1;
            }
            if (aim[b] >= 0) {
                const auto a = static_cast<std::size_t>(aim[b]);
                source_sum += length(joint_pos[a] - joint_pos[b]);
                game_sum += length(game_pos[a] - game_pos[b]);
            }
        }
        const double scale = source_sum > 1e-6 && game_sum > 1e-6 ? game_sum / source_sum : 1;
        out.scale = static_cast<float>(scale);
        std::vector<std::string> stretched;
        // parents first, so that a bone starts from its parent's turn; what is not matched takes its parent's move whole
        const auto pelvis = find_game("Bip01 Pelvis");
        for (const std::uint32_t b : xac_order(actor)) {
            const std::string name = lower(actor.nodes[b].name);
            int up = actor.nodes[b].parent;
            // 3ds Max's biped hangs the thighs on the lowest spine bone, below the pelvis; they turn with the pelvis
            if (name.ends_with(" thigh") && pelvis && up >= 0 && actor.nodes[static_cast<std::size_t>(up)].parent == static_cast<int>(*pelvis))
                up = static_cast<int>(*pelvis);
            Move m = up >= 0 ? moves[static_cast<std::size_t>(up)] : Move{};
            if (up < 0) m.linear_part = {{{scale, 0, 0}, {0, scale, 0}, {0, 0, scale}}};
            if (joint_of[b] < 0) {
                moves[b] = m;
                continue;
            }
            m.from = joint_pos[b];
            m.to = game_pos[b];
            double along = scale;
            V3 axis;
            if (aim[b] >= 0) {
                const auto a = static_cast<std::size_t>(aim[b]);
                const V3 ds = joint_pos[a] - joint_pos[b], dt = game_pos[a] - game_pos[b];
                if (length(ds) > 0.01 && length(dt) > 0.01) {
                    axis = unit(ds);
                    const V3 to = unit(dt);
                    bool framed = false;
                    if (auto spec = aim_of(name); spec && spec->side_from) {
                        const int f = mapped(spec->side_from), t = mapped(spec->side_to);
                        if (f >= 0 && t >= 0) {
                            auto frame = [](const V3& aim_dir, const V3& side) {
                                const V3 s = unit(side - aim_dir * dot(side, aim_dir));
                                return M3{{aim_dir, s, cross(aim_dir, s)}};
                            };
                            const V3 ss = joint_pos[static_cast<std::size_t>(t)] - joint_pos[static_cast<std::size_t>(f)];
                            const V3 st = game_pos[static_cast<std::size_t>(t)] - game_pos[static_cast<std::size_t>(f)];
                            const M3 a_ = frame(axis, ss), b_ = frame(to, st);
                            if (a_.det() > 0.5 && b_.det() > 0.5) m.turn = b_ * a_.transposed(), framed = true;
                        }
                    }
                    if (!framed) m.turn = rotation_between(unit(m.turn * axis), to) * m.turn;
                    // a head keeps its shape; the other bones are brought to the game's length
                    if (!name.ends_with("head")) along = length(dt) / length(ds);
                    if (along < scale * 0.6 || along > scale * 1.67)
                        stretched.push_back(std::format("{} x{:.2f}", actor.nodes[b].name, along / scale));
                    along = std::clamp(along, scale * 0.25, scale * 4);
                }
            }
            // scale * identity, but `along` in the bone's direction
            M3 s;
            for (int c = 0; c < 3; ++c) {
                const double d = c == 0 ? axis.x : c == 1 ? axis.y : axis.z;
                s.c[c] = s.c[c] * scale + axis * ((along - scale) * d);
            }
            m.linear_part = m.turn * s;
            m.normal_part = m.linear_part.cofactor();
            moves[b] = m;
        }
        // above the first matched bone (3ds Max's root over the pelvis): with that bone
        const int hips = joint_of[game_root] >= 0 ? static_cast<int>(game_root) : mapped("Bip01 Pelvis");
        std::vector<char> above(actor.nodes.size(), 0);
        if (hips >= 0)
            for (const std::uint32_t b : xac_order(actor)) {
                const int up = actor.nodes[b].parent;
                above[b] = joint_of[b] < 0 && (up < 0 || above[static_cast<std::size_t>(up)]);
                if (above[b]) moves[b] = moves[static_cast<std::size_t>(hips)];
            }
        if (!stretched.empty()) {
            std::string all;
            for (std::size_t i = 0; i < stretched.size() && i < 8; ++i) all += (i ? ", " : "") + stretched[i];
            out.notes.push_back({L("Some bones are much longer or shorter than the game's. Look at these places: %1"), {all}});
        }
        for (auto& [material, part] : parts) {
            for (auto& [shape, deltas] : part.shapes)
                for (auto& d : deltas) {
                    const Vertex& v = part.vertices[d.vertex];
                    V3 p, n, n2, t, t2;
                    const V3 tangent{v.t[0], v.t[1], v.t[2]};
                    for (std::uint32_t k = 0; k < v.influences; ++k) {
                        const Move& m = moves[v.w[k].first];
                        const double w = v.w[k].second;
                        p = p + m.linear_part * d.p * w;
                        n = n + unit(m.normal_part * v.n) * w, n2 = n2 + unit(m.normal_part * (v.n + d.n)) * w;
                        t = t + unit(m.linear_part * tangent) * w, t2 = t2 + unit(m.linear_part * (tangent + d.t)) * w;
                    }
                    d = {d.vertex, p, unit(n2) - unit(n), unit(t2) - unit(t)};
                }
            for (auto& v : part.vertices) {
                V3 p, n, t;
                const V3 tangent{v.t[0], v.t[1], v.t[2]};
                for (std::uint32_t k = 0; k < v.influences; ++k) {
                    const Move& m = moves[v.w[k].first];
                    p = p + (m.to + m.linear_part * (v.p - m.from)) * v.w[k].second;
                    n = n + unit(m.normal_part * v.n) * v.w[k].second;
                    t = t + unit(m.linear_part * tangent) * v.w[k].second;
                }
                v.p = p;
                v.n = unit(n);
                t = unit(t);
                v.t = {static_cast<float>(t.x), static_cast<float>(t.y), static_cast<float>(t.z), v.t[3]};
            }
        }
    }

    // ---- the head: the game's instead, or nearly the same as the game's? ----
    std::vector<char> of_head(actor.nodes.size(), 0);
    if (const auto head = find_game("Bip01 Head"))
        for (const std::uint32_t b : xac_order(actor)) {
            const int up = actor.nodes[b].parent;
            of_head[b] = b == *head || (up >= 0 && of_head[static_cast<std::size_t>(up)]);
        }
    auto on_head = [&](const Vertex& v) {
        float w = 0;
        for (std::uint32_t k = 0; k < v.influences; ++k)
            if (of_head[v.w[k].first]) w += v.w[k].second;
        return w > 0.5f;
    };
    if (opt.drop_head) {
        for (auto& [material, part] : parts) {
            std::vector<std::uint32_t> kept;
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                const std::uint32_t* t = &part.indices[i];
                if (!(on_head(part.vertices[t[0]]) && on_head(part.vertices[t[1]]) && on_head(part.vertices[t[2]]))) kept.insert(kept.end(), t, t + 3);
            }
            part.indices = std::move(kept);
        }
        for (auto& [material, part] : parts) part.shapes.clear();
        out.model_shapes.clear();
    } else if (out.model_shapes.empty() && opt.head) {
        std::vector<V3> mine, theirs;
        for (auto& [material, part] : parts)
            for (auto& v : part.vertices)
                if (on_head(v)) mine.push_back(v.p);
        std::set<std::uint32_t> faces;
        for (auto& m : opt.head->morphs)
            for (auto& t : m.targets)
                for (auto& d : t.deforms) faces.insert(d.node);
        for (auto& m : opt.head->meshes)
            if (faces.contains(m.node))
                if (auto* at = m.attribute(kXacPosition); at && at->size == 12)
                    for (std::size_t i = 0; i < m.vertex_count; ++i) {
                        float f[3];
                        std::memcpy(f, at->data.data() + i * 12, 12);
                        theirs.push_back({f[0], f[1], f[2]});
                    }
        // the middle of the distances both ways, on samples: 1.5 cm is less than two people's heads differ
        auto apart = [](const std::vector<V3>& from, const std::vector<V3>& to) {
            std::vector<double> d;
            const std::size_t step = std::max<std::size_t>(1, from.size() / 400), other = std::max<std::size_t>(1, to.size() / 4000);
            for (std::size_t i = 0; i < from.size(); i += step) {
                double best = 1e30;
                for (std::size_t k = 0; k < to.size(); k += other) best = std::min(best, dot(from[i] - to[k], from[i] - to[k]));
                d.push_back(std::sqrt(best));
            }
            std::nth_element(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(d.size() / 2), d.end());
            return d[d.size() / 2];
        };
        out.head_close = mine.size() > 200 && theirs.size() > 200 && apart(mine, theirs) < 1.5 && apart(theirs, mine) < 1.5;
    }

    // ---- normals and tangents the file does not have ----
    for (auto& [material, part] : parts) {
        auto& vs = part.vertices;
        std::vector<V3> sum(vs.size());
        bool flat = false;
        for (auto& v : vs) flat |= dot(v.n, v.n) < 0.25;
        if (flat) {
            for (std::size_t i = 0; i < part.indices.size(); i += 3) {
                const auto a = part.indices[i], b = part.indices[i + 1], c = part.indices[i + 2];
                const V3 f = cross(vs[b].p - vs[a].p, vs[c].p - vs[a].p);
                for (auto x : {a, b, c}) sum[x] = sum[x] + f;
            }
            for (std::size_t i = 0; i < vs.size(); ++i)
                if (dot(vs[i].n, vs[i].n) < 0.25) vs[i].n = unit(sum[i], {0, 1, 0});
        }
        for (auto& [shape, deltas] : part.shapes) {
            if (std::any_of(deltas.begin(), deltas.end(), [](auto& d) { return dot(d.n, d.n) > 0; })) continue;
            // a file without them (or a shape so small that it turns nothing): from the moved surface, vertices at one place
            // together
            std::map<std::array<double, 3>, std::uint32_t> places;
            std::vector<std::uint32_t> place(vs.size());
            for (std::size_t i = 0; i < vs.size(); ++i)
                place[i] = places.emplace(std::array{vs[i].p.x, vs[i].p.y, vs[i].p.z}, static_cast<std::uint32_t>(places.size())).first->second;
            std::vector<V3> moved(vs.size()), before(places.size()), after(places.size());
            for (auto& d : deltas) moved[d.vertex] = d.p;
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                const auto a = part.indices[i], b = part.indices[i + 1], c = part.indices[i + 2];
                const V3 f = cross(vs[b].p - vs[a].p, vs[c].p - vs[a].p);
                const V3 g = cross(vs[b].p + moved[b] - vs[a].p - moved[a], vs[c].p + moved[c] - vs[a].p - moved[a]);
                for (auto x : {a, b, c}) before[place[x]] = before[place[x]] + f, after[place[x]] = after[place[x]] + g;
            }
            for (auto& d : deltas) {
                const V3 from = unit(before[place[d.vertex]]), to = unit(after[place[d.vertex]]);
                if (dot(from, from) > 0.5 && dot(to, to) > 0.5) d.n = rotation_between(from, to) * vs[d.vertex].n - vs[d.vertex].n;
            }
        }
        if (std::all_of(vs.begin(), vs.end(), [](auto& v) { return v.t[3] != 0; })) continue;
        // a vertex between a mirrored and an unmirrored piece of the texture needs a tangent for each: it is doubled
        const std::size_t before = vs.size();
        std::vector<char> side(before, 0);
        std::unordered_map<std::uint32_t, std::uint32_t> twin;
        std::vector<V3> along(before);
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            std::uint32_t* t = &part.indices[i];
            const Vertex a = vs[t[0]], b = vs[t[1]], c = vs[t[2]];
            const double u1 = b.u - a.u, v1 = b.v - a.v, u2 = c.u - a.u, v2 = c.v - a.v, det = u1 * v2 - u2 * v1;
            if (std::abs(det) < 1e-14) continue;
            const V3 du = ((b.p - a.p) * v2 - (c.p - a.p) * v1) * (1 / det);
            const char s = det > 0 ? 1 : 2;
            for (int k = 0; k < 3; ++k) {
                if (!side[t[k]]) side[t[k]] = s;
                if (side[t[k]] != s) {
                    auto [it, fresh] = twin.emplace(t[k], static_cast<std::uint32_t>(vs.size()));
                    if (fresh) {
                        vs.push_back(Vertex(vs[t[k]]));
                        side.push_back(s);
                        along.push_back({});
                    }
                    t[k] = it->second;
                }
                along[t[k]] = along[t[k]] + unit(du);
            }
        }
        for (std::size_t i = 0; i < vs.size(); ++i) {
            if (i < before && vs[i].t[3] != 0) continue;
            const V3 n = vs[i].n, across = std::abs(n.x) < 0.9 ? V3{1, 0, 0} : V3{0, 1, 0};
            const V3 t = unit(along[i] - n * dot(along[i], n), unit(cross(n, across)));
            vs[i].t = {static_cast<float>(t.x), static_cast<float>(t.y), static_cast<float>(t.z), side[i] == 2 ? -1.0f : 1.0f};
        }
    }

    // ---- the actor ----
    const auto mesh_node = static_cast<std::uint32_t>(actor.nodes.size());
    XacNode holder;
    holder.name = opt.id.empty() ? "x4kit_mesh" : opt.id;
    actor.nodes.push_back(holder);
    for (auto& n : actor.nodes) n.children = 0;
    for (auto& n : actor.nodes) n.parent < 0 ? void(++actor.root_nodes) : void(++actor.nodes[static_cast<std::size_t>(n.parent)].children);

    std::set<std::string> names;
    std::map<int, std::size_t> slot_of;  // the model's material -> the actor's
    for (auto& [material, part] : parts) {
        if (part.indices.empty()) continue;
        ImportedMaterial im;
        im.source = material;
        std::string name = material >= 0 ? model.materials[static_cast<std::size_t>(material)].name : "";
        // Blender numbers a second material of the same name: "characters_bodies.x.001"
        std::string cut_name = name;
        if (cut_name.size() > 4 && cut_name[cut_name.size() - 4] == '.' &&
            std::all_of(cut_name.end() - 3, cut_name.end(), [](char c) { return c >= '0' && c <= '9'; }))
            cut_name.resize(cut_name.size() - 4);
        if (opt.game_material && opt.game_material(name)) im.from_game = true;
        else if (opt.game_material && opt.game_material(cut_name)) im.from_game = true, name = cut_name;
        if (!im.from_game) {
            std::string s;
            for (char c : name) {
                const auto u = static_cast<unsigned char>(c);
                if (std::isalnum(u) && u < 128) s += static_cast<char>(std::tolower(u));
                else if (!s.empty() && s.back() != '_') s += '_';
            }
            while (!s.empty() && s.back() == '_') s.pop_back();
            if (s.empty()) s = "material";
            if (s.size() > 60) s.resize(60);
            std::string unique = s;
            for (int k = 2; names.contains(unique); ++k) unique = std::format("{}_{}", s, k);
            names.insert(unique);
            name = holder.name + "." + unique;
        }
        im.name = name;
        std::size_t slot = 0;
        while (slot < out.materials.size() && out.materials[slot].name != name) ++slot;
        if (slot == out.materials.size()) {
            XacMaterial m;
            m.name = name;
            XacTextureLayer layer;
            layer.map_type = 2;
            layer.material = static_cast<std::uint16_t>(slot);
            layer.texture = name.substr(name.find('.') + 1) + "_diff";
            m.layers.push_back(layer);
            actor.materials.push_back(std::move(m));
            out.materials.push_back(std::move(im));
        }
        slot_of[material] = slot;
    }

    // the face shapes the game knows, each from one or more of the model's
    if (!out.model_shapes.empty()) {
        std::vector<std::size_t> unused;
        out.shapes = match_shapes(out.model_shapes, opt.shapes, unused);
        for (auto i : unused) out.unused_shapes.push_back(out.model_shapes[i]);
    }

    std::vector<M3> inverse;
    for (auto& m : game_axes) {
        const double det = m.det();
        M3 c = m.cofactor().transposed();
        for (auto& x : c.c) x = x * (std::abs(det) > 1e-9 ? 1 / det : 0);
        inverse.push_back(c);
    }

    // skeleton and materials are there: the mesh of these triangles, its weights and shapes
    using Triangles = std::map<int, std::vector<std::uint32_t>>;
    auto add_mesh = [&](XacActor& actor, const Triangles& triangles) {
    XacMesh mesh;
    mesh.node = mesh_node;
    std::vector<Vertex> all;
    std::vector<int> part_of;  // per vertex: its material
    for (auto& [material, indices] : triangles) {
        const Part& part = parts.at(material);
        // submeshes of at most 50 bones: a triangle goes into the first that has room for its bones
        struct Bin {
            XacSubMesh sub;
            std::vector<Vertex> vertices;
            std::unordered_map<std::uint32_t, std::uint32_t> index;
        };
        std::vector<Bin> bins;
        for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
            const std::uint32_t* t = &indices[i];
            if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
            std::vector<std::uint32_t> bones;
            for (int k = 0; k < 3; ++k)
                for (std::uint32_t j = 0; j < part.vertices[t[k]].influences; ++j)
                    if (std::find(bones.begin(), bones.end(), part.vertices[t[k]].w[j].first) == bones.end())
                        bones.push_back(part.vertices[t[k]].w[j].first);
            Bin* to = nullptr;
            for (auto& b : bins) {
                std::size_t fresh = 0;
                for (auto x : bones) fresh += std::find(b.sub.bone_ids.begin(), b.sub.bone_ids.end(), x) == b.sub.bone_ids.end();
                if (b.sub.bone_ids.size() + fresh <= kActorSubMeshBones && b.vertices.size() + 3 <= 65535) {
                    to = &b;
                    break;
                }
            }
            if (!to) to = &bins.emplace_back();
            for (auto x : bones)
                if (std::find(to->sub.bone_ids.begin(), to->sub.bone_ids.end(), x) == to->sub.bone_ids.end()) to->sub.bone_ids.push_back(x);
            for (int k = 0; k < 3; ++k) {
                auto [it, fresh] = to->index.emplace(t[k], static_cast<std::uint32_t>(to->vertices.size()));
                if (fresh) to->vertices.push_back(part.vertices[t[k]]);
                to->sub.indices.push_back(it->second);
            }
        }
        for (auto& b : bins) {
            b.sub.material = static_cast<std::uint32_t>(slot_of.at(material));
            b.sub.vertex_start = static_cast<std::uint32_t>(all.size());
            b.sub.vertex_count = static_cast<std::uint32_t>(b.vertices.size());
            b.sub.bones = static_cast<std::uint32_t>(b.sub.bone_ids.size());
            mesh.index_count += static_cast<std::uint32_t>(b.sub.indices.size());
            all.insert(all.end(), b.vertices.begin(), b.vertices.end());
            part_of.resize(all.size(), material);
            mesh.submeshes.push_back(std::move(b.sub));
        }
    }
    if (mesh.submeshes.empty()) throw MessageError({L("The model has no triangles."), {}});
    mesh.vertex_count = static_cast<std::uint32_t>(all.size());

    // original vertices: render vertices at one place with the same weights are one to the skin (docs/formats/xac.md)
    XacSkin skin;
    skin.node = mesh_node;
    std::vector<std::uint32_t> original;
    std::map<std::tuple<std::array<std::uint32_t, 3>, std::array<std::pair<std::uint32_t, float>, kActorInfluences>>, std::uint32_t> seen;
    std::vector<char> used(actor.nodes.size(), 0);
    auto bits = [](double v) { return std::bit_cast<std::uint32_t>(static_cast<float>(v)); };
    for (auto& v : all) {
        auto [it, fresh] = seen.emplace(std::tuple(std::array{bits(v.p.x), bits(v.p.y), bits(v.p.z)}, v.w),
                                        static_cast<std::uint32_t>(skin.range_table.size()));
        original.push_back(it->second);
        if (!fresh) continue;
        skin.range_table.push_back({static_cast<std::uint32_t>(skin.table.size()), v.influences});
        for (std::uint32_t k = 0; k < v.influences; ++k) {
            skin.table.push_back({v.w[k].second, static_cast<std::uint16_t>(v.w[k].first), 0});
            used[v.w[k].first] = 1;
        }
    }
    skin.ranges = mesh.range_count = static_cast<std::uint32_t>(skin.range_table.size());
    skin.influences = static_cast<std::uint32_t>(skin.table.size());
    skin.local_bones = static_cast<std::uint32_t>(std::count(used.begin(), used.end(), 1));

    auto layer = [&](std::uint32_t type, std::uint32_t size, bool deforms, auto&& fill) {
        XacAttribute a;
        a.type = type;
        a.size = size;
        a.flags[0] = deforms;
        a.data.resize(std::size_t(size) * all.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            std::array<float, 4> f{};
            fill(i, f);
            std::memcpy(a.data.data() + i * size, f.data(), size);
        }
        mesh.attributes.push_back(std::move(a));
    };
    auto put = [](std::array<float, 4>& f, const V3& v) {
        f = {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 0};
    };
    layer(kXacInfluenceRange, 4, false, [&](std::size_t i, auto& f) { f[0] = std::bit_cast<float>(original[i]); });
    layer(kXacPosition, 12, true, [&](std::size_t i, auto& f) { put(f, all[i].p); });
    layer(kXacNormal, 12, true, [&](std::size_t i, auto& f) { put(f, all[i].n); });
    layer(kXacUv, 8, false, [&](std::size_t i, auto& f) { f = {all[i].u, all[i].v}; });
    layer(kXacTangent, 16, true, [&](std::size_t i, auto& f) { f = all[i].t; });

    // a box around what each bone moves, in the bone's own axes: rows of a rotation with the half sizes behind them,
    // then the centre (verified on the game's own files, docs/formats/xac.md)
    std::vector<std::array<V3, 2>> box(actor.nodes.size(), {V3{1e30, 1e30, 1e30}, V3{-1e30, -1e30, -1e30}});
    for (auto& v : all)
        for (std::uint32_t k = 0; k < v.influences; ++k) {
            const auto b = v.w[k].first;
            const V3 l = inverse[b] * (v.p - game_pos[b]);
            auto& [lo, hi] = box[b];
            lo = {std::min(lo.x, l.x), std::min(lo.y, l.y), std::min(lo.z, l.z)};
            hi = {std::max(hi.x, l.x), std::max(hi.y, l.y), std::max(hi.z, l.z)};
        }
    for (std::size_t b = 0; b < game_pos.size(); ++b) {
        if (!used[b]) continue;
        const V3 half = (box[b][1] - box[b][0]) * 0.5, mid = (box[b][1] + box[b][0]) * 0.5;
        auto f = [](double v) { return static_cast<float>(v); };
        actor.nodes[b].obb = {1, 0, 0, f(half.x), 0, 1, 0, f(half.y), 0, 0, 1, f(half.z), f(mid.x), f(mid.y), f(mid.z), 1};
    }

    XacMorphs morphs;
    for (auto& shape : out.shapes) {
        XacDeform d;
        d.node = mesh_node;
        std::vector<Delta> moved;
        // what each of its pieces does to a vertex, added up
        std::map<int, std::vector<Delta>> sums;
        for (auto& [material, indices] : triangles) {
            const Part& part = parts.at(material);
            std::vector<Delta>& sum = sums[material];
            for (auto& [source, amount] : shape.from)
                if (auto it = part.shapes.find(source); it != part.shapes.end()) {
                    if (sum.empty()) sum.resize(part.vertices.size());
                    for (auto& x : it->second) sum[x.vertex] = {1, sum[x.vertex].p + x.p * amount, sum[x.vertex].n + x.n * amount, sum[x.vertex].t + x.t * amount};
                }
        }
        double low = 0, high = 0;
        for (std::size_t i = 0; i < all.size(); ++i) {
            const auto& sum = sums[part_of[i]];
            if (sum.empty() || !sum[all[i].source].vertex) continue;
            Delta x = sum[all[i].source];
            if (length(x.p) < 0.0009) continue;  // (the game's own leave out what moves less than a hundredth of a millimetre)
            x.vertex = static_cast<std::uint32_t>(i);
            for (double v : {x.p.x, x.p.y, x.p.z}) low = std::min(low, v), high = std::max(high, v);
            moved.push_back(x);
        }
        if (moved.empty()) continue;
        d.min = static_cast<float>(low);
        d.max = static_cast<float>(high);
        const double step = (double(d.max) - d.min) / 65535;
        // turns are 8 bits over -1 to 1 with 126 for none (docs/formats/xac.md)
        auto byte = [](double v) { return static_cast<std::uint8_t>(std::clamp(v * 127.5 + 126, 0.0, 255.0)); };
        for (auto& x : moved) {
            for (double v : {x.p.x, x.p.y, x.p.z}) d.positions.push_back(static_cast<std::uint16_t>(std::clamp((v - d.min) / step + 0.5, 0.0, 65535.0)));
            for (double v : {x.n.x, x.n.y, x.n.z}) d.normals.push_back(byte(v));
            for (double v : {x.t.x, x.t.y, x.t.z}) d.tangents.push_back(byte(v));
            d.vertices.push_back(x.vertex);
        }
        XacMorphTarget t;
        t.name = shape.game.name;
        t.min = shape.game.min;
        t.max = shape.game.max;
        t.phonemes = shape.game.phonemes;
        t.deforms.push_back(std::move(d));
        morphs.targets.push_back(std::move(t));
    }
    if (!morphs.targets.empty()) {
        actor.morph_targets = morphs.targets.size();
        actor.morphs.push_back(std::move(morphs));
    }
    actor.meshes.push_back(std::move(mesh));
    actor.skins.push_back(std::move(skin));
    set_xac_chunks(actor);
    };

    actor.reposition_mask = skeleton.reposition_mask;
    if (const auto r = skeleton.reposition_node; r >= 0 && static_cast<std::size_t>(r) < renumber.size())
        actor.reposition_node = renumber[static_cast<std::size_t>(r)];
    actor.retarget_offset = skeleton.retarget_offset;
    actor.exporter = {skeleton.exporter[0], skeleton.exporter[1], 0, 0};
    actor.source_app = "X4Kit";
    actor.original_file = holder.name;
    actor.material_total = static_cast<std::int32_t>(actor.materials.size());
    actor.material_kinds = {static_cast<std::uint32_t>(actor.materials.size()), 0};
    if (slot_of.empty()) throw MessageError({L("The model has no triangles."), {}});
    Triangles whole;
    for (auto& [material, slot] : slot_of) whole[material] = parts.at(material).indices;
    const XacActor bare = actor;
    add_mesh(actor, whole);
    out.vertices = actor.meshes[0].vertex_count;
    out.triangles = actor.meshes[0].index_count / 3;

    // ---- levels of detail: whole actors of their own with fewer triangles, on the same vertices, so that weights, texture
    // coordinates and shapes stay what they are. The game's own small ones have none
    if (out.triangles >= 2000) {
        std::map<std::array<std::uint32_t, 3>, int> owner;  // a place -> its material, kEdge: between two
        constexpr int kEdge = -2;  // (-1: a model that names no material)
        auto place = [](const V3& p) {
            return std::array{std::bit_cast<std::uint32_t>(static_cast<float>(p.x)), std::bit_cast<std::uint32_t>(static_cast<float>(p.y)), std::bit_cast<std::uint32_t>(static_cast<float>(p.z))};
        };
        for (auto& [material, indices] : whole)
            for (auto i : indices) {
                auto [it, fresh] = owner.emplace(place(parts.at(material).vertices[i].p), material);
                if (it->second != material) it->second = kEdge;
            }
        double size = 1;
        for (auto& [material, indices] : whole)
            for (auto i : indices) size = std::max({size, std::abs(parts.at(material).vertices[i].p.x), std::abs(parts.at(material).vertices[i].p.y)});
        std::size_t last = out.triangles;
        for (std::size_t level = 0; level < opt.lods.size(); ++level) {
            Triangles fewer;
            std::size_t left = 0;
            for (auto& [material, indices] : whole) {
                const Part& part = parts.at(material);
                // besides the place: where the surface turns, the picture runs, and the bones change (as the weighted
                // middle of the joints), so that elbows and lips keep their rings
                constexpr std::size_t kAttributes = 9;
                const float importance[kAttributes] = {0.5f, 0.5f, 0.5f, 0.7f, 0.7f, 1, 1, 1, 0.5f};
                std::vector<float> positions, attributes, moves_much(part.vertices.size(), 0.0f);
                std::vector<unsigned char> locked;
                for (auto& [shape, deltas] : part.shapes)
                    for (auto& d : deltas) moves_much[d.vertex] = std::max(moves_much[d.vertex], static_cast<float>(length(d.p)));
                for (auto& v : part.vertices) {
                    V3 middle;
                    for (std::uint32_t k = 0; k < v.influences; ++k) middle = middle + game_pos[v.w[k].first] * v.w[k].second;
                    for (double x : {v.p.x, v.p.y, v.p.z}) positions.push_back(static_cast<float>(x));
                    for (double x : {v.n.x, v.n.y, v.n.z, double(v.u), double(v.v), middle.x / size, middle.y / size, middle.z / size, double(moves_much[v.source])})
                        attributes.push_back(static_cast<float>(x));
                    const auto o = owner.find(place(v.p));
                    locked.push_back(o != owner.end() && o->second == kEdge ? meshopt_SimplifyVertex_Lock : 0);
                }
                std::vector<unsigned> result(indices.size());
                const auto target = static_cast<std::size_t>(double(indices.size() / 3) * opt.lods[level]) * 3;
                result.resize(meshopt_simplifyWithAttributes(result.data(), indices.data(), indices.size(), positions.data(), part.vertices.size(), 12,
                                                             attributes.data(), kAttributes * 4, importance, kAttributes, locked.data(), target, 0.1f, 0, nullptr));
                left += result.size() / 3;
                if (!result.empty()) fewer[material].assign(result.begin(), result.end());
            }
            if (left == 0 || double(left) > double(last) * 0.92) continue;  // (it cannot be made simpler)
            last = left;
            XacActor lod = bare;
            add_mesh(lod, fewer);
            out.lod_triangles.push_back(left);
            actor.lods.push_back({static_cast<std::uint32_t>(actor.lods.size() + 1), write_xac(lod)});
        }
        set_xac_chunks(actor);
    }

    auto count = [](std::size_t n) { return std::to_string(n); };
    for (auto& n : loose) out.notes.push_back({L("Left out: %1 has no bone weights and hangs on no bone."), {n}});
    if (weightless) out.notes.push_back({L("Points without bone weights: %1. They move with the skeleton's root."), {count(weightless)}});
    if (cut) out.notes.push_back({L("Points weighted to more than 4 bones: %1. The 4 strongest are kept, as in the game's own NPCs."), {count(cut)}});
    if (without_uv) out.notes.push_back({L("Parts without texture coordinates: %1."), {count(without_uv)}});
    if (!out.model_shapes.empty() && out.shapes.empty())
        out.notes.push_back({!opt.shapes.empty() ? L("None of the model's face shapes is one the game uses: the face will not move.")
                                                                  : L("The game's own NPC here has no face shapes to follow: the face will not move."), {}});
    if (out.head_close) out.notes.push_back({L("The model has no face shapes, so its face will not move. Its head is nearly the game's own: with the game's head instead, it blinks and speaks."), {}});
    if (model.animations) out.notes.push_back({L("Animations are not taken over: the NPC moves with the game's own."), {}});
    if (out.triangles > 40000) out.notes.push_back({L("%1 triangles are a lot for one NPC: the largest of the game has about 25000."), {count(out.triangles)}});
    return out;
}

std::map<std::uint32_t, MatchedBone> match_skeleton(const GltfFile& model, const XacActor& skeleton, const std::map<std::string, std::string>& given) {
    std::map<std::uint32_t, MatchedBone> out;
    std::vector<char> taken(model.nodes.size(), 0);
    std::map<std::string, std::uint32_t> by_name, by_plain;
    for (std::uint32_t i = 0; i < skeleton.nodes.size(); ++i) {
        by_name.emplace(lower(skeleton.nodes[i].name), i);
        by_plain.emplace(plain_name(skeleton.nodes[i].name), i);
    }
    auto pair = [&](std::size_t node, std::uint32_t bone, BoneMatch::How how) {
        if (!taken[node] && out.emplace(bone, MatchedBone{node, how}).second) taken[node] = 1;
    };
    for (auto& [from, to] : given) {
        const auto bone = by_name.find(lower(to));
        if (bone == by_name.end()) throw MessageError({L("The game's skeleton has no bone %1."), {to}});
        bool found = false;
        for (std::size_t i = 0; i < model.nodes.size(); ++i)
            if (lower(model.nodes[i].name) == lower(from)) pair(i, bone->second, BoneMatch::How::Given), found = true;
        if (!found) throw MessageError({L("The model has no bone %1."), {from}});
    }
    for (std::size_t i = 0; i < model.nodes.size(); ++i)
        if (auto it = by_name.find(lower(model.nodes[i].name)); model.nodes[i].mesh < 0 && it != by_name.end()) pair(i, it->second, BoneMatch::How::Same);
    for (std::size_t i = 0; i < model.nodes.size(); ++i)
        if (auto it = by_plain.find(plain_name(model.nodes[i].name)); model.nodes[i].mesh < 0 && it != by_plain.end()) pair(i, it->second, BoneMatch::How::Same);
    std::map<std::string, std::size_t> matched;
    for (auto& [bone, m] : out) matched.emplace(skeleton.nodes[bone].name, m.node);
    for (auto& [name, node] : known_rig(model, std::move(matched)))
        if (auto it = by_name.find(lower(name)); it != by_name.end()) pair(node, it->second, BoneMatch::How::Known);
    return out;
}

std::optional<BoneAim> bone_aim(const std::string& bone) {
    const auto a = aim_of(lower(bone));
    if (!a) return std::nullopt;
    BoneAim out;
    for (auto* n : a->at) out.at.emplace_back(n);
    if (a->side_from) out.side_from = a->side_from, out.side_to = a->side_to;
    return out;
}

}  // namespace x4
