// Part animations (x4/ani.h, docs/formats/ani.md): a 16 byte header, 160 bytes per track, then every track's keys
#include "x4/ani.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>

#include "x4/error.h"

namespace x4 {
namespace {

constexpr std::size_t kHeader = 16, kTrack = 160, kKey = 128;

template <class T>
T at(std::span<const std::uint8_t> b, std::size_t offset) {
    T v;
    std::memcpy(&v, b.data() + offset, sizeof v);
    return v;
}
template <class T>
void put(std::vector<std::uint8_t>& out, const T& v) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof v);
}

std::string name_of(const std::array<char, 64>& raw) { return {raw.data(), static_cast<std::size_t>(std::find(raw.begin(), raw.end(), '\0') - raw.begin())}; }

}  // namespace

std::vector<AniTrack> read_ani(std::span<const std::uint8_t> b) {
    if (b.size() < kHeader) throw Error("not an .ani file: too short");
    const auto count = at<std::uint32_t>(b, 0), keys_at = at<std::uint32_t>(b, 4), version = at<std::uint32_t>(b, 8), pad = at<std::uint32_t>(b, 12);
    if (version != 1 || pad != 0) throw Error("not an .ani file this reader knows");
    if (count > (b.size() - kHeader) / kTrack || keys_at != kHeader + count * kTrack) throw Error("an .ani file with a damaged table");
    std::vector<AniTrack> out(count);
    std::size_t key = keys_at;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t p = kHeader + i * kTrack;
        auto& t = out[i];
        std::memcpy(t.part_raw.data(), b.data() + p, 64);
        std::memcpy(t.animation_raw.data(), b.data() + p + 64, 64);
        t.part = name_of(t.part_raw), t.animation = name_of(t.animation_raw);
        t.duration = at<float>(b, p + 148);
        t.unknown = {at<std::uint32_t>(b, p + 152), at<std::uint32_t>(b, p + 156)};
        for (std::size_t c = 0; c < 5; ++c) {
            const auto n = at<std::uint32_t>(b, p + 128 + c * 4);
            if (n > (b.size() - key) / kKey) throw Error("an .ani file with fewer keys than it says");
            t.keys[c].resize(n);
            for (auto& k : t.keys[c]) {
                k.value = at<std::array<float, 3>>(b, key);
                k.interpolation = at<std::array<std::uint32_t, 3>>(b, key + 12);
                k.time = at<float>(b, key + 24);
                std::memcpy(k.rest.data(), b.data() + key + 28, 100);
                key += kKey;
            }
        }
    }
    if (key != b.size()) throw Error("an .ani file with bytes behind its keys");
    return out;
}

std::vector<std::uint8_t> write_ani(const std::vector<AniTrack>& tracks) {
    std::vector<std::uint8_t> out;
    put(out, static_cast<std::uint32_t>(tracks.size()));
    put(out, static_cast<std::uint32_t>(kHeader + tracks.size() * kTrack));
    put(out, std::uint32_t(1)), put(out, std::uint32_t(0));
    for (auto& t : tracks) {
        put(out, t.part_raw), put(out, t.animation_raw);
        for (auto& k : t.keys) put(out, static_cast<std::uint32_t>(k.size()));
        put(out, t.duration), put(out, t.unknown);
    }
    for (auto& t : tracks)
        for (auto& list : t.keys)
            for (auto& k : list) put(out, k.value), put(out, k.interpolation), put(out, k.time), put(out, k.rest);
    return out;
}

AniTrack ani_track(const std::string& part, const std::string& animation, float duration) {
    if (part.size() > 63 || animation.size() > 63) throw Error("a name of more than 63 letters does not fit an .ani file");
    AniTrack t;
    std::copy(part.begin(), part.end(), t.part_raw.begin());
    std::copy(animation.begin(), animation.end(), t.animation_raw.begin());
    t.part = part, t.animation = animation, t.duration = duration;
    return t;
}

