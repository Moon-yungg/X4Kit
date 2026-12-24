// Motions as clips (x4/motion.h): out of the game's space and back, onto a glTF scene, and an animation of another rig moved
// over to a game skeleton. docs/ANIMATIONS.md
#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <tuple>

#include "x4/entity.h"  // L()
#include "x4/error.h"
#include "x4/motion.h"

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

struct Q {
    double x = 0, y = 0, z = 0, w = 1;
    Q operator*(const Q& o) const {
        return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w, w * o.w - x * o.x - y * o.y - z * o.z};
    }
    Q inverse() const { return {-x, -y, -z, w}; }
    V3 operator*(const V3& v) const {
        const V3 u{x, y, z}, t = cross(u, v) * 2;
        return v + t * w + cross(u, t);
    }
};
Q unit(const Q& q) {
    const double l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return l > 1e-12 ? Q{q.x / l, q.y / l, q.z / l, q.w / l} : Q{};
}
double dot(const Q& a, const Q& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
double degrees_between(const Q& a, const Q& b) {
    const Q d = unit(a).inverse() * unit(b);
    return 2 * std::atan2(length({d.x, d.y, d.z}), std::abs(d.w)) * 57.29577951308232;
}
Q slerp(const Q& a, Q b, double f) {
    double c = dot(a, b);
    if (c < 0) b = {-b.x, -b.y, -b.z, -b.w}, c = -c;
    double u = 1 - f, v = f;
    if (c < 0.9995) {
        const double angle = std::acos(c), s = std::sin(angle);
        u = std::sin(u * angle) / s, v = std::sin(v * angle) / s;
    }
    return unit(Q{a.x * u + b.x * v, a.y * u + b.y * v, a.z * u + b.z * v, a.w * u + b.w * v});
}
Q turn_between(const V3& from, const V3& to) {  // the shortest turn; both unit
    const double c = dot(from, to);
    if (c < -0.999999) {
        const V3 a = unit(cross(from, std::abs(from.x) < 0.9 ? V3{1, 0, 0} : V3{0, 1, 0}));
        return {a.x, a.y, a.z, 0};
    }
    const V3 v = cross(from, to);
    return unit(Q{v.x, v.y, v.z, 1 + c});
}
Q from_columns(const V3& a, const V3& b, const V3& c) {  // a right-handed frame of unit vectors
    const double trace = a.x + b.y + c.z;
    if (trace > 0) return unit(Q{b.z - c.y, c.x - a.z, a.y - b.x, 1 + trace});
    if (a.x >= b.y && a.x >= c.z) return unit(Q{1 + a.x - b.y - c.z, b.x + a.y, c.x + a.z, b.z - c.y});
    if (b.y >= c.z) return unit(Q{b.x + a.y, 1 + b.y - a.x - c.z, c.y + b.z, c.x - a.z});
    return unit(Q{c.x + a.z, c.y + b.z, 1 + c.z - a.x - b.y, a.y - b.x});
}
// the turn of a matrix that may also scale and shear
Q turn_of(const std::array<float, 16>& m) {
    const V3 a = unit(V3{m[0], m[1], m[2]}, {1, 0, 0});
    V3 b{m[4], m[5], m[6]};
    b = unit(b - a * dot(a, b), std::abs(a.y) < 0.9 ? unit(V3{0, 1, 0} - a * a.y) : unit(V3{0, 0, 1} - a * a.z));
    return from_columns(a, b, cross(a, b));
}
struct Place {
    Q r;
    V3 p;
    Place operator*(const Place& o) const { return {r * o.r, r * o.p + p}; }
    Place inverse() const { return {r.inverse(), r.inverse() * (p * -1)}; }
};

std::string lower(std::string_view v) {
    std::string s(v);
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// the key before `t` and how far it is to the next
std::pair<std::size_t, double> locate(const std::vector<float>& times, double t) {
    const auto it = std::upper_bound(times.begin(), times.end(), t, [](double a, float b) { return a < b; });
    if (it == times.begin()) return {0, 0};
    const auto i = static_cast<std::size_t>(it - times.begin()) - 1;
    if (it == times.end()) return {i, 0};
    const double gap = static_cast<double>(times[i + 1]) - times[i];
    return {i, gap > 1e-9 ? (t - times[i]) / gap : 0};
}
Q turn_at(const std::vector<float>& times, const std::vector<float>& v, double t) {
    const auto [i, f] = locate(times, t);
    auto key = [&](std::size_t k) { return unit(Q{v[k * 4], v[k * 4 + 1], v[k * 4 + 2], v[k * 4 + 3]}); };
    return f > 0 ? slerp(key(i), key(i + 1), f) : key(i);
}
V3 place_at(const std::vector<float>& times, const std::vector<float>& v, double t) {
    const auto [i, f] = locate(times, t);
    auto key = [&](std::size_t k) { return V3{v[k * 3], v[k * 3 + 1], v[k * 3 + 2]}; };
    return f > 0 ? key(i) + (key(i + 1) - key(i)) * f : key(i);
}
double number_at(const std::vector<float>& times, const std::vector<float>& v, double t, std::size_t stride = 1, std::size_t at = 0) {
    const auto [i, f] = locate(times, t);
    const double a = v[i * stride + at];
    return f > 0 ? a + (v[(i + 1) * stride + at] - a) * f : a;
}

void put(std::vector<float>& v, const Q& q) { for (double x : {q.x, q.y, q.z, q.w}) v.push_back(static_cast<float>(x)); }
void put(std::vector<float>& v, const V3& p) { for (double x : {p.x, p.y, p.z}) v.push_back(static_cast<float>(x)); }

// z mirrored on both sides, metres (docs/formats/xac.md "Space")
Q mirrored(const Q& q) { return {-q.x, -q.y, q.z, q.w}; }

// the nodes of the trees some mesh is weighted to; the others only hold mesh objects. Without weights: every node
std::vector<char> skeleton_nodes(const XacActor& a) {
    const auto root = xac_roots(a);
    std::set<std::uint32_t> trees;
    for (auto& s : a.skins)
        for (auto& w : s.table)
            if (w.weight > 0) trees.insert(root[w.bone]);
    std::vector<char> out(a.nodes.size(), trees.empty());
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = out[i] || trees.contains(root[i]);
    return out;
}

// a skeleton at rest as rigid places in glTF's space, as export_character writes its nodes
std::vector<Place> rest_places(const XacActor& a) {
    std::vector<Place> out;
    for (auto& m : xac_global(a)) out.push_back({mirrored(turn_of(m)), {m[12] * 0.01, m[13] * 0.01, m[14] * -0.01}});
    return out;
}

std::string root_bone(const XacActor& a) {
    const auto in = skeleton_nodes(a);
    for (std::size_t i = 0; i < in.size(); ++i)
        if (in[i] && a.nodes[i].parent < 0) return lower(a.nodes[i].name);
    return {};
}
const MotionClip::Bone* find_track(const MotionClip& c, const std::string& bone) {
    for (auto& b : c.bones)
        if (lower(b.bone) == bone) return &b;
    return nullptr;
}

double end_of(const std::vector<float>& t) { return t.empty() ? 0 : t.back(); }

bool bad_track(const std::vector<float>& times, const std::vector<float>& values, std::size_t comps) {
    if (values.size() != times.size() * comps) return true;
    for (std::size_t i = 0; i < times.size(); ++i)
        if (!std::isfinite(times[i]) || times[i] < 0 || (i && times[i] < times[i - 1])) return true;
    return !std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e6f; });
}
// (a clip may come from the page or a file)
void check(const MotionClip& c) {
    for (auto& b : c.bones)
        if (bad_track(b.rotation_times, b.rotations, 4) || bad_track(b.position_times, b.positions, 3)) throw Error("motion: the track of " + b.bone + " is damaged");
    for (auto& m : c.morphs)
        if (bad_track(m.times, m.weights, 1)) throw Error("motion: the track of " + m.morph + " is damaged");
}

