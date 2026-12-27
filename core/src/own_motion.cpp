// Animations of the modder's own on an imported ship: which nodes of the model move, where they are over time, and the
// tracks, connections' states and mission script that come of it (own_motion.h, docs/SHIPS.md, docs/formats/ani.md)
#include "own_motion.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <numbers>
#include <set>

#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/gamefs.h"

namespace x4 {
namespace {

using V3 = std::array<float, 3>;
using Path = GltfChannel::Path;

constexpr float kRate = 30;  // the game's frames a second (docs/formats/ani.md)

float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
V3 unit(Axis a) {
    const int i = static_cast<int>(a);
    V3 v{};
    v[static_cast<std::size_t>(i / 2)] = i % 2 ? -1.0f : 1.0f;
    return v;
}

GltfMatrix rotation_matrix(const std::array<float, 4>& q) {
    const Transform t{{}, q};
    GltfMatrix m{};
    m[15] = 1;
    for (std::size_t c = 0; c < 3; ++c) {
        V3 e{};
        e[c] = 1;
        const auto v = t.rotate(e);
        for (std::size_t r = 0; r < 3; ++r) m[c * 4 + r] = v[r];
    }
    return m;
}

std::array<float, 4> quaternion(const V3& X, const V3& Y, const V3& Z) {  // of the matrix with these columns
    const float t = X[0] + Y[1] + Z[2];
    std::array<float, 4> q;
    if (t > 0) q = {Y[2] - Z[1], Z[0] - X[2], X[1] - Y[0], t + 1};
    else if (X[0] >= Y[1] && X[0] >= Z[2]) q = {1 + X[0] - Y[1] - Z[2], X[1] + Y[0], Z[0] + X[2], Y[2] - Z[1]};
    else if (Y[1] >= Z[2]) q = {X[1] + Y[0], 1 - X[0] + Y[1] - Z[2], Y[2] + Z[1], Z[0] - X[2]};
    else q = {Z[0] + X[2], Y[2] + Z[1], 1 - X[0] - Y[1] + Z[2], X[1] - Y[0]};
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(l > 1e-9f)) return {0, 0, 0, 1};
    for (auto& x : q) x /= l;
    return q;
}

const GltfChannel* channel(const GltfAnimation& clip, int node, Path path) {
    for (auto& c : clip.channels)
        if (c.node == node && c.path == path && !c.times.empty() && c.values.size() >= c.times.size() * (path == Path::Rotation ? 4u : 3u)) return &c;
    return nullptr;
}

std::array<float, 4> sample(const GltfChannel& c, float time) {  // 3 or 4 numbers, straight between the keys
    const std::size_t n = c.path == Path::Rotation ? 4 : 3;
    const auto after = std::upper_bound(c.times.begin(), c.times.end(), time) - c.times.begin();
    const auto b = std::min<std::size_t>(static_cast<std::size_t>(after), c.times.size() - 1), a = after > 0 ? std::min<std::size_t>(static_cast<std::size_t>(after) - 1, b) : 0;
    const float span = c.times[b] - c.times[a];
    float s = span > 1e-9f ? std::clamp((time - c.times[a]) / span, 0.0f, 1.0f) : 0;
    std::array<float, 4> p{}, q{}, out{};
    for (std::size_t k = 0; k < n; ++k) p[k] = c.values[a * n + k], q[k] = c.values[b * n + k];
    float r = 1 - s;
    if (n == 4) {  // the short way round at an even speed
        float d = p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3];
        if (d < 0) {
            for (auto& x : q) x = -x;
            d = -d;
        }
        if (d < 0.9995f) {
            const float w = std::acos(d), sw = std::sin(w);
            r = std::sin((1 - s) * w) / sw, s = std::sin(s * w) / sw;
        }
    }
    float l = 0;
    for (std::size_t k = 0; k < n; ++k) out[k] = p[k] * r + q[k] * s, l += out[k] * out[k];
    if (n == 4) {
        if (!(l > 1e-12f)) return {0, 0, 0, 1};
        for (auto& x : out) x /= std::sqrt(l);
    }
    return out;
}

