// Collision shapes through Jolt 5.0.0, whose files are 8.00's; 9.00's are made from them (x4/collision.h, docs/formats/jcs.md)
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <Jolt/Jolt.h>

#include <Jolt/Core/Memory.h>
#include <Jolt/Core/StreamIn.h>
#include <Jolt/Core/StreamOut.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/MutableCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/TriangleShape.h>
#include <Jolt/AABBTree/TriangleCodec/TriangleCodecIndexed8BitPackSOA4Flags.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "x4/collision.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <string>

#include "x4/error.h"

namespace x4 {
namespace {

void start() {
    static std::once_flag once;
    std::call_once(once, [] {
        JPH::RegisterDefaultAllocator();
        JPH::ConvexHullShape::sRegister();
        JPH::MeshShape::sRegister();
        JPH::StaticCompoundShape::sRegister();
        // others the game's files hold
        JPH::SphereShape::sRegister();
        JPH::BoxShape::sRegister();
        JPH::CapsuleShape::sRegister();
        JPH::CylinderShape::sRegister();
        JPH::TriangleShape::sRegister();
        JPH::MutableCompoundShape::sRegister();
        JPH::RotatedTranslatedShape::sRegister();
        JPH::OffsetCenterOfMassShape::sRegister();
        JPH::ScaledShape::sRegister();
    });
}

struct Out : JPH::StreamOut {
    std::vector<std::uint8_t> bytes;
    void WriteBytes(const void* data, size_t n) override {
        auto* p = static_cast<const std::uint8_t*>(data);
        bytes.insert(bytes.end(), p, p + n);
    }
    bool IsFailed() const override { return false; }
};

struct In : JPH::StreamIn {
    std::span<const std::uint8_t> bytes;
    std::size_t at = 0;
    bool failed = false;
    void ReadBytes(void* to, size_t n) override {
        if (failed || n > bytes.size() - at) {
            failed = true;
            std::memset(to, 0, n);
            return;
        }
        std::memcpy(to, bytes.data() + at, n);
        at += n;
    }
    bool IsEOF() const override { return failed; }
    bool IsFailed() const override { return failed; }
};

std::vector<std::uint8_t> save(const JPH::Shape::ShapeResult& r) {
    if (r.HasError()) throw Error("collision shape: " + std::string(r.GetError().c_str()));
    Out out;
    JPH::Shape::ShapeToIDMap shapes;
    JPH::Shape::MaterialToIDMap materials;
    r.Get()->SaveWithChildren(out, shapes, materials);
    return std::move(out.bytes);
}

}  // namespace

std::vector<std::uint8_t> write_hull_jcs(const std::vector<std::vector<float>>& points) {
    start();
    auto hull = [](const std::vector<float>& p) {
        JPH::Array<JPH::Vec3> v;
        for (std::size_t i = 0; i + 2 < p.size(); i += 3) {
            if (!std::isfinite(p[i]) || !std::isfinite(p[i + 1]) || !std::isfinite(p[i + 2])) throw Error("collision shape: a position is not finite");
            v.push_back(JPH::Vec3(p[i], p[i + 1], p[i + 2]));
        }
        return JPH::ConvexHullShapeSettings(v).Create();
    };
    if (points.empty()) throw Error("collision shape: no points");
    if (points.size() == 1) return save(hull(points[0]));
    JPH::StaticCompoundShapeSettings all;
    for (auto& p : points) {
        const auto r = hull(p);
        if (r.HasError()) throw Error("collision shape: " + std::string(r.GetError().c_str()));
        all.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), r.Get());
    }
    return save(all.Create());
}