std::vector<float> merged_times(const std::vector<const std::vector<float>*>& all) {
    std::vector<float> t;
    for (auto* v : all) t.insert(t.end(), v->begin(), v->end());
    std::sort(t.begin(), t.end());
    t.erase(std::unique(t.begin(), t.end()), t.end());
    return t;
}

}  // namespace

// ---- the game's motions and clips ----

MotionClip clip_of(const Motion& m, const XacActor* head, const XacActor* body) {
    MotionClip c;
    std::map<std::string, std::array<float, 3>> rest;  // of the bones that are fitted: all but the root
    if (body) {
        const auto root = root_bone(*body);
        for (auto& n : body->nodes)
            if (auto name = lower(n.name); name != root) rest.try_emplace(std::move(name), n.position);
    }
    c.name = m.motion_name;
    c.fps = static_cast<float>(m.fps ? m.fps : 30);
    c.duration = m.duration();
    for (auto& b : m.bones) {
        bool plain = true;
        for (float s : b.pose_scale) plain &= std::abs(s - 1) < 0.02f;
        if (!plain) {
            c.skipped += !b.rotations.empty() || !b.positions.empty();
            continue;
        }
        MotionClip::Bone t;
        t.bone = b.name;
        std::array<float, 3> fit{};
        if (auto it = rest.find(lower(b.name)); it != rest.end())
            for (std::size_t k = 0; k < 3; ++k) fit[k] = it->second[k] - b.bind_position[k];
        Q last;
        auto turn = [&](const std::array<float, 4>& v, float time) {
            Q q = mirrored(unit(Q{v[0], v[1], v[2], v[3]}));
            if (dot(q, last) < 0) q = {-q.x, -q.y, -q.z, -q.w};  // (so that every program takes the short way)
            last = q;
            t.rotation_times.push_back(time);
            put(t.rotations, q);
        };
        auto place = [&](const std::array<float, 3>& v, float time) {
            t.position_times.push_back(time);
            put(t.positions, V3{(v[0] + fit[0]) * 0.01, (v[1] + fit[1]) * 0.01, (v[2] + fit[2]) * -0.01});
        };
        for (auto& k : b.rotations) turn(k.value, k.time);
        for (auto& k : b.positions) place(k.value, k.time);
        if (b.rotations.empty()) turn(b.pose_rotation, 0);
        if (b.positions.empty()) place(b.pose_position, 0);
        c.bones.push_back(std::move(t));
    }
    // a sound of speech moves every shape of the head that is made for it; a shape for several sounds takes their average, and
    // one that is made for sounds does not listen to a track of its own name (X4.exe 9.00, 15cc190)
    std::set<std::string> spoken;
    if (head)
        for (auto& set : head->morphs)
            for (auto& x : set.targets)
                if (x.phonemes) spoken.insert(lower(x.name));
    std::map<std::string, std::vector<const MorphMotion*>> by_shape;
    std::vector<std::string> order;
    auto add = [&](const std::string& name, const MorphMotion& t) {
        if (!by_shape.contains(name)) order.push_back(name);
        by_shape[name].push_back(&t);
    };
    for (auto& t : m.morphs) {
        if (!t.phonemes) {
            if (!spoken.contains(lower(t.name))) add(t.name, t);
        }
        else if (head && !t.keys.empty())
            for (auto& set : head->morphs)
                for (auto& x : set.targets)
                    if (x.phonemes & t.phonemes) add(x.name, t);
    }
    for (auto& name : order) {
        MotionClip::Morph t;
        t.morph = name;
        std::vector<std::vector<float>> times, weights;
        for (auto* x : by_shape[name]) {
            times.emplace_back(), weights.emplace_back();
            for (auto& k : x->keys) times.back().push_back(k.time), weights.back().push_back(x->weight(k));
            if (x->keys.empty()) times.back().push_back(0), weights.back().push_back(x->pose);
        }
        std::vector<const std::vector<float>*> all;
        for (auto& v : times) all.push_back(&v);
        t.times = merged_times(all);
        for (float at : t.times) {
            double w = 0;
            for (std::size_t i = 0; i < times.size(); ++i) w += number_at(times[i], weights[i], at);
            t.weights.push_back(static_cast<float>(w / static_cast<double>(times.size())));
        }
        c.morphs.push_back(std::move(t));
    }
    return c;
}

Motion skeletal_motion(const MotionClip& c, const XacActor& skeleton, const std::set<std::string>& only) {
    check(c);
    Motion m;
    m.source_app = "X4Kit";
    const auto in = skeleton_nodes(skeleton);
    for (std::size_t i = 0; i < skeleton.nodes.size(); ++i) {
        const XacNode& n = skeleton.nodes[i];
        const std::string name = lower(n.name);
        if (only.empty() ? !in[i] : !only.contains(name)) continue;
        BoneMotion b;
        b.name = n.name;
        b.pose_rotation = b.bind_rotation = n.rotation;
        b.pose_position = b.bind_position = n.position;
        b.pose_scale = b.bind_scale = n.scale;
        b.pose_scale_rotation = b.bind_scale_rotation = n.scale_rotation;
        if (const auto* t = find_track(c, name)) {
            for (std::size_t k = 0; k < t->rotation_times.size(); ++k) {
                const Q q = mirrored(unit(Q{t->rotations[k * 4], t->rotations[k * 4 + 1], t->rotations[k * 4 + 2], t->rotations[k * 4 + 3]}));
                b.rotations.push_back({{static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z), static_cast<float>(q.w)}, t->rotation_times[k]});
            }
            for (std::size_t k = 0; k < t->position_times.size(); ++k)
                b.positions.push_back({{t->positions[k * 3] * 100, t->positions[k * 3 + 1] * 100, t->positions[k * 3 + 2] * -100}, t->position_times[k]});
            if (!b.rotations.empty()) b.pose_rotation = b.rotations[0].value;
            if (!b.positions.empty()) b.pose_position = b.positions[0].value;
            if (b.rotations.size() == 1) b.rotations.clear();
            if (b.positions.size() == 1) b.positions.clear();
        }
        m.bones.push_back(std::move(b));
    }
    if (m.bones.empty()) throw Error("the skeleton has none of the bones that are to move");
    set_motion_chunks(m);
    return m;
}

Motion morph_motion(const MotionClip& c) {
    check(c);
    Motion m;
    m.skeletal = false;
    m.source_app = "X4Kit";
    m.motion_name = c.name;
    for (auto& t : c.morphs) {
        if (t.times.empty()) continue;
        MorphMotion x;
        x.name = t.morph;
        const auto [lo, hi] = std::minmax_element(t.weights.begin(), t.weights.end());
        x.min = std::min(0.0f, *lo), x.max = std::max(1.0f, *hi);
        for (std::size_t k = 0; k < t.times.size(); ++k)
            x.keys.push_back({t.times[k], static_cast<std::uint16_t>(std::lround(std::clamp((t.weights[k] - x.min) / (x.max - x.min), 0.0f, 1.0f) * 65535)), 0});
        m.morphs.push_back(std::move(x));
    }
    if (m.morphs.empty()) throw Error("the animation moves no face shape");
    set_motion_chunks(m);
    return m;
}