struct Span {
    float begin = 0, end = 0;
};
Span span_of(const GltfAnimation& clip) {
    Span s{std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
    for (auto& c : clip.channels)
        if (c.path != Path::Weights && !c.times.empty()) s.begin = std::min(s.begin, c.times.front()), s.end = std::max(s.end, c.times.back());
    return s.end >= s.begin ? s : Span{};
}

// a node's local matrix with its animation's values; what a clip leaves out is as in the file, a mirroring included
GltfMatrix local_at(const GltfNode& node, const GltfChannel* t, const GltfChannel* r, const GltfChannel* s, float time) {
    if (!t && !r && !s) return node.local;
    GltfMatrix shape = node.local;  // size (and shear) alone: the turn taken off
    shape[12] = shape[13] = shape[14] = 0;
    const auto q = node.rotation;
    shape = gltf_mul(rotation_matrix({-q[0], -q[1], -q[2], q[3]}), shape);
    if (s) {
        const auto v = sample(*s, time);
        shape = {v[0], 0, 0, 0, 0, v[1], 0, 0, 0, 0, v[2], 0, 0, 0, 0, 1};
    }
    GltfMatrix m = gltf_mul(rotation_matrix(r ? sample(*r, time) : q), shape);
    const auto at = t ? sample(*t, time) : std::array<float, 4>{node.local[12], node.local[13], node.local[14], 0};
    m[12] = at[0], m[13] = at[1], m[14] = at[2];
    return m;
}

bool changes(const GltfChannel& c) {
    if (c.path == Path::Weights) return false;
    const std::size_t n = c.path == Path::Rotation ? 4 : 3;
    for (std::size_t k = n; k + n <= c.values.size(); k += n) {
        float same = 0, turned = 0;  // (q and -q are one turn)
        for (std::size_t i = 0; i < n; ++i) same += std::abs(c.values[k + i] - c.values[i]), turned += std::abs(c.values[k + i] + c.values[i]);
        if (same > 1e-4f && (n == 3 || turned > 1e-4f)) return true;
    }
    return false;
}

std::string part_name(std::string_view object, std::set<std::string>& used) {
    std::string n = "part_own_";
    for (char c : object.substr(0, 36)) {
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        n += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
    }
    if (n.size() == 9) n += "piece";
    std::string out = n;
    for (int k = 2; !used.insert(out).second; ++k) out = n + "_" + std::to_string(k);
    return out;
}

AniKey key(const V3& value, float time) {
    AniKey k;
    k.value = value, k.time = time, k.interpolation = {2, 2, 2};
    return k;
}

// only the keys that a straight line between their neighbours does not give as well
std::vector<AniKey> thinned(const std::vector<AniKey>& keys, float tolerance) {
    if (keys.size() < 3) return keys;
    std::vector<char> keep(keys.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<std::size_t, std::size_t>> todo = {{0, keys.size() - 1}};
    while (!todo.empty()) {
        const auto [a, b] = todo.back();
        todo.pop_back();
        float most = tolerance;
        std::size_t at = 0;
        for (std::size_t i = a + 1; i < b; ++i) {
            const float s = (keys[i].time - keys[a].time) / (keys[b].time - keys[a].time);
            for (std::size_t k = 0; k < 3; ++k)
                if (const float off = std::abs(keys[a].value[k] + (keys[b].value[k] - keys[a].value[k]) * s - keys[i].value[k]); off > most) most = off, at = i;
        }
        if (at) keep[at] = 1, todo.push_back({a, at}), todo.push_back({at, b});
    }
    std::vector<AniKey> out;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keep[i]) out.push_back(keys[i]);
    return out;
}

// from one value to another, gently off and gently on as the game's landing gears go: handles level with their keys
std::vector<AniKey> eased(const std::vector<V3>& values, float seconds) {
    std::vector<AniKey> out;
    const float step = seconds / static_cast<float>(values.size() - 1);
    for (std::size_t i = 0; i < values.size(); ++i) {
        auto k = key(values[i], step * static_cast<float>(i));
        k.interpolation = {5, 5, 5};
        for (std::size_t a = 0; a < 3; ++a) {
            const std::array<float, 4> handles = {k.time + step / 3, k.value[a], k.time - step / 3, k.value[a]};
            std::memcpy(k.rest.data() + a * 16, handles.data(), 16);
        }
        out.push_back(k);
    }
    return out;
}

std::vector<AniKey> backwards(std::vector<AniKey> keys, float seconds) {
    std::reverse(keys.begin(), keys.end());
    for (auto& k : keys) {
        k.time = seconds - k.time;
        for (std::size_t a = 0; a < 3; ++a) {
            std::array<float, 4> h;
            std::memcpy(h.data(), k.rest.data() + a * 16, 16);
            h = {seconds - h[2], h[3], seconds - h[0], h[1]};
            std::memcpy(k.rest.data() + a * 16, h.data(), 16);
        }
    }
    return keys;
}

}  // namespace

