// XSM / XPM reader and writer: every count checked against the bytes left (docs/formats/xsm.md)
#include "x4/motion.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

#include "x4/error.h"

namespace x4 {
namespace {

struct Reader {
    std::span<const std::uint8_t> d;
    std::size_t pos = 0;

    std::size_t left() const { return d.size() - pos; }
    void need(std::uint64_t n) const {
        if (n > left()) throw Error(std::format("motion: data ends early at offset {} ({} bytes needed)", pos, n));
    }
    std::uint8_t u8() {
        need(1);
        return d[pos++];
    }
    std::uint16_t u16() {
        need(2);
        const auto v = static_cast<std::uint16_t>(d[pos] | d[pos + 1] << 8);
        pos += 2;
        return v;
    }
    std::uint32_t u32() {
        need(4);
        const std::uint32_t v = std::uint32_t(d[pos]) | std::uint32_t(d[pos + 1]) << 8 | std::uint32_t(d[pos + 2]) << 16 | std::uint32_t(d[pos + 3]) << 24;
        pos += 4;
        return v;
    }
    float f32() { return std::bit_cast<float>(u32()); }
    template <std::size_t N>
    void floats(std::array<float, N>& out) {
        for (auto& v : out) v = f32();
    }
    // 16 bits a component of a unit quaternion: exact as float, so nothing is lost on the way back
    void turn(std::array<float, 4>& q, bool packed) {
        for (auto& v : q) v = packed ? static_cast<float>(static_cast<std::int16_t>(u16())) / 32767.0f : f32();
    }
    std::string str() {
        const std::uint32_t n = u32();
        need(n);
        std::string s(reinterpret_cast<const char*>(d.data() + pos), n);
        pos += n;
        return s;
    }
    std::vector<std::uint8_t> blob(std::size_t n) {
        need(n);
        std::vector<std::uint8_t> out(d.begin() + static_cast<std::ptrdiff_t>(pos), d.begin() + static_cast<std::ptrdiff_t>(pos + n));
        pos += n;
        return out;
    }
};

struct Writer {
    std::vector<std::uint8_t> out;

    void u8(std::uint8_t v) { out.push_back(v); }
    void u16(std::uint16_t v) { u8(static_cast<std::uint8_t>(v)), u8(static_cast<std::uint8_t>(v >> 8)); }
    void u32(std::uint32_t v) { for (int i = 0; i < 4; ++i) u8(static_cast<std::uint8_t>(v >> (8 * i))); }
    void f32(float v) { u32(std::bit_cast<std::uint32_t>(v)); }
    void size(std::size_t n) {
        if (n > 0xffffffffu) throw Error("motion: a table is too large for the format");
        u32(static_cast<std::uint32_t>(n));
    }
    template <class C>
    void floats(const C& c) { for (float v : c) f32(v); }
    void turn(const std::array<float, 4>& q, bool packed) {
        for (float v : q) packed ? u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(std::clamp(v, -32768.0f / 32767.0f, 1.0f) * 32767.0f)))) : f32(v);
    }
    void str(const std::string& s) {
        size(s.size());
        out.insert(out.end(), s.begin(), s.end());
    }
};

void read_bone(Reader& r, BoneMotion& b, bool packed) {
    r.turn(b.pose_rotation, packed);
    r.turn(b.bind_rotation, packed);
    r.turn(b.pose_scale_rotation, packed);
    r.turn(b.bind_scale_rotation, packed);
    r.floats(b.pose_position);
    r.floats(b.pose_scale);
    r.floats(b.bind_position);
    r.floats(b.bind_scale);
    const std::uint64_t positions = r.u32(), rotations = r.u32(), scales = r.u32(), scale_rotations = r.u32();
    b.max_error = r.f32();
    b.name = r.str();
    r.need((positions + scales) * 16 + (rotations + scale_rotations) * (packed ? 12u : 20u));
    auto vectors = [&](std::vector<VectorKey>& keys, std::uint64_t n) {
        keys.resize(static_cast<std::size_t>(n));
        for (auto& k : keys) r.floats(k.value), k.time = r.f32();
    };
    auto turns = [&](std::vector<TurnKey>& keys, std::uint64_t n) {
        keys.resize(static_cast<std::size_t>(n));
        for (auto& k : keys) r.turn(k.value, packed), k.time = r.f32();
    };
    vectors(b.positions, positions);
    turns(b.rotations, rotations);
    vectors(b.scales, scales);
    turns(b.scale_rotations, scale_rotations);
}