MotionDifference compare_clips(const MotionClip& a, const MotionClip& b, double rate) {
    MotionDifference d;
    const int steps = static_cast<int>(std::min(100000.0, std::ceil(a.duration * rate)));
    for (auto& x : a.bones) {
        const auto* y = find_track(b, lower(x.bone));
        if (!y) {
            if (x.rotation_times.size() > 1 || x.position_times.size() > 1) ++d.missing, d.example = x.bone;
            continue;
        }
        for (int s = 0; s <= steps; ++s) {
            const double t = std::min<double>(a.duration, s / rate);
            if (!x.rotation_times.empty() && !y->rotation_times.empty())
                d.turn = std::max(d.turn, degrees_between(turn_at(x.rotation_times, x.rotations, t), turn_at(y->rotation_times, y->rotations, t)));
            if (!x.position_times.empty() && !y->position_times.empty())
                d.place = std::max(d.place, 100 * length(place_at(x.position_times, x.positions, t) - place_at(y->position_times, y->positions, t)));
        }
    }
    for (auto& x : a.morphs) {
        const auto y = std::find_if(b.morphs.begin(), b.morphs.end(), [&](auto& m) { return lower(m.morph) == lower(x.morph); });
        if (y == b.morphs.end() || y->times.empty() || x.times.empty()) {
            ++d.missing;
            continue;
        }
        for (int s = 0; s <= steps; ++s) {
            const double t = std::min<double>(a.duration, s / rate);
            d.weight = std::max(d.weight, std::abs(number_at(x.times, x.weights, t) - number_at(y->times, y->weights, t)));
        }
    }
    return d;
}

// ---- onto a scene ----

GltfFile join_characters(std::vector<GltfFile> parts) {
    if (parts.empty()) throw Error("nothing to show");
    GltfFile g = std::move(parts[0]);
    std::map<std::string, int> bones;
    auto joints_of = [](const GltfFile& f) {
        std::vector<char> j(f.nodes.size(), 0);
        for (auto& s : f.skins)
            for (auto i : s.joints) j[i] = 1;
        return j;
    };
    const auto first = joints_of(g);
    for (std::size_t i = 0; i < g.nodes.size(); ++i)
        if (first[i]) bones.emplace(lower(g.nodes[i].name), static_cast<int>(i));
    for (std::size_t p = 1; p < parts.size(); ++p) {
        GltfFile& f = parts[p];
        const auto joint = joints_of(f);
        std::vector<int> to(f.nodes.size(), -1);
        const int mesh0 = static_cast<int>(g.meshes.size()), skin0 = static_cast<int>(g.skins.size());
        const int material0 = static_cast<int>(g.materials.size()), image0 = static_cast<int>(g.images.size());
        std::vector<std::size_t> added;
        for (std::size_t i = 0; i < f.nodes.size(); ++i) {
            const std::string name = lower(f.nodes[i].name);
            if (auto it = bones.find(name); joint[i] && it != bones.end()) {
                to[i] = it->second;
                continue;
            }
            to[i] = static_cast<int>(g.nodes.size());
            if (joint[i]) bones.emplace(name, to[i]);
            added.push_back(i);
            GltfNode n = f.nodes[i];
            if (n.mesh >= 0) n.mesh += mesh0;
            if (n.skin >= 0) n.skin += skin0;
            g.nodes.push_back(std::move(n));
        }
        for (auto i : added)
            if (const int up = f.nodes[i].parent; up >= 0) g.nodes[static_cast<std::size_t>(to[i])].parent = to[static_cast<std::size_t>(up)];
        for (auto& s : f.skins) {
            for (auto& j : s.joints) j = static_cast<std::uint32_t>(to[j]);
            g.skins.push_back(std::move(s));
        }
        for (auto& m : f.materials) {
            for (int* i : {&m.base_image, &m.metal_rough_image, &m.normal_image, &m.emissive_image})
                if (*i >= 0) *i += image0;
            g.materials.push_back(std::move(m));
        }
        for (auto& i : f.images) g.images.push_back(std::move(i));
        for (auto& m : f.meshes) {
            for (auto& x : m.primitives)
                if (x.material >= 0) x.material += material0;
            g.meshes.push_back(std::move(m));
        }
        for (auto& n : f.notes) g.notes.push_back(std::move(n));
    }
    return g;
}

std::size_t add_clip(GltfFile& g, const MotionClip& c) {
    check(c);
    GltfAnimation a;
    a.name = c.name.empty() ? "motion" : c.name;
    std::map<std::string, int> node;
    for (std::size_t i = 0; i < g.nodes.size(); ++i)
        if (g.nodes[i].mesh < 0) node.emplace(lower(g.nodes[i].name), static_cast<int>(i));
    std::size_t left = 0;
    for (auto& b : c.bones) {
        const auto it = node.find(lower(b.bone));
        if (it == node.end()) {
            left += b.rotation_times.size() > 1 || b.position_times.size() > 1;
            continue;
        }
        if (!b.rotation_times.empty()) a.channels.push_back({it->second, GltfChannel::Path::Rotation, b.rotation_times, b.rotations});
        if (!b.position_times.empty()) a.channels.push_back({it->second, GltfChannel::Path::Translation, b.position_times, b.positions});
    }
    std::vector<char> used(c.morphs.size(), 0);
    for (std::size_t i = 0; i < g.nodes.size(); ++i) {
        if (g.nodes[i].mesh < 0) continue;
        const auto& targets = g.meshes[static_cast<std::size_t>(g.nodes[i].mesh)].targets;
        std::vector<int> from(targets.size(), -1);
        std::vector<const std::vector<float>*> times;
        for (std::size_t t = 0; t < targets.size(); ++t)
            for (std::size_t m = 0; m < c.morphs.size(); ++m)
                if (!c.morphs[m].times.empty() && lower(c.morphs[m].morph) == lower(targets[t])) from[t] = static_cast<int>(m), used[m] = 1, times.push_back(&c.morphs[m].times);
        if (times.empty()) continue;
        GltfChannel w{static_cast<int>(i), GltfChannel::Path::Weights, merged_times(times), {}};
        for (float t : w.times)
            for (int m : from) w.values.push_back(m < 0 ? 0.0f : static_cast<float>(number_at(c.morphs[static_cast<std::size_t>(m)].times, c.morphs[static_cast<std::size_t>(m)].weights, t)));
        a.channels.push_back(std::move(w));
    }
    left += static_cast<std::size_t>(std::count(used.begin(), used.end(), 0));
    if (!a.channels.empty()) ++g.animations, g.clips.push_back(std::move(a));
    return left;
}

// ---- from another program ----