const char* to_string(MoveWhen w) {
    static const char* n[] = {"landing", "always", "travel", "boost", "script"};
    return n[static_cast<int>(w)];
}
MoveWhen parse_move_when(std::string_view s) {
    for (auto w : {MoveWhen::Landing, MoveWhen::Always, MoveWhen::Travel, MoveWhen::Boost, MoveWhen::Script})
        if (s == to_string(w)) return w;
    throw Error("no such occasion: " + std::string(s) + " (landing, always, travel, boost, script)");
}

// libraries/animation_sequences.xml has the states and what leads from one to the next; a state it does not know does nothing
std::vector<std::string> move_states(MoveWhen when) {
    if (when == MoveWhen::Always) return {"loop"};
    if (when == MoveWhen::Landing) return {"landinggears_inactive", "landinggears_activating", "landinggears_active", "landinggears_deactivating"};
    return {"deactivated", "activating", "active", "deactivating"};
}
std::string move_group(MoveWhen when) { return when == MoveWhen::Landing || when == MoveWhen::Always ? std::string() : kMoveGroup + std::string(to_string(when)); }

OwnMotions read_own_motions(const GltfFile& model, const ShipImportOptions& o) {
    OwnMotions out;
    const std::size_t n = model.nodes.size();
    out.part_at.assign(n, -1);
    std::vector<char> meshed(n, 0);  // has a mesh or carries one
    std::vector<int> depth(n, 0);
    out.global = gltf_global(model);  // (refuses a cycle, so the walks below end)
    for (std::size_t i = 0; i < n; ++i)
        if (model.nodes[i].mesh >= 0)
            for (int at = static_cast<int>(i); at >= 0 && !meshed[static_cast<std::size_t>(at)]; at = model.nodes[static_cast<std::size_t>(at)].parent) meshed[static_cast<std::size_t>(at)] = 1;

    std::vector<std::pair<int, int>> found;  // node, clip
    std::set<std::string> clip_names;
    for (std::size_t c = 0; c < model.clips.size(); ++c) {
        const auto& clip = model.clips[c];
        std::set<int> moves, resized;
        for (auto& ch : clip.channels) {
            if (ch.node < 0 || ch.node >= static_cast<int>(n) || !meshed[static_cast<std::size_t>(ch.node)] || !changes(ch)) continue;
            (ch.path == Path::Scale ? resized : moves).insert(ch.node);
        }
        if (moves.empty() || !clip_names.insert(clip.name).second) continue;
        const auto span = span_of(clip);
        ShipFit::Clip listed{clip.name, span.end - span.begin, {}};
        for (int m : moves) listed.moves.push_back(model.nodes[static_cast<std::size_t>(m)].name);
        out.clips.push_back(std::move(listed));
        if (!o.clips.contains(clip.name)) continue;
        if (!(span.end - span.begin <= kMaxMoveSeconds))
            throw MessageError({L("The animation %1 is %2 seconds long; a moving part may take %3 at most."), {clip.name, std::format("{:.0f}", span.end - span.begin), std::format("{:.0f}", kMaxMoveSeconds)}});
        for (int m : moves) {
            const auto taken = std::find_if(found.begin(), found.end(), [&](auto& f) { return f.first == m; });
            const auto& object = model.nodes[static_cast<std::size_t>(m)].name;
            if (taken != found.end()) out.checks.push_back({L("The object %1 moves in two of the chosen animations: only %2 is used for it."), {object, model.clips[static_cast<std::size_t>(taken->second)].name}});
            else found.push_back({m, static_cast<int>(c)});
        }
        if (!resized.empty()) out.checks.push_back({L("The animation %1 changes sizes. The game's part stays as large as it is; only turns and ways are taken."), {clip.name}});
    }
    for (auto& [name, use] : o.clips)
        if (!clip_names.contains(name)) out.checks.push_back({L("The model has no animation %1 that moves something."), {name}});
    for (auto& [name, pose] : o.poses) {
        bool any = false;
        for (std::size_t i = 0; i < n; ++i) {
            if (!meshed[i] || model.nodes[i].name != name) continue;
            any = true;
            if (std::none_of(found.begin(), found.end(), [&](auto& f) { return f.first == static_cast<int>(i); })) found.push_back({static_cast<int>(i), -1});
        }
        if (!any) out.checks.push_back({L("The model has no object %1 that could move."), {name}});
    }
    if (found.empty()) return out;
    if (found.size() > kMaxOwnParts) throw MessageError({L("%1 objects of the model would move on their own; %2 can."), {std::to_string(found.size()), std::to_string(kMaxOwnParts)}});

    // parents first
    for (auto& [node, clip] : found)
        for (int at = model.nodes[static_cast<std::size_t>(node)].parent; at >= 0; at = model.nodes[static_cast<std::size_t>(at)].parent) ++depth[static_cast<std::size_t>(node)];
    std::sort(found.begin(), found.end(), [&](auto& a, auto& b) {
        const int da = depth[static_cast<std::size_t>(a.first)], db = depth[static_cast<std::size_t>(b.first)];
        return da != db ? da < db : a.first < b.first;
    });
    std::set<std::string> used;
    for (auto& [node, clip] : found) {
        OwnMotions::Part p;
        p.node = node, p.clip = clip;
        p.object = model.nodes[static_cast<std::size_t>(node)].name;
        p.name = part_name(p.object, used);
        if (clip >= 0) {
            p.clip_name = model.clips[static_cast<std::size_t>(clip)].name;
            p.when = o.clips.at(p.clip_name).when, p.reverse = o.clips.at(p.clip_name).reverse;
        } else {
            p.pose = o.poses.at(p.object), p.when = p.pose.when;
        }
        // (a script's trigger for one part reaches what it hangs on and what hangs on it: X4.exe 9.00, 1169de0, 880e00)
        for (int at = model.nodes[static_cast<std::size_t>(node)].parent; at >= 0; at = model.nodes[static_cast<std::size_t>(at)].parent)
            if (const int up = out.part_at[static_cast<std::size_t>(at)]; up >= 0) {
                const auto& above = out.parts[static_cast<std::size_t>(up)];
                if (!move_group(p.when).empty() && !move_group(above.when).empty() && p.when != above.when)
                    out.checks.push_back({L("%1 hangs on %2 and they move on different occasions: the game would move both each time. Choose the same one for them."), {p.object, above.object}});
            }
        for (int at = model.nodes[static_cast<std::size_t>(node)].parent; at >= 0 && p.parent < 0; at = model.nodes[static_cast<std::size_t>(at)].parent) p.parent = out.part_at[static_cast<std::size_t>(at)];
        out.part_at[static_cast<std::size_t>(node)] = static_cast<int>(out.parts.size());
        out.parts.push_back(std::move(p));
    }
    // in flight: where each animation has its nodes as it begins, whatever the file shows them at
    GltfFile flying;  // (the nodes alone)
    flying.nodes = model.nodes;
    std::set<int> clips;
    for (auto& p : out.parts)
        if (p.clip >= 0 && clips.insert(p.clip).second) {
            const auto& clip = model.clips[static_cast<std::size_t>(p.clip)];
            const auto span = span_of(clip);
            const float at = p.reverse ? span.end : span.begin;
            std::set<int> nodes;
            for (auto& ch : clip.channels)
                if (ch.node >= 0 && ch.node < static_cast<int>(n) && ch.path != Path::Weights) nodes.insert(ch.node);
            for (int i : nodes) {
                auto& node = flying.nodes[static_cast<std::size_t>(i)];
                node.local = local_at(model.nodes[static_cast<std::size_t>(i)], channel(clip, i, Path::Translation), channel(clip, i, Path::Rotation), channel(clip, i, Path::Scale), at);
            }
        }
    out.global = gltf_global(flying);
    return out;
}