namespace {

// X4.exe 9.00 (1160da0): round x first, then z, then y; x and z the other way round than a component's quaternion
Transform turned(const std::array<float, 3>& v) {
    for (const float x : v)
        if (!std::isfinite(x)) return {};
    auto turn = [&](std::size_t axis, float sign) {
        const float a = sign * std::remainder(v[axis], 2 * std::numbers::pi_v<float>) / 2;
        Transform r;
        r.rot[axis] = std::sin(a), r.rot[3] = std::cos(a);
        return r;
    };
    return turn(1, 1) * turn(2, -1) * turn(0, -1);
}

std::array<float, 3> value_at(const std::vector<AniKey>& keys, float time) {  // (115fee0)
    if (time <= keys.front().time || keys.size() == 1) return keys.front().value;
    if (!(time < keys.back().time)) return keys.back().value;
    std::size_t i = 0;
    while (i + 2 < keys.size() && keys[i + 1].time <= time) ++i;
    const auto &a = keys[i], &b = keys[i + 1];
    const float span = b.time - a.time, s = span > 0 ? std::clamp((time - a.time) / span, 0.0f, 1.0f) : 1;
    std::array<float, 3> out{};
    for (std::size_t k = 0; k < 3; ++k) {
        if (a.interpolation[k] == 1) {
            out[k] = a.value[k];
        } else if (a.interpolation[k] == 5) {
            float h0, h1;  // (`rest` begins at byte 28 of the key)
            std::memcpy(&h0, a.rest.data() + k * 16 + 4, 4);
            std::memcpy(&h1, b.rest.data() + k * 16 + 12, 4);
            const float r = 1 - s;
            out[k] = r * r * r * a.value[k] + 3 * r * r * s * h0 + 3 * r * s * s * h1 + s * s * s * b.value[k];
        } else {
            out[k] = a.value[k] + (b.value[k] - a.value[k]) * s;
        }
    }
    return out;
}

Transform pose_at(const AniTrack& track, float time) {
    Transform t;
    if (!track.keys[1].empty()) t = turned(value_at(track.keys[1], time));
    if (!track.keys[0].empty()) {
        const auto p = value_at(track.keys[0], time);
        for (std::size_t k = 0; k < 3; ++k)
            if (std::isfinite(p[k]) && std::abs(p[k]) < 1e6f) t.pos[k] = p[k];
    }
    return t;
}

}  // namespace

Transform ani_pose(const AniTrack& track) { return pose_at(track, -std::numeric_limits<float>::infinity()); }
Transform ani_pose(const AniTrack& track, float time) { return pose_at(track, time); }

std::array<float, 3> ani_angles(const std::array<float, 4>& q, const std::array<float, 3>& before) {
    // the matrix of Ry(a) Rz(b) Rx(c), a key being (-c, a, -b)
    const Transform t{{}, q};
    const auto X = t.rotate({1, 0, 0}), Y = t.rotate({0, 1, 0}), Z = t.rotate({0, 0, 1});
    constexpr float pi = std::numbers::pi_v<float>;
    const float b = std::asin(std::clamp(X[1], -1.0f, 1.0f));
    const float a = std::hypot(X[0], X[2]) > 1e-4f ? std::atan2(-X[2], X[0]) : before[1];  // (at a right angle about z the two others are one)
    const float c = std::atan2(std::sin(a) * Y[0] + std::cos(a) * Y[2], std::sin(a) * Z[0] + std::cos(a) * Z[2]);
    std::array<float, 3> best{};
    float least = std::numeric_limits<float>::infinity();
    for (const auto& way : {std::array<float, 3>{-c, a, -b}, std::array<float, 3>{-c - pi, a + pi, b - pi}}) {
        auto v = way;
        float far = 0;
        for (std::size_t k = 0; k < 3; ++k) {
            v[k] = before[k] + std::remainder(v[k] - before[k], 2 * pi);
            far += std::abs(v[k] - before[k]);
        }
        if (far < least - 1e-5f) least = far, best = v;
    }
    return best;
}

}  // namespace x4