void write_bone(Writer& w, const BoneMotion& b, bool packed) {
    w.turn(b.pose_rotation, packed);
    w.turn(b.bind_rotation, packed);
    w.turn(b.pose_scale_rotation, packed);
    w.turn(b.bind_scale_rotation, packed);
    w.floats(b.pose_position);
    w.floats(b.pose_scale);
    w.floats(b.bind_position);
    w.floats(b.bind_scale);
    w.size(b.positions.size());
    w.size(b.rotations.size());
    w.size(b.scales.size());
    w.size(b.scale_rotations.size());
    w.f32(b.max_error);
    w.str(b.name);
    for (auto& k : b.positions) w.floats(k.value), w.f32(k.time);
    for (auto& k : b.rotations) w.turn(k.value, packed), w.f32(k.time);
    for (auto& k : b.scales) w.floats(k.value), w.f32(k.time);
    for (auto& k : b.scale_rotations) w.turn(k.value, packed), w.f32(k.time);
}

void read_morph(Reader& r, MorphMotion& m) {
    m.pose = r.f32();
    m.min = r.f32();
    m.max = r.f32();
    m.phonemes = r.u32();
    const std::uint64_t n = r.u32();
    m.name = r.str();
    r.need(n * 8);
    m.keys.resize(static_cast<std::size_t>(n));
    for (auto& k : m.keys) k.time = r.f32(), k.value = r.u16(), k.padding = r.u16();
}

void write_morph(Writer& w, const MorphMotion& m) {
    w.f32(m.pose);
    w.f32(m.min);
    w.f32(m.max);
    w.u32(m.phonemes);
    w.size(m.keys.size());
    w.str(m.name);
    for (auto& k : m.keys) w.f32(k.time), w.u16(k.value), w.u16(k.padding);
}

}  // namespace

float Motion::duration() const {
    float t = 0;
    auto take = [&](auto& keys) { if (!keys.empty() && keys.back().time > t) t = keys.back().time; };
    for (auto& b : bones) take(b.positions), take(b.rotations), take(b.scales), take(b.scale_rotations);
    for (auto& m : morphs) take(m.keys);
    return t;
}

Motion read_motion(std::span<const std::uint8_t> file) {
    Reader r{file};
    Motion m;
    r.need(8);
    if (std::memcmp(file.data(), "XSM ", 4) != 0 && std::memcmp(file.data(), "XPM ", 4) != 0) throw Error("not an XSM or XPM motion");
    m.skeletal = file[1] == 'S';
    r.pos = 4;
    m.major = r.u8();
    m.minor = r.u8();
    m.big_endian = r.u8();
    m.multiply_order = r.u8();
    if (m.big_endian) throw Error("motion: big-endian files are not supported");
    while (r.left()) {
        MotionChunkInfo c;
        c.type = static_cast<std::int32_t>(r.u32());
        c.length = r.u32();
        c.version = static_cast<std::int32_t>(r.u32());
        const std::size_t start = r.pos;
        const bool info = (c.type == kXsmInfo && c.version == 2) || (c.type == kXpmInfo && c.version == 1);
        const bool bones = (c.type == kXsmSubMotion || c.type == kXsmSubMotions) && (c.version == 1 || c.version == 2);
        const bool morphs = (c.type == kXpmSubMotion || c.type == kXpmSubMotions) && c.version == 1;
        if (info) {
            if (c.type == kXsmInfo) m.importance = r.f32(), m.max_error = r.f32();
            m.fps = r.u32();
            for (auto& b : m.exporter) b = r.u8();
            m.source_app = r.str();
            m.original_file = r.str();
            m.export_date = r.str();
            m.motion_name = r.str();
        } else if (bones) {
            c.first = m.bones.size();
            const bool packed = c.version == 2;
            const std::uint32_t n = c.type == kXsmSubMotions ? r.u32() : 1;
            r.need(std::uint64_t(n) * (packed ? 104 : 136));
            m.bones.resize(c.first + n);
            for (std::size_t i = c.first; i < m.bones.size(); ++i) read_bone(r, m.bones[i], packed);
            c.count = n;
        } else if (morphs) {
            c.first = m.morphs.size();
            const std::uint32_t n = c.type == kXpmSubMotions ? r.u32() : 1;
            r.need(std::uint64_t(n) * 24);
            m.morphs.resize(c.first + n);
            for (std::size_t i = c.first; i < m.morphs.size(); ++i) read_morph(r, m.morphs[i]);
            c.count = n;
        } else {
            c.raw = r.blob(c.length);
        }
        // (tracks often declare more than is there, so their length is kept as written and nothing is skipped by it)
        const std::size_t used = r.pos - start;
        if (info && c.length > used) c.raw = r.blob(c.length - used);
        m.chunks.push_back(std::move(c));
    }
    return m;
}