void place_own_motions(const OwnMotions& own, const GltfFile& model, const ShipImportOptions& o, ShipFit& fit) {
    if (own.parts.empty()) return;
    const V3 F = unit(o.forward), U = unit(o.up), R = cross(F, U);
    // a node's place in the game, without its size: the axes (and a mirroring) changed on both sides of its turn
    auto place = [&](const GltfMatrix& g) {
        V3 X = {g[0], g[1], g[2]}, Y = {g[4], g[5], g[6]};
        const V3 Z0 = {g[8], g[9], g[10]};
        Transform t;
        const V3 at = {g[12], g[13], g[14]};
        t.pos = {dot(at, R) * fit.scale + fit.move[0], dot(at, U) * fit.scale + fit.move[1], dot(at, F) * fit.scale + fit.move[2]};
        const float lx = std::sqrt(dot(X, X));
        if (!(lx > 1e-12f)) return t;
        for (auto& v : X) v /= lx;
        const float along = dot(X, Y);
        for (std::size_t k = 0; k < 3; ++k) Y[k] -= X[k] * along;
        const float ly = std::sqrt(dot(Y, Y));
        if (!(ly > 1e-12f)) return t;
        for (auto& v : Y) v /= ly;
        V3 Z = cross(X, Y);
        if (dot(Z, Z0) < 0) {  // a mirrored node: its x the other way, alike at every time
            for (auto& v : X) v = -v;
            Z = cross(X, Y);
        }
        const std::array<V3, 3> rows = {R, U, F}, columns = {X, Y, Z};
        std::array<V3, 3> turn{};  // rows * columns * rows transposed
        for (std::size_t c = 0; c < 3; ++c)
            for (std::size_t r = 0; r < 3; ++r)
                for (std::size_t k = 0; k < 3; ++k) turn[c][r] += dot(rows[r], columns[k]) * rows[c][k];
        t.rot = quaternion(turn[0], turn[1], turn[2]);
        return t;
    };
    std::vector<Transform> rest;
    for (auto& p : own.parts) {
        auto at = place(own.global[static_cast<std::size_t>(p.node)]);
        if (p.clip < 0) {  // its turning point can be moved by hand; an animation has its own
            ShipPoint pt;
            pt.name = "part:" + p.name, pt.tags = to_string(WeaponPart::Role::Moves), pt.kind = ShipPointKind::Joint;
            const auto moved = o.points.find(pt.name);
            if (moved != o.points.end()) at.pos = moved->second.pos;
            const auto& g = own.global[static_cast<std::size_t>(p.node)];
            const bool turns = p.pose.turn != V3{};
            if (moved == o.points.end() && turns && std::abs(g[12]) + std::abs(g[13]) + std::abs(g[14]) < 1e-6f)
                fit.checks.push_back({L("The object %1 has its origin where the file has its own, so it turns about that place. Put its origin at the hinge in your 3D program, or drag its turning point here."), {p.object}});
            pt.place = at;
            fit.points.push_back(std::move(pt));
        }
        rest.push_back(at);
    }
    for (std::size_t i = 0; i < own.parts.size(); ++i) {
        const auto& p = own.parts[i];
        ShipFit::OwnPart made;
        made.part = p.name, made.object = p.object, made.clip = p.clip_name, made.when = p.when;
        std::vector<AniKey> pos, rot;
        float seconds = 0;
        if (p.clip >= 0) {
            const auto& clip = model.clips[static_cast<std::size_t>(p.clip)];
            const auto span = span_of(clip);
            const auto frames = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround((span.end - span.begin) * kRate)));
            seconds = static_cast<float>(frames) / kRate;
            // the way down from the root; what stands still in it is multiplied once
            struct Step {
                int node = -1;  // -1: `still`
                GltfMatrix still{};
                bool part = false;  // the parent part's own node: the place it hangs in
                const GltfChannel *t = nullptr, *r = nullptr, *s = nullptr;
            };
            std::vector<Step> steps;
            const int parent = p.parent < 0 ? -1 : own.parts[static_cast<std::size_t>(p.parent)].node;
            std::vector<int> chain;
            for (int at = p.node; at >= 0; at = model.nodes[static_cast<std::size_t>(at)].parent) chain.push_back(at);
            std::reverse(chain.begin(), chain.end());
            std::set<int> animated;
            for (auto& ch : clip.channels)
                if (ch.path != Path::Weights) animated.insert(ch.node);
            auto flying = [&](int node) {  // its local place at rest: at the beginning of another animation, if one holds it
                for (auto& q : own.parts)
                    if (q.clip >= 0 && q.clip != p.clip) {
                        const auto& c = model.clips[static_cast<std::size_t>(q.clip)];
                        const auto *t = channel(c, node, Path::Translation), *r = channel(c, node, Path::Rotation), *s = channel(c, node, Path::Scale);
                        const auto sp = span_of(c);
                        if (t || r || s) return local_at(model.nodes[static_cast<std::size_t>(node)], t, r, s, q.reverse ? sp.end : sp.begin);
                    }
                return model.nodes[static_cast<std::size_t>(node)].local;
            };
            for (int node : chain) {
                Step s;
                s.part = node == parent;
                if (animated.contains(node)) {
                    s.node = node;
                    s.t = channel(clip, node, Path::Translation), s.r = channel(clip, node, Path::Rotation), s.s = channel(clip, node, Path::Scale);
                } else {
                    s.still = flying(node);
                    if (!steps.empty() && steps.back().node < 0 && !steps.back().part) {
                        steps.back().still = gltf_mul(steps.back().still, s.still), steps.back().part = s.part;
                        continue;
                    }
                }
                steps.push_back(s);
            }
            const Transform offset = p.parent < 0 ? rest[i] : rest[static_cast<std::size_t>(p.parent)].inverse() * rest[i];
            const Transform back = offset.inverse();
            // (the parent's turning point may have been moved by hand)
            const Transform hung = p.parent < 0 ? Transform{} : place(own.global[static_cast<std::size_t>(parent)]).inverse() * rest[static_cast<std::size_t>(p.parent)];
            V3 before{};
            for (std::size_t f = 0; f <= frames; ++f) {
                float share = static_cast<float>(f) / static_cast<float>(frames);
                const float now = share * seconds;
                if (p.reverse) share = 1 - share;
                const float time = span.begin + (span.end - span.begin) * share;
                GltfMatrix g = GltfNode{}.local;
                Transform above;
                for (auto& s : steps) {
                    g = gltf_mul(g, s.node < 0 ? s.still : local_at(model.nodes[static_cast<std::size_t>(s.node)], s.t, s.r, s.s, time));
                    if (s.part) above = place(g) * hung;
                }
                const Transform k = p.parent < 0 ? back * place(g) : back * (above.inverse() * place(g));
                before = ani_angles(k.rot, before);
                pos.push_back(key(k.pos, now)), rot.push_back(key(before, now));
            }
            pos = thinned(pos, 5e-4f), rot = thinned(rot, 2e-4f);
            auto far = [](const std::vector<AniKey>& keys, float by) {
                float d = 0;
                for (std::size_t k = 0; k < 3; ++k) d += std::abs(by > 0 ? std::remainder(keys.back().value[k] - keys.front().value[k], by) : keys.back().value[k] - keys.front().value[k]);
                return d;
            };
            if (p.when == MoveWhen::Always && (far(pos, 0) > 0.01f || far(rot, 2 * std::numbers::pi_v<float>) > 0.02f))
                fit.checks.push_back({L("The animation %1 does not end where it begins: %2 jumps each time it starts over."), {p.clip_name, p.object}});
        } else {
            // turned as the engine puts the three angles together (docs/formats/ani.md): y as given, x and z the other way round
            constexpr float rad = std::numbers::pi_v<float> / 180;
            const auto &t = p.pose.turn, &s = p.pose.shift;
            auto sane = [](float v, float most) { return std::isfinite(v) ? std::clamp(v, -most, most) : 0.0f; };
            const V3 angles = {-sane(t[0], 3600) * rad, sane(t[1], 3600) * rad, -sane(t[2], 3600) * rad};
            const V3 way = {sane(s[0], 10000), sane(s[1], 10000), sane(s[2], 10000)};
            seconds = std::max(1.0f, std::round(std::clamp(std::isfinite(p.pose.seconds) ? p.pose.seconds : 2.0f, 0.1f, kMaxMoveSeconds) * kRate)) / kRate;
            const auto turning = std::count_if(angles.begin(), angles.end(), [](float v) { return v != 0; });
            const bool round = way == V3{} && turning == 1 &&
                               std::all_of(t.begin(), t.end(), [](float v) { return std::abs(std::remainder(v, 360.0f)) < 0.01f; });
            if (p.when != MoveWhen::Always) {
                pos = eased({V3{}, way}, seconds), rot = eased({V3{}, angles}, seconds);
            } else if (round) {  // it goes round and round, at an even speed
                pos = {key({}, 0)}, rot = {key({}, 0), key(angles, seconds)};
            } else {  // there and back
                pos = eased({V3{}, way, V3{}}, 2 * seconds), rot = eased({V3{}, angles, V3{}}, 2 * seconds);
                seconds *= 2;
            }
        }
        made.seconds = seconds;
        const auto states = move_states(p.when);
        auto track = [&](const std::string& state, float length, std::vector<AniKey> a, std::vector<AniKey> b) {
            auto t = ani_track(p.name, state, length);
            a.back().interpolation = b.back().interpolation = {1, 1, 1};  // (as the game's files end)
            t.keys[0] = std::move(a), t.keys[1] = std::move(b);
            made.tracks.push_back(std::move(t));
        };
        if (states.size() == 1) {
            track(states[0], seconds, pos, rot);
        } else {
            const auto away = std::pair(pos.back().value, rot.back().value);
            track(states[0], 1 / kRate, {key(pos.front().value, 0)}, {key(rot.front().value, 0)});
            track(states[1], seconds, pos, rot);
            track(states[2], 1 / kRate, {key(away.first, 0)}, {key(away.second, 0)});
            track(states[3], seconds, backwards(pos, seconds), backwards(rot, seconds));
        }
        const auto& moving = made.tracks[states.size() == 1 ? 0 : 1];
        const auto count = std::clamp<std::size_t>(static_cast<std::size_t>(seconds * kRate), 1, 240);
        for (std::size_t f = 0; f <= count; ++f)
            made.way.push_back(rest[i] * ani_pose(moving, seconds * static_cast<float>(f) / static_cast<float>(count)) * rest[i].inverse());

        WeaponPart w;
        w.name = p.name, w.connection = "con_" + p.name.substr(5), w.role = WeaponPart::Role::Moves;
        w.motion = to_string(p.when), w.place = rest[i];
        w.parent = p.parent < 0 ? std::string() : own.parts[static_cast<std::size_t>(p.parent)].name;
        fit.parts.push_back(std::move(w));
        fit.own.push_back(std::move(made));
    }
}