std::vector<std::uint8_t> write_mesh_jcs(std::span<const float> positions, std::span<const std::uint32_t> indices) {
    start();
    JPH::VertexList v;
    for (std::size_t i = 0; i + 2 < positions.size(); i += 3) {
        if (!std::isfinite(positions[i]) || !std::isfinite(positions[i + 1]) || !std::isfinite(positions[i + 2])) throw Error("collision shape: a position is not finite");
        v.push_back(JPH::Float3(positions[i], positions[i + 1], positions[i + 2]));
    }
    JPH::IndexedTriangleList t;
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        if (indices[i] >= v.size() || indices[i + 1] >= v.size() || indices[i + 2] >= v.size()) throw Error("collision shape: an index names no vertex");
        // the first two change places: Jolt's front faces are counter-clockwise, the game's clockwise, and in this very
        // order most of the game's own files come out byte for byte
        t.push_back(JPH::IndexedTriangle(indices[i + 1], indices[i], indices[i + 2], 0));
    }
    // triangles that collapse in the file's packed positions are left out, as Jolt refuses them; doubles stay, as in the
    // game's files (the constructors would take them out too)
    JPH::IndexedTriangleList kept;
    {
        const JPH::TriangleCodecIndexed8BitPackSOA4Flags::ValidationContext check(t, v);
        for (auto& x : t)
            if (!x.IsDegenerate(v) && !check.IsDegenerate(x)) kept.push_back(x);
    }
    if (kept.empty()) throw Error("collision shape: no triangle with an area");
    JPH::MeshShapeSettings s;
    s.mTriangleVertices = std::move(v);
    s.mIndexedTriangles = std::move(kept);
    s.mMaxTrianglesPerLeaf = 4;  // as the game's files: with it the sizes agree
    return save(s.Create());
}

namespace {

float hull_volume(const std::vector<float>& p) {
    JPH::Array<JPH::Vec3> v;
    for (std::size_t i = 0; i + 2 < p.size(); i += 3) v.push_back(JPH::Vec3(p[i], p[i + 1], p[i + 2]));
    const auto r = JPH::ConvexHullShapeSettings(v).Create();
    if (r.HasError()) return 0;  // flat or a point: no volume
    return static_cast<const JPH::ConvexHullShape*>(r.Get().GetPtr())->GetVolume();
}

}  // namespace

std::vector<Mesh> outside_boxes(const Mesh& mesh, std::span<const Bounds> boxes) {
    using V = std::array<float, 3>;
    using Polygon = std::vector<V>;
    // the part of a polygon at one side of a plane across `axis`
    auto clipped = [](const Polygon& p, std::size_t axis, float at, float side) {
        Polygon out;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const V &a = p[i], &b = p[(i + 1) % p.size()];
            const float da = (a[axis] - at) * side, db = (b[axis] - at) * side;
            if (da >= 0) out.push_back(a);
            if ((da > 0 && db < 0) || (da < 0 && db > 0)) {
                V c;
                for (std::size_t k = 0; k < 3; ++k) c[k] = a[k] + (b[k] - a[k]) * (da / (da - db));
                c[axis] = at;
                out.push_back(c);
            }
        }
        return out;
    };
    std::vector<std::vector<Polygon>> groups(1);
    const std::size_t count = mesh.positions.size() / 3;
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        Polygon p;
        for (std::size_t k = 0; k < 3; ++k)
            if (const std::size_t v = mesh.indices[t + k]; v < count) p.push_back({mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]});
        if (p.size() == 3) groups[0].push_back(std::move(p));
    }
    for (auto& box : boxes) {
        if (box.empty) continue;
        std::vector<std::vector<Polygon>> next;
        for (auto& group : groups) {
            // behind and before it first: most of a ship lies there, and stays in one group
            for (std::size_t axis : {2u, 1u, 0u})
                for (float side : {-1.0f, 1.0f}) {
                    const float at = side < 0 ? box.min[axis] : box.max[axis];
                    std::vector<Polygon> out, rest;
                    for (auto& p : group) {
                        if (auto a = clipped(p, axis, at, side); a.size() > 2) out.push_back(std::move(a));
                        if (auto b = clipped(p, axis, at, -side); b.size() > 2) rest.push_back(std::move(b));
                    }
                    if (!out.empty()) next.push_back(std::move(out));
                    group = std::move(rest);
                }
        }
        groups = std::move(next);
    }
    std::vector<Mesh> out;
    for (auto& group : groups) {
        Mesh m;
        for (auto& p : group)
            for (std::size_t i = 2; i < p.size(); ++i) {
                const V &a = p[0], &b = p[i - 1], &c = p[i];
                const V u{b[0] - a[0], b[1] - a[1], b[2] - a[2]}, w{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                if (std::hypot(u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]) < 1e-6f) continue;  // (a sliver along a face)
                for (auto* v : {&a, &b, &c}) {
                    m.indices.push_back(static_cast<std::uint32_t>(m.positions.size() / 3));
                    m.positions.insert(m.positions.end(), v->begin(), v->end());
                }
            }
        if (!m.indices.empty()) out.push_back(std::move(m));
    }
    return out;
}