std::vector<std::uint8_t> write_motion(const Motion& m) {
    Writer w;
    for (char c : {'X', m.skeletal ? 'S' : 'P', 'M', ' '}) w.u8(static_cast<std::uint8_t>(c));
    w.u8(m.major);
    w.u8(m.minor);
    w.u8(m.big_endian);
    w.u8(m.multiply_order);
    for (auto& c : m.chunks) {
        w.u32(static_cast<std::uint32_t>(c.type));
        const std::size_t length_at = w.out.size();
        w.u32(c.length);
        w.u32(static_cast<std::uint32_t>(c.version));
        const std::size_t start = w.out.size();
        const bool info = (c.type == kXsmInfo && c.version == 2) || (c.type == kXpmInfo && c.version == 1);
        const bool bones = (c.type == kXsmSubMotion || c.type == kXsmSubMotions) && (c.version == 1 || c.version == 2);
        const bool morphs = (c.type == kXpmSubMotion || c.type == kXpmSubMotions) && c.version == 1;
        if (bones && (c.first > m.bones.size() || c.count > m.bones.size() - c.first)) throw Error("motion: a chunk names bones that are not there");
        if (morphs && (c.first > m.morphs.size() || c.count > m.morphs.size() - c.first)) throw Error("motion: a chunk names face shapes that are not there");
        if (info) {
            if (c.type == kXsmInfo) w.f32(m.importance), w.f32(m.max_error);
            w.u32(m.fps);
            for (auto b : m.exporter) w.u8(b);
            w.str(m.source_app);
            w.str(m.original_file);
            w.str(m.export_date);
            w.str(m.motion_name);
        } else if (bones) {
            if (c.type == kXsmSubMotions) w.size(c.count);
            for (std::size_t i = 0; i < c.count; ++i) write_bone(w, m.bones[c.first + i], c.version == 2);
        } else if (morphs) {
            if (c.type == kXpmSubMotions) w.size(c.count);
            for (std::size_t i = 0; i < c.count; ++i) write_morph(w, m.morphs[c.first + i]);
        }
        w.out.insert(w.out.end(), c.raw.begin(), c.raw.end());
        if (!bones && !morphs) {
            Writer n;
            n.size(w.out.size() - start);
            std::copy(n.out.begin(), n.out.end(), w.out.begin() + static_cast<std::ptrdiff_t>(length_at));
        }
    }
    return std::move(w.out);
}

void set_motion_chunks(Motion& m) {
    m.chunks.clear();
    m.chunks.push_back({m.skeletal ? kXsmInfo : kXpmInfo, m.skeletal ? 2 : 1, 0, 0, 0, {}});
    MotionChunkInfo parts{m.skeletal ? kXsmSubMotions : kXpmSubMotions, m.skeletal ? 2 : 1, 0, 0, m.skeletal ? m.bones.size() : m.morphs.size(), {}};
    {
        std::uint64_t n = 4;
        for (auto& x : m.morphs) n += 24 + x.name.size() + x.keys.size() * 8;
        if (m.skeletal) n = 4;
        // (the exporter counts the fixed part and the scale rotations as if they were written in full: so do we)
        for (auto& b : m.bones) n += 136 + b.name.size() + (b.positions.size() + b.scales.size()) * 16 + b.rotations.size() * 12 + b.scale_rotations.size() * 20;
        if (n > 0xffffffffu) throw Error("motion: too many keys for the format");
        parts.length = static_cast<std::uint32_t>(n);
    }
    m.chunks.push_back(std::move(parts));
}

}  // namespace x4