ClipImport import_clip(const GltfFile& g, const XacActor& skeleton, const ClipOptions& opt) {
    if (g.clips.empty()) throw MessageError({L("The file has no animation: export it with animations switched on."), {}});
    if (opt.clip >= g.clips.size()) throw Error("the file has no such animation");
    const GltfAnimation& a = g.clips[opt.clip];
    ClipImport out;
    out.clip.name = a.name;

    // ---- what moves, from second 0 ----
    struct Tracks { const GltfChannel *turn = nullptr, *place = nullptr, *scale = nullptr; };
    std::vector<Tracks> tracks(g.nodes.size());
    double first = 1e30, last = 0;
    for (auto& c : a.channels) {
        first = std::min<double>(first, c.times.front()), last = std::max(last, end_of(c.times));
        auto& t = tracks[static_cast<std::size_t>(c.node)];
        if (c.path == GltfChannel::Path::Rotation) t.turn = &c;
        else if (c.path == GltfChannel::Path::Translation) t.place = &c;
        else if (c.path == GltfChannel::Path::Scale) t.scale = &c;
    }
    if (a.channels.empty()) throw MessageError({L("The animation %1 is empty."), {a.name}});
    const double duration = last - first;
    if (duration > 600) throw MessageError({L("The animation is longer than 10 minutes."), {}});
    out.clip.duration = static_cast<float>(duration);
    auto shifted = [&](const std::vector<float>& t) {
        std::vector<float> o;
        for (float x : t) o.push_back(static_cast<float>(x - first));
        return o;
    };
    auto moving = [&](std::size_t n) {
        if (auto* c = tracks[n].turn)
            for (float t : c->times) if (degrees_between(turn_at(c->times, c->values, c->times[0]), turn_at(c->times, c->values, t)) > 1) return true;
        if (auto* c = tracks[n].place)
            for (float t : c->times) if (length(place_at(c->times, c->values, t) - place_at(c->times, c->values, c->times[0])) > 0.01) return true;
        return false;
    };

    // ---- which bone is which ----
    const auto matched = match_skeleton(g, skeleton, opt.bones);
    const auto in = skeleton_nodes(skeleton);
    std::vector<int> node_of(skeleton.nodes.size(), -1), bone_of(g.nodes.size(), -1);
    std::vector<BoneMatch::How> how(g.nodes.size(), BoneMatch::How::Same);
    std::map<std::string, int> bone_named;
    for (std::size_t i = 0; i < skeleton.nodes.size(); ++i)
        if (in[i]) bone_named.emplace(lower(skeleton.nodes[i].name), static_cast<int>(i));
    for (auto& [bone, m] : matched)
        if (in[bone]) node_of[bone] = static_cast<int>(m.node), bone_of[m.node] = static_cast<int>(bone), how[m.node] = m.how;
    auto bone = [&](const char* name) {  // matched, else -1
        auto it = bone_named.find(name);
        return it == bone_named.end() || node_of[static_cast<std::size_t>(it->second)] < 0 ? -1 : it->second;
    };
    std::size_t held = 0;  // bones of the game with a track, if only a still one: a pose is an animation, too
    for (std::size_t n = 0; n < g.nodes.size(); ++n) {
        if (g.nodes[n].mesh >= 0) continue;
        held += bone_of[n] >= 0 && (tracks[n].turn || tracks[n].place);
        if (!moving(n)) continue;
        ClipBone b{g.nodes[n].name, bone_of[n] < 0 ? "" : skeleton.nodes[static_cast<std::size_t>(bone_of[n])].name, how[n]};
        out.bones.push_back(std::move(b));
    }

    // ---- the face ----
    std::map<std::string, std::vector<std::pair<const GltfChannel*, std::size_t>>> by_shape;
    std::vector<std::string> names;
    for (auto& c : a.channels) {
        if (c.path != GltfChannel::Path::Weights) continue;
        const auto& targets = g.meshes[static_cast<std::size_t>(g.nodes[static_cast<std::size_t>(c.node)].mesh)].targets;
        for (std::size_t t = 0; t < targets.size(); ++t) {
            bool moves = false;
            for (std::size_t k = 0; k < c.times.size(); ++k) moves |= std::abs(c.values[k * targets.size() + t]) > 1e-3f;
            if (!moves) continue;
            if (!by_shape.contains(targets[t])) names.push_back(targets[t]);
            by_shape[targets[t]].push_back({&c, t});
        }
    }
    if (!names.empty()) {
        std::vector<std::size_t> unused;
        for (auto& s : match_shapes(names, opt.shapes, unused)) {
            std::vector<const std::vector<float>*> times;
            for (auto& [n, amount] : s.from) times.push_back(&by_shape[names[n]][0].first->times);
            MotionClip::Morph t;
            t.morph = s.game.name;
            for (float at : merged_times(times)) {
                double w = 0;
                for (auto& [n, amount] : s.from) {
                    auto& [c, column] = by_shape[names[n]][0];
                    w += amount * number_at(c->times, c->values, at, c->values.size() / c->times.size(), column);
                }
                t.times.push_back(static_cast<float>(at - first));
                t.weights.push_back(static_cast<float>(std::clamp(w, s.same ? -1.0 : 0.0, 1.0)));
            }
            out.clip.morphs.push_back(std::move(t));
        }
        for (auto n : unused) out.unused_shapes.push_back(names[n]);
    }
    if (!held || (out.bones.empty() && !out.clip.morphs.empty())) {
        if (!out.clip.morphs.empty()) return out;
        if (out.bones.empty()) throw MessageError({L("Nothing moves in the animation %1."), {a.name}});
        throw MessageError({L("No bone of the animation has a name X4Kit knows: say which bone is which."), {}});
    }

    // ---- the same skeleton at rest: the tracks as they are ----
    std::vector<Place> source_rest, game_rest = rest_places(skeleton);
    for (auto& m : gltf_global(g)) source_rest.push_back({turn_of(m), {m[12], m[13], m[14]}});
    const auto order = xac_order(skeleton);
    bool same = true, close = true;
    std::vector<char> plain(node_of.size(), 1);  // mirrored finger tips and scaled helpers are another thing in glTF
    for (std::size_t b = 0; b < plain.size(); ++b)
        for (float s : skeleton.nodes[b].scale) plain[b] = plain[b] && std::abs(s - 1) < 0.02f;
    for (std::size_t b = 0; b < node_of.size(); ++b) {
        if (node_of[b] < 0 || !plain[b]) continue;
        const auto n = static_cast<std::size_t>(node_of[b]);
        close &= length(source_rest[n].p - game_rest[b].p) < 0.001;
        const int up = skeleton.nodes[b].parent, over = g.nodes[n].parent;
        same &= degrees_between(source_rest[n].r, game_rest[b].r) < 0.1 && length(source_rest[n].p - game_rest[b].p) < 0.001;
        if (up >= 0) same &= over == node_of[static_cast<std::size_t>(up)];
        else for (int i = over; i >= 0; i = g.nodes[static_cast<std::size_t>(i)].parent) same &= !moving(static_cast<std::size_t>(i));
    }
    if (same) {
        for (std::size_t b = 0; b < node_of.size(); ++b) {
            if (node_of[b] < 0) continue;
            const auto& t = tracks[static_cast<std::size_t>(node_of[b])];
            if (!plain[b] && !t.turn && !t.place) continue;
            MotionClip::Bone o;
            o.bone = skeleton.nodes[b].name;
            const Place rest = skeleton.nodes[b].parent < 0 ? game_rest[b] : game_rest[static_cast<std::size_t>(skeleton.nodes[b].parent)].inverse() * game_rest[b];
            if (t.turn) o.rotation_times = shifted(t.turn->times), o.rotations = t.turn->values;
            else o.rotation_times = {0}, put(o.rotations, rest.r);
            if (t.place) o.position_times = shifted(t.place->times), o.positions = t.place->values;
            else o.position_times = {0}, put(o.positions, rest.p);
            out.clip.bones.push_back(std::move(o));
        }
        return out;
    }

    // ---- another rig: how each bone turns from its rest in the file, put onto the game's rest ----
    out.fitted = true;
    // the way the rig faces: from its right thigh (or arm) to the left is +x
    Q facing;
    for (auto [r, l] : {std::pair("bip01 r thigh", "bip01 l thigh"), std::pair("bip01 r upperarm", "bip01 l upperarm")})
        if (const int a_ = bone(r), b_ = bone(l); a_ >= 0 && b_ >= 0) {
            V3 side = source_rest[static_cast<std::size_t>(node_of[static_cast<std::size_t>(b_)])].p - source_rest[static_cast<std::size_t>(node_of[static_cast<std::size_t>(a_)])].p;
            side.y = 0;
            if (length(side) < 1e-4) continue;
            const double angle = std::atan2(-side.z, side.x);  // about y, from +x
            if (std::abs(angle) > 0.05) facing = {0, std::sin(-angle / 2), 0, std::cos(-angle / 2)};
            break;
        }
    auto source_places = [&](double t) {
        std::vector<Place> p(g.nodes.size());
        std::vector<std::array<double, 3>> scale(g.nodes.size());
        std::vector<char> done(g.nodes.size(), 0);
        std::vector<std::size_t> path;
        for (std::size_t s = 0; s < g.nodes.size(); ++s) {
            for (std::size_t i = s; !done[i];) {
                path.push_back(i);
                if (g.nodes[i].parent < 0) break;
                i = static_cast<std::size_t>(g.nodes[i].parent);
            }
            for (; !path.empty(); path.pop_back()) {
                const std::size_t i = path.back();
                const auto& n = g.nodes[i];
                const auto& k = tracks[i];
                Q r = turn_of(n.local);
                V3 o{n.local[12], n.local[13], n.local[14]}, z{n.scale[0], n.scale[1], n.scale[2]};
                if (k.turn) r = turn_at(k.turn->times, k.turn->values, t);
                if (k.place) o = place_at(k.place->times, k.place->values, t);
                if (k.scale) z = place_at(k.scale->times, k.scale->values, t);
                if (n.parent >= 0) {
                    const auto up = static_cast<std::size_t>(n.parent);
                    p[i] = p[up] * Place{r, {o.x * scale[up][0], o.y * scale[up][1], o.z * scale[up][2]}};
                    // (sizes that differ by axis under a turn cannot be kept as three numbers; rigs have one for all)
                    scale[i] = {scale[up][0] * z.x, scale[up][1] * z.y, scale[up][2] * z.z};
                } else {
                    p[i] = {facing * r, facing * o};
                    scale[i] = {z.x, z.y, z.z};
                }
                done[i] = 1;
            }
        }
        return p;
    };
    for (auto& p : source_rest) p = {facing * p.r, facing * p.p};
    auto src0 = [&](int b) -> const Place& { return source_rest[static_cast<std::size_t>(node_of[static_cast<std::size_t>(b)])]; };
    auto rest = [&](int b) -> const Place& { return game_rest[static_cast<std::size_t>(b)]; };

    const int pelvis = bone("bip01 pelvis") >= 0 ? bone("bip01 pelvis") : bone("bip01");
    struct Leg { int thigh = -1, calf = -1, foot = -1, toe = -1; bool whole() const { return thigh >= 0 && calf >= 0 && foot >= 0; } };
    const std::array<Leg, 2> legs{Leg{bone("bip01 l thigh"), bone("bip01 l calf"), bone("bip01 l foot"), bone("bip01 l toe0")}, Leg{bone("bip01 r thigh"), bone("bip01 r calf"), bone("bip01 r foot"), bone("bip01 r toe0")}};
    const bool biped = pelvis >= 0 && legs[0].whole() && legs[1].whole();
    if (!biped) close = false;

    // which bone carries a bone's joint: 3ds Max's biped hangs thighs on the spine and shoulders on the neck
    std::vector<int> carrier(skeleton.nodes.size(), -1);
    for (std::size_t b = 0; b < carrier.size(); ++b) {
        const std::string name = lower(skeleton.nodes[b].name);
        carrier[b] = skeleton.nodes[b].parent;
        auto named = [&](const char* n) { auto it = bone_named.find(n); return it == bone_named.end() ? carrier[b] : it->second; };
        if (name.ends_with(" thigh")) carrier[b] = named("bip01 pelvis");
        if (name.ends_with(" clavicle")) carrier[b] = named("bip01 spine2");
    }

    // turn[b]: from the game's rest to the file's rest. Both stand upright and face the same way, so what differs is how
    // arms, legs and fingers are held; joints of the trunk sit elsewhere in every rig and say nothing about posture
    std::vector<Q> turn(skeleton.nodes.size());
    if (!close)
        for (const auto i : order) {
            const int b = static_cast<int>(i), up = carrier[i];
            if (up >= 0) turn[i] = turn[static_cast<std::size_t>(up)];
            if (node_of[i] < 0) continue;
            const std::string name = lower(skeleton.nodes[i].name);
            const bool trunk = b == pelvis || name == "bip01" || name.starts_with("bip01 spine") || name == "bip01 neck" || name == "bip01 head" || name.ends_with(" clavicle");
            if (trunk) {
                turn[i] = {};
                continue;
            }
            const auto spec = bone_aim(name);
            int at = -1;
            if (spec) {
                for (auto& n : spec->at) if (at < 0) at = bone(n.c_str());
            } else {
                int children = 0;
                for (std::size_t c = 0; c < node_of.size(); ++c)
                    if (skeleton.nodes[c].parent == b && node_of[c] >= 0) at = static_cast<int>(c), ++children;
                if (children != 1) at = -1;
            }
            const bool flat = name.ends_with(" foot") || name.ends_with(" toe0");  // soles lie on the floor, however high the ankle
            if (flat) turn[i] = {};
            if (at < 0) continue;
            V3 to = src0(at).p - src0(b).p, from = rest(at).p - rest(b).p;
            if (flat) to.y = from.y = 0;
            if (length(to) < 1e-4 || length(from) < 1e-4) continue;
            to = unit(to), from = unit(from);
            if (spec && !spec->side_from.empty() && !flat)
                if (const int f = bone(spec->side_from.c_str()), t = bone(spec->side_to.c_str()); f >= 0 && t >= 0) {
                    auto frame = [](const V3& d, const V3& side) {
                        const V3 s = unit(side - d * dot(side, d));
                        return std::pair(from_columns(d, s, cross(d, s)), length(s) > 0.5);
                    };
                    const auto [x, ok_x] = frame(to, src0(t).p - src0(f).p);
                    const auto [y, ok_y] = frame(from, rest(t).p - rest(f).p);
                    if (ok_x && ok_y) {
                        turn[i] = x * y.inverse();
                        continue;
                    }
                }
            turn[i] = turn_between(unit(turn[i] * from), to) * turn[i];
        }

    // size: hips over ankles; without legs, all bones together
    double scale = 1;
    V3 shift;  // the file's floor place * scale + shift = the game's
    // what is held to the floor: the ball of the foot, on which one rolls when the heel is up already; without one the ankle
    std::array<int, 2> hold{};
    std::array<double, 2> height{};
    if (biped) {
        auto mid = [&](auto&& of, int a_, int b_) { return (of(a_).p + of(b_).p) * 0.5; };
        const V3 sh = mid(src0, legs[0].thigh, legs[1].thigh), sf = mid(src0, legs[0].foot, legs[1].foot);
        const V3 gh = mid(rest, legs[0].thigh, legs[1].thigh), gf = mid(rest, legs[0].foot, legs[1].foot);
        if (sh.y - sf.y > 1e-3 && !close) scale = (gh.y - gf.y) / (sh.y - sf.y);
        shift = gf - sf * scale;
        const bool toes = legs[0].toe >= 0 && legs[1].toe >= 0;
        for (std::size_t s = 0; s < 2; ++s) {
            hold[s] = toes ? legs[s].toe : legs[s].foot;
            height[s] = rest(hold[s]).p.y - src0(hold[s]).p.y * scale;
        }
    } else {
        double a_ = 0, b_ = 0;
        for (std::size_t b = 0; b < node_of.size(); ++b)
            if (const int up = skeleton.nodes[b].parent; node_of[b] >= 0 && up >= 0 && node_of[static_cast<std::size_t>(up)] >= 0)
                a_ += length(src0(static_cast<int>(b)).p - src0(up).p), b_ += length(rest(static_cast<int>(b)).p - rest(up).p);
        if (a_ > 1e-6 && b_ > 1e-6) scale = b_ / a_;
    }
    if (!(scale > 1e-5 && scale < 1e5)) throw Error("the animation's skeleton has no size");
    out.scale = static_cast<float>(scale);

    // ---- twist helpers ----
    // Split and Teladi hang the flesh of arms and thighs on helpers that sit beside the bone ("LThighTwist" next to "L Thigh"),
    // so no parent moves them. Measured in the game's own files: a helper points as its limb does and takes a share of the turn
    // about the limb's length, by thirds: upper arm and thigh from the trunk outwards, the forearm towards the hand
    struct Twist { int limb = -1, end = -1, first = -1, second = -1; };
    std::vector<Twist> twists;
    for (const char* side : {"l", "r"})
        for (auto [helper, limb, end] : {std::tuple("{}uparmtwist", "bip01 {} upperarm", ""), std::tuple("{}thightwist", "bip01 {} thigh", ""),
                                         std::tuple("{}calftwist", "bip01 {} calf", ""), std::tuple("{} foretwist", "bip01 {} forearm", "bip01 {} hand")}) {
            auto named = [&](const std::string& n) { auto it = bone_named.find(n); return it == bone_named.end() ? -1 : it->second; };
            auto fill = [&](const char* f) { return std::vformat(f, std::make_format_args(side)); };
            Twist w{named(fill(limb)), *end ? named(fill(end)) : -1, -1, -1};
            for (const char* pre : {"bip01 ", "bip "}) {  // (the Teladi's are "bip LThighTwist" under "Bip01" bones)
                if (w.first < 0) w.first = named(pre + fill(helper));
                if (w.second < 0) w.second = named(pre + fill(helper) + "1");
            }
            if (w.limb < 0 || w.first < 0 || node_of[static_cast<std::size_t>(w.first)] >= 0 || (*end && w.end < 0)) continue;
            if (w.second >= 0 && (skeleton.nodes[static_cast<std::size_t>(w.second)].parent != w.first || node_of[static_cast<std::size_t>(w.second)] >= 0)) w.second = -1;
            twists.push_back(w);
        }
    auto about_x = [](double angle) { return Q{std::sin(angle / 2), 0, 0, std::cos(angle / 2)}; };

    // ---- every moment ----
    const int frames = std::max(1, static_cast<int>(std::ceil(duration * 30 - 1e-3)));
    std::vector<char> write(skeleton.nodes.size(), 0);
    for (std::size_t b = 0; b < write.size(); ++b) {
        const std::string name = lower(skeleton.nodes[b].name);
        write[b] = in[b] && plain[b] && (node_of[b] >= 0 || name.ends_with(" thigh") || name.ends_with(" clavicle") || skeleton.nodes[b].parent < 0);
        // what hangs on a joint another bone carries moves against its parent although no bone of the file says so
    }
    for (auto& w : twists)
        for (int b : {w.first, w.second})
            if (b >= 0) write[static_cast<std::size_t>(b)] = plain[static_cast<std::size_t>(b)];
    std::vector<MotionClip::Bone> made(skeleton.nodes.size());
    std::vector<Q> before(skeleton.nodes.size());
    std::array<V3, 2> foot_source{}, foot_game{};
    double slid = 0;
    std::size_t planted = 0;
    // from the pelvis upwards to the root: these move as the pelvis does
    std::vector<int> above;
    if (pelvis >= 0)
        for (int i = skeleton.nodes[static_cast<std::size_t>(pelvis)].parent; i >= 0; i = skeleton.nodes[static_cast<std::size_t>(i)].parent) above.push_back(i);
    for (int f = 0; f <= frames; ++f) {
        const double t = std::min(duration, f / 30.0);
        const auto src = source_places(first + t);
        std::vector<Place> game(skeleton.nodes.size());
        auto now = [&](int b) -> const Place& { return src[static_cast<std::size_t>(node_of[static_cast<std::size_t>(b)])]; };
        auto turned = [&](int b) { return unit(now(b).r * src0(b).r.inverse() * turn[static_cast<std::size_t>(b)] * rest(b).r); };
        if (pelvis >= 0) {
            Place& p = game[static_cast<std::size_t>(pelvis)];
            p.r = turned(pelvis);
            if (biped) {
                // the middle between the thighs goes where the file's does; the pelvis joint itself sits at another height in
                // every rig
                const V3 hips = (now(legs[0].thigh).p + now(legs[1].thigh).p) * (0.5 * scale) + shift;
                const V3 off = (rest(legs[0].thigh).p + rest(legs[1].thigh).p) * 0.5 - rest(pelvis).p;
                p.p = hips - p.r * (rest(pelvis).r.inverse() * off);
            } else {
                p.p = rest(pelvis).p + (now(pelvis).p - src0(pelvis).p) * scale;
            }
            int below = pelvis;
            for (int i : above) {
                game[static_cast<std::size_t>(i)] = game[static_cast<std::size_t>(below)] * (rest(i).inverse() * rest(below)).inverse();
                below = i;
            }
        }
        for (const auto i : order) {
            const int b = static_cast<int>(i);
            if (b == pelvis || std::find(above.begin(), above.end(), b) != above.end()) continue;
            const int up = carrier[i];
            if (up < 0) {
                game[i] = rest(b);
                if (node_of[i] >= 0) game[i] = {turned(b), rest(b).p + (now(b).p - src0(b).p) * scale};
                continue;
            }
            // (the lowest spine bone is a carrier's child, and so on: `order` has every parent before its children, and a
            // thigh or shoulder comes after the bones that carry it)
            const Place& on = game[static_cast<std::size_t>(up)];
            game[i] = on * (rest(up).inverse() * rest(b));
            if (node_of[i] >= 0) game[i].r = turned(b);
        }
        if (biped)
            for (std::size_t s = 0; s < 2; ++s) {
                // feet go where the file's do, so what stands still there stands still here: thigh and calf give way
                const Leg& l = legs[s];
                Place &thigh = game[static_cast<std::size_t>(l.thigh)], &calf = game[static_cast<std::size_t>(l.calf)], &foot = game[static_cast<std::size_t>(l.foot)];
                V3 want = now(hold[s]).p * scale;
                want = {want.x + shift.x, want.y + height[s], want.z + shift.z};
                if (hold[s] != l.foot) want = want - foot.r * (rest(l.foot).r.inverse() * (rest(l.toe).p - rest(l.foot).p));
                const V3 knee = thigh.r * (rest(l.thigh).r.inverse() * (rest(l.calf).p - rest(l.thigh).p)) + thigh.p;
                const V3 heel = calf.r * (rest(l.calf).r.inverse() * (rest(l.foot).p - rest(l.calf).p)) + knee;
                const double a_ = length(knee - thigh.p), b_ = length(heel - knee);
                const double d = std::clamp(length(want - thigh.p), std::abs(a_ - b_) + 1e-4, (a_ + b_) * 0.9998);
                const V3 along = unit(want - thigh.p, unit(heel - thigh.p));
                V3 bend = (knee - thigh.p) - along * dot(knee - thigh.p, along);
                if (length(bend) < 1e-4) bend = foot.r * (rest(l.foot).r.inverse() * V3{0, 0, 1}), bend = bend - along * dot(bend, along);
                bend = unit(bend);
                const double c = (a_ * a_ + d * d - b_ * b_) / (2 * d), h = std::sqrt(std::max(0.0, a_ * a_ - c * c));
                const V3 new_knee = thigh.p + along * c + bend * h, new_heel = thigh.p + along * d;
                thigh.r = turn_between(unit(knee - thigh.p), unit(new_knee - thigh.p)) * thigh.r;
                calf.r = turn_between(unit(heel - knee), unit(new_heel - new_knee)) * calf.r;
                calf.p = new_knee;
                // what hangs on thigh and calf without a movement of its own (a horse-like leg's extra joint, twist helpers)
                for (const auto i : order)
                    if (const int up = skeleton.nodes[i].parent; node_of[i] < 0 && up >= 0) {
                        int leg = up;
                        while (leg >= 0 && leg != l.thigh && leg != l.foot) leg = skeleton.nodes[static_cast<std::size_t>(leg)].parent;
                        if (leg == l.thigh) game[i] = game[static_cast<std::size_t>(up)] * (rest(up).inverse() * rest(static_cast<int>(i)));
                    }
                const Place old = foot;
                foot.p = new_heel;
                for (const auto i : order)  // toes and what else hangs on the foot, knee helpers
                    for (int up = skeleton.nodes[i].parent; up >= 0; up = skeleton.nodes[static_cast<std::size_t>(up)].parent)
                        if (up == l.foot) {
                            game[i].p = game[i].p + (foot.p - old.p);
                            break;
                        }
                const V3 here = now(hold[s]).p * scale, there = game[static_cast<std::size_t>(hold[s])].p;
                if (f && length(here - foot_source[s]) * 30 < 0.05) slid += length((there - foot_game[s]) - (here - foot_source[s])) * 30, ++planted;
                foot_source[s] = here, foot_game[s] = there;
            }
        for (auto& w : twists) {
            const Place& limb = game[static_cast<std::size_t>(w.limb)];
            // how far `b` turned about its length since rest, seen from the bone that carries it
            auto turned_by = [&](int b, int from) {
                Q q = (rest(from).r.inverse() * rest(b).r).inverse() * (game[static_cast<std::size_t>(from)].r.inverse() * game[static_cast<std::size_t>(b)].r);
                if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
                return 2 * std::atan2(q.x, q.w);
            };
            const int on = carrier[static_cast<std::size_t>(w.limb)];
            const double by = (w.end >= 0 ? turned_by(w.end, w.limb) : on >= 0 ? turned_by(w.limb, on) : 0) / 3;
            Place& one = game[static_cast<std::size_t>(w.first)];
            one = limb * Place{about_x(w.end >= 0 ? by : -2 * by), {}} * (rest(w.limb).inverse() * rest(w.first));
            if (w.second >= 0) game[static_cast<std::size_t>(w.second)] = one * (rest(w.first).inverse() * rest(w.second)) * Place{about_x(by), {}};
        }
        for (std::size_t b = 0; b < made.size(); ++b) {
            if (!write[b]) continue;
            const int up = skeleton.nodes[b].parent;
            const Place local = up < 0 ? game[b] : game[static_cast<std::size_t>(up)].inverse() * game[b];
            Q r = unit(local.r);
            if (dot(r, before[b]) < 0) r = {-r.x, -r.y, -r.z, -r.w};
            before[b] = r;
            made[b].rotation_times.push_back(static_cast<float>(t)), made[b].position_times.push_back(static_cast<float>(t));
            put(made[b].rotations, r), put(made[b].positions, local.p);
        }
    }
    if (planted) out.slide = slid / static_cast<double>(planted) * 100;
    for (std::size_t b = 0; b < made.size(); ++b) {
        if (!write[b]) continue;
        made[b].bone = skeleton.nodes[b].name;
        out.clip.bones.push_back(std::move(made[b]));
    }
    // what will stand stiff because the file has nothing for it
    if (biped)
        for (const char* n : {"bip01 spine1", "bip01 head", "bip01 l upperarm", "bip01 l forearm", "bip01 l hand", "bip01 r upperarm", "bip01 r forearm", "bip01 r hand"})
            if (auto it = bone_named.find(n); it != bone_named.end() && node_of[static_cast<std::size_t>(it->second)] < 0)
                if (std::string_view(n) != "bip01 spine1" || (bone("bip01 spine") < 0 && bone("bip01 spine2") < 0))
                    out.notes.push_back({L("The file has no bone for %1: it stays at rest."), {skeleton.nodes[static_cast<std::size_t>(it->second)].name}});
    if (!biped && bone_named.contains("bip01 l thigh"))
        out.notes.push_back({L("The file has no complete legs, so the feet are not held to the floor."), {}});
    return out;
}

