// Collision shapes through Jolt 5.0.0, the version whose files the game reads (x4/collision.h, docs/formats/jcs.md)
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

#include <cmath>
#include <cstring>
#include <mutex>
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

std::vector<std::vector<float>> convex_pieces(std::span<const float> positions, std::span<const std::uint32_t> indices, std::size_t max_pieces) {
    start();
    struct Piece {
        std::vector<std::uint32_t> triangles;  // first index of each
        std::vector<float> points;
        float volume = 0;
        bool final = false;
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
            if (!p.final && p.triangles.size() >= 8 && (!at || p.volume > at->volume)) at = &p;
        if (!at) break;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (std::size_t i = 0; i < at->points.size(); i += 3)
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], at->points[i + k]), hi[k] = std::max(hi[k], at->points[i + k]);
        Piece best_a, best_b;
        float best = at->volume;
        for (int axis = 0; axis < 3; ++axis)
            for (float share : {0.3f, 0.5f, 0.7f}) {
                const float cut = lo[axis] + (hi[axis] - lo[axis]) * share;
                std::vector<std::uint32_t> a, b;
                for (auto t : at->triangles) {
                    float c = 0;
                    for (int k = 0; k < 3; ++k) c += positions[indices[t + static_cast<std::size_t>(k)] * 3 + static_cast<std::size_t>(axis)];
                    (c / 3 < cut ? a : b).push_back(t);
                }
                if (a.size() < 4 || b.size() < 4) continue;
                Piece pa = make(a), pb = make(b);
                if (pa.volume + pb.volume < best) best = pa.volume + pb.volume, best_a = std::move(pa), best_b = std::move(pb);
            }
        if (best > at->volume * (6.0f / 7.0f) || best_a.triangles.empty()) {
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

JcsInfo read_trusted_jcs(std::span<const std::uint8_t> file) {
    start();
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