std::vector<std::vector<float>> convex_pieces(std::span<const float> positions, std::span<const std::uint32_t> indices, std::size_t max_pieces,
                                              const std::function<bool(const std::vector<float>&)>& closes) {
    start();
    struct Piece {
        std::vector<std::uint32_t> triangles;  // first index of each
        std::vector<float> points;
        float volume = 0;
        bool final = false, closes = false;
    };
    auto make = [&](std::vector<std::uint32_t> tris) {
        Piece p;
        p.triangles = std::move(tris);
        for (auto t : p.triangles)
            for (int k = 0; k < 3; ++k) {
                const auto v = indices[t + static_cast<std::size_t>(k)];
                p.points.insert(p.points.end(), {positions[v * 3], positions[v * 3 + 1], positions[v * 3 + 2]});
            }
        p.volume = hull_volume(p.points);
        p.closes = closes && p.triangles.size() > 1 && closes(p.points);
        return p;
    };
    std::vector<std::uint32_t> all;
    for (std::uint32_t t = 0; t + 2 < indices.size(); t += 3)
        if (indices[t] * 3 + 2 < positions.size() && indices[t + 1] * 3 + 2 < positions.size() && indices[t + 2] * 3 + 2 < positions.size()) all.push_back(t);
    if (all.empty()) throw Error("collision shape: no triangles");
    std::vector<Piece> pieces;
    pieces.push_back(make(all));
    while (pieces.size() < max_pieces) {
        // the largest piece not done yet
        Piece* at = nullptr;
        for (auto& p : pieces)
            if (!p.final && (p.closes || p.triangles.size() >= 8) && (!at || std::pair(p.closes, p.volume) > std::pair(at->closes, at->volume))) at = &p;
        if (!at) break;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (std::size_t i = 0; i < at->points.size(); i += 3)
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], at->points[i + k]), hi[k] = std::max(hi[k], at->points[i + k]);
        Piece best_a, best_b;
        const bool must = at->closes;
        const std::size_t few = must ? 1 : 4;
        float best = must ? 1e30f : at->volume;
        for (int axis = 0; axis < 3; ++axis)
            for (float share : {0.3f, 0.5f, 0.7f}) {
                const float cut = lo[axis] + (hi[axis] - lo[axis]) * share;
                std::vector<std::uint32_t> a, b;
                for (auto t : at->triangles) {
                    float c = 0;
                    for (int k = 0; k < 3; ++k) c += positions[indices[t + static_cast<std::size_t>(k)] * 3 + static_cast<std::size_t>(axis)];
                    (c / 3 < cut ? a : b).push_back(t);
                }
                if (a.size() < few || b.size() < few) continue;
                Piece pa = make(a), pb = make(b);
                if (pa.volume + pb.volume < best) best = pa.volume + pb.volume, best_a = std::move(pa), best_b = std::move(pb);
            }
        if ((!must && best > at->volume * (6.0f / 7.0f)) || best_a.triangles.empty()) {
            at->final = true;
            continue;
        }
        *at = std::move(best_a);
        pieces.push_back(std::move(best_b));
    }
    std::vector<std::vector<float>> out;
    for (auto& p : pieces)
        if (p.volume > 0) out.push_back(std::move(p.points));
    if (out.empty()) out.push_back(pieces[0].points);
    return out;
}