// ---- changes ----

void trim_clip(MotionClip& c, float from, float to, float speed) {
    check(c);
    if (!(speed >= 0.05f && speed <= 20)) throw MessageError({L("The speed must lie between 5 % and 2000 %."), {}});
    from = std::clamp(from, 0.0f, c.duration);
    to = std::clamp(to, 0.0f, c.duration);
    if (!(to - from > 0.03f) && c.duration > 0.03f) throw MessageError({L("Nothing is left of the animation: the end must come after the beginning."), {}});
    if (from == 0 && to == c.duration && speed == 1) return;
    auto cut = [&](std::vector<float>& times, std::vector<float>& values, auto&& at) {
        if (times.empty()) return;
        std::vector<float> t{0}, v;
        at(times, values, from, v);
        const std::size_t comps = v.size();
        if (times.size() > 1) {
            for (std::size_t i = 0; i < times.size(); ++i)
                if (times[i] > from + 1e-5f && times[i] < to - 1e-5f) {
                    t.push_back((times[i] - from) / speed);
                    v.insert(v.end(), values.begin() + static_cast<std::ptrdiff_t>(i * comps), values.begin() + static_cast<std::ptrdiff_t>((i + 1) * comps));
                }
            t.push_back((to - from) / speed);
            at(times, values, to, v);
        }
        times = std::move(t), values = std::move(v);
    };
    for (auto& b : c.bones) {
        cut(b.rotation_times, b.rotations, [](auto& t, auto& v, float at, auto& o) { put(o, turn_at(t, v, at)); });
        cut(b.position_times, b.positions, [](auto& t, auto& v, float at, auto& o) { put(o, place_at(t, v, at)); });
    }
    for (auto& m : c.morphs) cut(m.times, m.weights, [](auto& t, auto& v, float at, auto& o) { o.push_back(static_cast<float>(number_at(t, v, at))); });
    c.duration = (to - from) / speed;
}