namespace {
constexpr std::string_view kFlies = "@player.ship.macro == macro.";
std::string flies_one_of(const std::vector<std::string>& macros) {
    std::string out;
    for (auto& m : macros) out += (out.empty() ? "" : " or ") + std::string(kFlies) + m;
    return out;
}
}  // namespace

void join_movement(EditedFiles& files, const EntityStore& store, const std::string& like, const std::string& macro) {
    const std::string scripts = "extensions/" + normalize_path(store.project_dir()) + "/md/x4kit_ship_own_";
    for (auto it = store.game().files().lower_bound(scripts); it != store.game().files().end() && it->first.starts_with(scripts); ++it) {
        const std::string path = it->first;
        if (const auto f = files.find(path); f != files.end() && !f->second) continue;  // (it goes)
        auto doc = std::make_unique<pugi::xml_document>();
        doc->reset(files.contains(path) ? *files.at(path) : *store.document(path));
        bool changed = false;
        for (auto& found : doc->select_nodes("//check_value/@value")) {
            auto value = found.attribute();
            const std::string text = value.value();
            if (!text.starts_with(kFlies)) continue;
            std::vector<std::string> macros;
            for (std::size_t at = 0; (at = text.find(kFlies, at)) != text.npos;) {
                at += kFlies.size();
                macros.push_back(text.substr(at, text.find(' ', at) - at));
            }
            if (flies_one_of(macros) != text) continue;  // (changed by hand)
            auto named = [&](const std::string& name) { return std::find_if(macros.begin(), macros.end(), [&](auto& m) { return normalize_path(m) == normalize_path(name); }); };
            if (like.empty() ? named(macro) == macros.end() || macros.size() == 1 : named(like) == macros.end() || named(macro) != macros.end()) continue;
            if (like.empty()) macros.erase(named(macro));
            else macros.push_back(macro);
            value.set_value(flies_one_of(macros).c_str());
            changed = true;
        }
        if (changed) files[path] = std::move(doc);
    }
}