namespace {

// Walks a shape file of one layout and writes it in the other. What differs: sizes of lists (64 bits, then 32) and the head
// of a mesh's tree
class Relayout {
public:
    Relayout(std::span<const std::uint8_t> in, bool from_new, bool to_new) : in_(in), from_new_(from_new), to_new_(to_new) { out.reserve(in.size() + 64); }
    std::vector<std::uint8_t> out;
    void run() {
        shape(0);
        if (at_ != in_.size()) fail();
    }

private:
    [[noreturn]] static void fail() { throw Error("collision shape: not a file of 8.00 or 9.00"); }
    std::span<const std::uint8_t> take(std::size_t n) {
        if (n > in_.size() - at_) fail();
        at_ += n;
        return in_.subspan(at_ - n, n);
    }
    void copy(std::size_t n) {
        const auto b = take(n);
        out.insert(out.end(), b.begin(), b.end());
    }
    static std::uint32_t word(std::span<const std::uint8_t> b, std::size_t at) {
        std::uint32_t v;
        std::memcpy(&v, b.data() + at, 4);
        return v;
    }
    void put(std::uint64_t v, std::size_t n) {
        std::uint8_t b[8];
        std::memcpy(b, &v, 8);  // (little-endian, as the files)
        out.insert(out.end(), b, b + n);
    }
    std::uint32_t id() {
        const auto v = word(take(4), 0);
        put(v, 4);
        return v;
    }
    // a list's length, of things of at least `each` bytes
    std::size_t size(std::size_t each) {
        std::uint64_t v = 0;
        const auto b = take(from_new_ ? 4 : 8);
        std::memcpy(&v, b.data(), b.size());
        if (v > (in_.size() - at_) / each) fail();
        return static_cast<std::size_t>(v);
    }
    void put_size(std::size_t n) { put(n, to_new_ ? 4 : 8); }
    void list(std::size_t each) {
        const auto n = size(each);
        put_size(n);
        copy(n * each);
    }

    void shape(int depth) {
        if (depth > 16) fail();
        const auto n = id();
        if (n == ~0u || n < known_) return;  // none, or one that came before
        if (n != known_++) fail();
        const auto type = take(1)[0];
        out.push_back(type);
        copy(8);  // user data
        switch (type) {
            case 0: copy(8); break;                  // sphere: density, radius
            case 1: copy(4 + 12 + 4); break;         // box: density, half extent, convex radius
            case 6:                                  // convex hull: density, centre, inertia, box; points, faces, planes, corners
                copy(4 + 12 + 64 + 24);
                list(32), list(4), list(16), list(1);
                copy(12);
                break;
            case 7:                                  // compound: centre, box, inner radius; children's places; tree
                copy(12 + 24 + 4);
                list(28), list(64);
                break;
            case 9: copy(12 + 16); break;            // turned and moved
            case 10: copy(12); break;                // scaled
            case 11: copy(12 + 12); break;           // another centre of mass
            case 12: tree(); break;
            default: fail();  // (the game's files hold no other)
        }
        const auto children = size(4);
        put_size(children);
        for (std::size_t i = 0; i < children; ++i) shape(depth + 1);
        const auto materials = size(4);
        put_size(materials);
        for (std::size_t i = 0; i < materials; ++i)
            if (id() != ~0u) fail();  // (the game has none in its files)
    }