void loop_clip(MotionClip& c, float seconds) {
    check(c);
    const double span = std::clamp<double>(seconds, 0, c.duration * 0.5);
    if (span < 0.02) return;
    const double begin = c.duration - span;
    auto share = [&](double t) {  // 0 before the last seconds, 1 at the end, without a jolt at either
        const double u = std::clamp((t - begin) / span, 0.0, 1.0);
        return u * u * (3 - 2 * u);
    };
    // (keys at every frame of the last seconds: a change that is no straight line needs them)
    auto dense = [&](std::vector<float>& times, std::vector<float>& values, auto&& at) {
        std::vector<float> more;
        for (double t = begin; t < c.duration; t += 1.0 / 30) more.push_back(static_cast<float>(t));
        more.push_back(c.duration);
        const auto all = merged_times({&times, &more});
        std::vector<float> v;
        for (float t : all) at(times, values, t, v);
        times = all, values = std::move(v);
    };
    for (auto& b : c.bones) {
        if (b.rotation_times.size() > 1) {
            dense(b.rotation_times, b.rotations, [](auto& t, auto& v, float at, auto& o) { put(o, turn_at(t, v, at)); });
            const Q lead = turn_at(b.rotation_times, b.rotations, 0) * turn_at(b.rotation_times, b.rotations, c.duration).inverse();
            std::vector<float> v;
            for (float t : b.rotation_times) put(v, unit(slerp({}, lead, share(t)) * turn_at(b.rotation_times, b.rotations, t)));
            b.rotations = std::move(v);
        }
        if (b.position_times.size() > 1) {
            dense(b.position_times, b.positions, [](auto& t, auto& v, float at, auto& o) { put(o, place_at(t, v, at)); });
            V3 lead = place_at(b.position_times, b.positions, 0) - place_at(b.position_times, b.positions, c.duration);
            if (length({lead.x, 0, lead.z}) > 0.15) lead.x = lead.z = 0;  // somebody who walks does not come back
            std::vector<float> v;
            for (float t : b.position_times) put(v, place_at(b.position_times, b.positions, t) + lead * share(t));
            b.positions = std::move(v);
        }
    }
    for (auto& m : c.morphs) {
        if (m.times.size() < 2) continue;
        dense(m.times, m.weights, [](auto& t, auto& v, float at, auto& o) { o.push_back(static_cast<float>(number_at(t, v, at))); });
        const double lead = m.weights.front() - m.weights.back();
        for (std::size_t i = 0; i < m.times.size(); ++i) m.weights[i] = static_cast<float>(m.weights[i] + lead * share(m.times[i]));
    }
}