std::string movement_script(const std::string& ware, const std::vector<std::string>& macros, float travel_seconds, float boost_seconds) {
    std::string cues;
    // Looks twice a second whether the player's ship is one of these and flies so, plays the way out, waits until it is over, looks
    // for the end, plays the way back, waits again and starts anew. The waits are needed: the game drops a trigger that comes while
    // a part is on its way (X4.exe 9.00, 1169de0), and the wings would stay out
    auto occasion = [&](const std::string& cue, const std::string& running, const std::string& group, float seconds) {
        if (!(seconds > 0)) return;
        const std::string wait = "<delay exact=\"" + std::format("{:.2f}s", seconds + 0.1f) + "\"/>\n";
        auto play = [&](const char* trigger) { return "<trigger_animation object=\"$Ship\" group=\"'" + group + "'\" trigger=\"" + trigger + "\"/>\n"; };
        cues += "    <cue name=\"" + cue + "\" checkinterval=\"0.5s\" namespace=\"this\">\n"
                "      <conditions>\n"
                "        <check_value value=\"" + flies_one_of(macros) + "\"/>\n"
                "        <check_value value=\"@player.ship." + running + ".active\"/>\n"
                "      </conditions>\n"
                "      <actions>\n"
                "        <set_value name=\"$Ship\" exact=\"player.ship\"/>\n"
                "        " + play("activate") +
                "      </actions>\n"
                "      <cues>\n"
                "        <cue name=\"" + cue + "_Out\">\n"
                "          " + wait +
                "          <cues>\n"
                "            <cue name=\"" + cue + "_End\" checkinterval=\"0.5s\">\n"
                "              <conditions>\n"
                "                <check_value value=\"not @$Ship." + running + ".active\"/>\n"
                "              </conditions>\n"
                "              <actions>\n"
                "                <do_if value=\"$Ship.exists\">\n"
                "                  " + play("deactivate") +
                "                </do_if>\n"
                "              </actions>\n"
                "              <cues>\n"
                "                <cue name=\"" + cue + "_Again\">\n"
                "                  " + wait +
                "                  <actions>\n"
                "                    <reset_cue cue=\"" + cue + "\"/>\n"
                "                  </actions>\n"
                "                </cue>\n"
                "              </cues>\n"
                "            </cue>\n"
                "          </cues>\n"
                "        </cue>\n"
                "      </cues>\n"
                "    </cue>\n";
    };
    occasion("Travel", "travel", move_group(MoveWhen::Travel), travel_seconds);
    occasion("Boost", "boost", move_group(MoveWhen::Boost), boost_seconds);
    if (cues.empty()) return {};
    return "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<!-- written by X4Kit's ship import: plays the ship's own moving parts -->\n"
           "<mdscript name=\"X4Kit_" + ware + "\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" xsi:noNamespaceSchemaLocation=\"md.xsd\">\n"
           "  <cues>\n" + cues + "  </cues>\n</mdscript>\n";
}

}  // namespace x4
