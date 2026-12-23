// Part animations (x4/ani.h, docs/formats/ani.md): a 16 byte header, 160 bytes per track, then every track's keys
#include "x4/ani.h"

#include <algorithm>
#include <cmath>
#include <cstring>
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

Transform ani_pose(const AniTrack& track) {
    Transform t;
    if (!track.keys[0].empty())
        for (std::size_t k = 0; k < 3; ++k)
            if (const float v = track.keys[0][0].value[k]; std::isfinite(v) && std::abs(v) < 1e6f) t.pos[k] = v;
    if (track.keys[1].empty()) return t;
    constexpr float turn = 2 * std::numbers::pi_v<float>;
    int axis = -1, turned = 0;
    float angle = 0;
    for (int k = 0; k < 3; ++k) {
        const float v = track.keys[1][0].value[static_cast<std::size_t>(k)];
        if (!std::isfinite(v)) return t;
        const float a = std::remainder(v, turn);
        if (std::abs(a) > 1e-3f) axis = k, angle = a, ++turned;
    }
    if (turned != 1) return t;  // (three half turns, as the gatling barrels have them, are none)
    t.rot[static_cast<std::size_t>(axis)] = std::sin(-angle / 2);
    t.rot[3] = std::cos(-angle / 2);
    return t;
}

}  // namespace x4