Travel clip_travel(const MotionClip& c, const XacActor& skeleton) {
    Travel t;
    if (const auto* b = find_track(c, root_bone(skeleton)); b && b->position_times.size() > 1) {
        const std::size_t n = b->positions.size();
        t.total = {b->positions[n - 3] - b->positions[0], b->positions[n - 1] - b->positions[2]};
        if (c.duration > 0) t.speed = std::hypot(t.total[0], t.total[1]) / c.duration;
    }
    return t;
}

void set_travel(MotionClip& c, const XacActor& skeleton, float metres) {
    const auto now = clip_travel(c, skeleton).total;
    const std::string root = root_bone(skeleton);
    for (auto& b : c.bones) {
        if (lower(b.bone) != root || b.position_times.empty() || c.duration <= 0) continue;
        const float way = std::hypot(now[0], now[1]);
        const float x = way > 0.05f ? now[0] / way : 0, z = way > 0.05f ? now[1] / way : 1;
        if (b.position_times.size() == 1) {
            const auto p = b.positions;
            b.position_times.push_back(c.duration);
            b.positions.insert(b.positions.end(), p.begin(), p.end());
        }
        for (std::size_t i = 0; i < b.position_times.size(); ++i) {
            const float f = b.position_times[i] / c.duration;
            b.positions[i * 3] += (metres * x - now[0]) * f;
            b.positions[i * 3 + 2] += (metres * z - now[1]) * f;
        }
    }
}