    // A mesh's tree. Its head: box, root, since 9.00 the bits a block's number takes, offset and scale of the corners. Offsets
    // count words from the front, so each moves with that word. A block of triangles begins with the way from it to its
    // corners: in bytes, since 9.00 in words
    void tree() {
        constexpr std::uint32_t offset_mask = (1u << 28) - 1, none = 15;
        constexpr std::size_t old_head = 52;
        const auto n = size(1);
        const auto from = take(n);
        std::vector<std::uint8_t> t(from.begin(), from.end());
        if (from_new_) {
            if (n < old_head + 4) fail();
            t.erase(t.begin() + 28, t.begin() + 32);
        } else if (n < old_head) fail();
        const std::uint32_t shift = from_new_ ? 1 : 0;  // of the offsets as they stand in `t` now
        std::vector<std::size_t> open = {24};           // where a child's word stands
        std::uint32_t last_block = 0;
        std::unordered_set<std::size_t> blocks;
        std::size_t seen = 0;
        while (!open.empty()) {
            const auto at = open.back();
            open.pop_back();
            if (++seen > n / 4) fail();  // a tree that comes back to itself
            auto w = word(t, at);
            const auto count = w >> 28;
            if (count == none) continue;
            if ((w & offset_mask) < shift + old_head / 4) fail();
            const std::uint32_t old = (w & offset_mask) - shift;
            const std::size_t to = std::size_t{old} * 4;
            if (count) {  // triangles
                if (to + 4 > t.size()) fail();
                last_block = std::max(last_block, old);
                if (to < old_head || !blocks.insert(to).second) fail();  // (a block two nodes name would be changed twice)
                auto way = word(t, to);
                if (from_new_ ? way >= 1u << 29 : way % 4 != 0) fail();  // (Jolt's highest three bits tell of data of one's own)
                way = from_new_ ? way * 4 : way;
                if (std::size_t{way} + to >= t.size()) fail();
                if (to_new_) way /= 4;
                std::memcpy(t.data() + to, &way, 4);
            } else {  // four children: their boxes, then their words
                if (to + 64 > t.size()) fail();
                for (std::size_t k = 0; k < 4; ++k) open.push_back(to + 48 + k * 4);
            }
            w = count << 28 | ((old + (to_new_ ? 1 : 0)) & offset_mask);
            std::memcpy(t.data() + at, &w, 4);
        }
        if (to_new_) {
            const auto bits = static_cast<std::uint32_t>(std::bit_width(last_block + 1));
            std::uint8_t b[4];
            std::memcpy(b, &bits, 4);
            t.insert(t.begin() + 28, b, b + 4);
        }
        put_size(t.size());
        out.insert(out.end(), t.begin(), t.end());
    }

    std::span<const std::uint8_t> in_;
    std::size_t at_ = 0;
    std::uint32_t known_ = 0;
    bool from_new_, to_new_;
};

std::optional<std::vector<std::uint8_t>> relayout(std::span<const std::uint8_t> file, bool from_new, bool to_new) {
    try {
        Relayout r(file, from_new, to_new);
        r.run();
        return std::move(r.out);
    } catch (const Error&) {
        return std::nullopt;
    }
}

}  // namespace

int jcs_layout(std::span<const std::uint8_t> file) { return relayout(file, true, true) ? 900 : relayout(file, false, false) ? 800 : 0; }

std::vector<std::uint8_t> jcs_for(std::span<const std::uint8_t> file, int game_version) {
    const int layout = jcs_layout(file);
    if (!layout) throw Error("collision shape: not a file of 8.00 or 9.00");
    const bool now = layout >= 900, want = game_version >= 900;
    if (now == want) return {file.begin(), file.end()};
    // (a tree whose words overlap reads as it is, but no longer once one of them is changed)
    auto out = relayout(file, now, want);
    if (!out) throw Error("collision shape: a damaged tree");
    return std::move(*out);
}

JcsInfo read_trusted_jcs(std::span<const std::uint8_t> any) {
    start();
    const auto file = jcs_for(any, 800);  // Jolt 5.0.0 reads
    In in;
    in.bytes = file;
    JPH::Shape::IDToShapeMap shapes;
    JPH::Shape::IDToMaterialMap materials;
    const auto r = JPH::Shape::sRestoreWithChildren(in, shapes, materials);
    if (r.HasError()) throw Error("collision shape: " + std::string(r.GetError().c_str()));
    if (in.at != file.size()) throw Error("collision shape: bytes are left over");
    const JPH::Shape* s = r.Get();
    JcsInfo info;
    info.type = static_cast<int>(s->GetSubType());
    const auto b = s->GetLocalBounds();
    const auto c = s->GetCenterOfMass();
    for (int i = 0; i < 3; ++i) info.min[static_cast<std::size_t>(i)] = b.mMin[static_cast<JPH::uint>(i)] + c[static_cast<JPH::uint>(i)], info.max[static_cast<std::size_t>(i)] = b.mMax[static_cast<JPH::uint>(i)] + c[static_cast<JPH::uint>(i)];
    if (s->GetSubType() == JPH::EShapeSubType::ConvexHull) info.points = static_cast<const JPH::ConvexHullShape*>(s)->GetNumPoints();
    if (s->GetSubType() == JPH::EShapeSubType::StaticCompound) info.children = static_cast<const JPH::StaticCompoundShape*>(s)->GetNumSubShapes();
    info.triangles = s->GetStats().mNumTriangles;
    return info;
}

}  // namespace x4