void align_start(MotionClip& c, const MotionClip& like) {
    for (auto& b : c.bones) {
        const std::string name = lower(b.bone);
        if (name != "bip01" || b.positions.empty()) continue;
        const auto* o = find_track(like, name);
        if (!o || o->positions.empty()) return;
        const float x = o->positions[0] - b.positions[0], z = o->positions[2] - b.positions[2];
        for (std::size_t i = 0; i < b.positions.size(); i += 3) b.positions[i] += x, b.positions[i + 2] += z;
    }
}

void reduce_clip(MotionClip& c) {
    check(c);
    // from each kept key the farthest one from which a straight line still fits every key between
    auto thin = [](std::vector<float>& times, std::vector<float>& values, std::size_t comps, auto&& fits) {
        const std::size_t n = times.size();
        if (n < 2) return;
        std::vector<std::size_t> keep{0};
        while (keep.back() + 1 < n) {
            const std::size_t i = keep.back();
            std::size_t good = i + 1;
            for (std::size_t j = i + 2; j < n && j <= i + 90; ++j) {
                bool ok = true;
                for (std::size_t k = i + 1; k < j && ok; ++k) {
                    const double gap = static_cast<double>(times[j]) - times[i];
                    ok = fits(i, j, k, gap > 1e-9 ? (static_cast<double>(times[k]) - times[i]) / gap : 0);
                }
                if (!ok) break;
                good = j;
            }
            keep.push_back(good);
        }
        std::vector<float> t, v;
        for (auto k : keep) {
            t.push_back(times[k]);
            v.insert(v.end(), values.begin() + static_cast<std::ptrdiff_t>(k * comps), values.begin() + static_cast<std::ptrdiff_t>((k + 1) * comps));
        }
        if (keep.size() == 2 && fits(0, n - 1, n - 1, 0)) t.resize(1), v.resize(comps);  // (it rests)
        times = std::move(t), values = std::move(v);
    };
    for (auto& b : c.bones) {
        auto q = [&](std::size_t k) { return Q{b.rotations[k * 4], b.rotations[k * 4 + 1], b.rotations[k * 4 + 2], b.rotations[k * 4 + 3]}; };
        auto p = [&](std::size_t k) { return V3{b.positions[k * 3], b.positions[k * 3 + 1], b.positions[k * 3 + 2]}; };
        thin(b.rotation_times, b.rotations, 4, [&](std::size_t i, std::size_t j, std::size_t k, double f) { return degrees_between(slerp(q(i), q(j), f), q(k)) < 0.02; });
        thin(b.position_times, b.positions, 3, [&](std::size_t i, std::size_t j, std::size_t k, double f) { return length(p(i) + (p(j) - p(i)) * f - p(k)) < 0.0001; });
    }
    for (auto& m : c.morphs)
        thin(m.times, m.weights, 1, [&](std::size_t i, std::size_t j, std::size_t k, double f) { return std::abs(m.weights[i] + (m.weights[j] - m.weights[i]) * f - m.weights[k]) < 0.0005; });
}

}  // namespace x4
