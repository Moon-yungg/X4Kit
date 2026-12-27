// The movements of the game's ships as rows to edit, and back into tracks (ship_motion.h, docs/formats/ani.md)
#include "x4/ship_motion.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <numbers>

#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/model.h"

namespace x4 {
namespace {

using V3 = std::array<float, 3>;
constexpr float kDegrees = 180 / std::numbers::pi_v<float>;
constexpr float kShortest = 0.1f, kLongest = 3600;  // (a Xenon mothership takes 333 s)

// what the element says; `text` itself decides whether a row is still the game's
std::string number(float v, int digits) {
    if (!std::isfinite(v)) return "0";
    auto s = std::format("{:.{}f}", v, digits);
    s.erase(s.find_last_not_of('0') + 1);
    if (s.ends_with('.')) s.pop_back();
    return s == "-0" || s.empty() ? "0" : s;
}
float read(std::string_view s, const std::string& what) {
    float v = 0;
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || end != s.data() + s.size() || !std::isfinite(v)) throw Error(what + ": not a number: " + std::string(s));
    return v;
}
V3 read3(std::string_view s, const std::string& what) {
    V3 v{};
    std::size_t n = 0;
    for (std::size_t at = 0; at < s.size();) {
        const auto end = std::min(s.find(' ', at), s.size());
        if (end > at) {
            if (n == 3) throw Error(what + ": three angles are wanted");
            v[n++] = read(s.substr(at, end - at), what);
        }
        at = end + 1;
    }
    if (n && n != 3) throw Error(what + ": three angles are wanted");
    return v;
}

struct Pieces {
    const AniTrack *there = nullptr, *held = nullptr, *back = nullptr, *loop = nullptr;
};
struct Row {
    std::string id, part, there, back, turn;
    std::array<std::string, 3> shift;
    bool loop = false;
    V3 way{}, turned{};                  // the same unrounded: what is typed is to be what comes back
    float seconds = 0, seconds_back = 0;
};

bool stirs(const std::vector<AniKey>& keys) {
    return std::ranges::any_of(keys, [&](auto& k) { return k.value != keys.front().value; });
}
bool finite(const AniTrack& t) {
    if (!std::isfinite(t.duration) || t.duration <= 0) return false;
    for (auto& keys : t.keys)
        for (auto& k : keys)
            for (float v : k.value) if (!std::isfinite(v)) return false;
    return true;
}

// by movement and part, in the file's order
std::vector<std::pair<std::pair<std::string, std::string>, Pieces>> pieces_of(const std::vector<AniTrack>& tracks) {
    std::vector<std::pair<std::pair<std::string, std::string>, Pieces>> out;
    std::map<std::pair<std::string, std::string>, std::size_t> at;
    for (auto& t : tracks) {
        const auto s = motion_state(t.animation);
        if (!s || !finite(t)) continue;
        const std::pair key(s->id, normalize_path(t.part));
        auto [it, fresh] = at.try_emplace(key, out.size());
        if (fresh) out.push_back({key, {}});
        auto& p = out[it->second].second;
        auto*& to = s->piece == MotionState::There ? p.there : s->piece == MotionState::Held ? p.held : s->piece == MotionState::Back ? p.back : p.loop;
        if (!to) to = &t;
    }
    return out;
}

V3 way(const AniTrack& t, std::size_t channel) {
    V3 d{};
    if (auto& k = t.keys[channel]; !k.empty())
        for (std::size_t i = 0; i < 3; ++i) d[i] = k.back().value[i] - k.front().value[i];
    return d;
}

std::vector<Row> rows_of(const std::vector<AniTrack>& now, const std::vector<AniTrack>& game) {
    const auto old = pieces_of(game), all = pieces_of(now);
    auto moves = [](const AniTrack* t) { return t && (stirs(t->keys[0]) || stirs(t->keys[1])); };
    std::map<std::string, std::pair<float, float>> seconds;  // of a whole movement: its longest part
    std::vector<Row> out;
    for (auto& [key, was] : old) {
        const auto it = std::ranges::find(all, key, [](auto& p) { return p.first; });
        const Pieces& p = it == all.end() ? was : it->second;
        if (was.loop ? !moves(was.loop) || !p.loop : !(moves(was.there) || moves(was.back)) || !p.there) continue;
        auto& s = seconds[key.first];
        if (p.loop && was.loop) s.first = std::max(s.first, p.loop->duration);
        else s.first = std::max(s.first, p.there->duration), s.second = std::max(s.second, p.back ? p.back->duration : 0.0f);
        Row r;
        r.id = key.first, r.part = (was.loop ? was.loop : was.there)->part, r.loop = was.loop != nullptr;
        if (!r.loop) r.way = way(*p.there, 0), r.turned = way(*p.there, 1);
        for (std::size_t i = 0; i < 3; ++i) r.shift[i] = number(r.way[i], 3);
        const auto& turn = r.turned;
        r.turn = number(turn[0] * kDegrees, 2) + " " + number(turn[1] * kDegrees, 2) + " " + number(turn[2] * kDegrees, 2);
        out.push_back(std::move(r));
    }
    for (auto& r : out) {
        const auto& s = seconds[r.id];
        r.seconds = s.first, r.seconds_back = s.second;
        r.there = number(s.first, 2);
        r.back = s.second > 0 ? number(s.second, 2) : "";
    }
    return out;
}

// the values of a key's two handles, each beside its time (rest begins at byte 28 of the key; 28, 44, 60: per axis time and value
// of the one after, time and value of the one before)
float handle(const AniKey& k, std::size_t at) {
    float v;
    std::memcpy(&v, k.rest.data() + at, 4);
    return v;
}
void set_handle(AniKey& k, std::size_t at, float v) { std::memcpy(k.rest.data() + at, &v, 4); }

// `more` is added to where the part is at `moved`'s end of the track, nothing at the other
void stretch(AniTrack& t, std::size_t channel, const V3& more, MotionState::Piece piece, const V3& rest) {
    if (more == V3{}) return;
    auto& keys = t.keys[channel];
    const float length = t.duration;
    if (piece == MotionState::Held) {
        if (keys.empty()) keys.push_back({rest, {2, 2, 2}});
        for (auto& k : keys)
            for (std::size_t i = 0; i < 3; ++i) {
                k.value[i] += more[i];
                set_handle(k, i * 16 + 4, handle(k, i * 16 + 4) + more[i]), set_handle(k, i * 16 + 12, handle(k, i * 16 + 12) + more[i]);
            }
        return;
    }
    if (keys.empty()) keys.push_back({rest, {2, 2, 2}});
    if (keys.size() == 1 || !(keys.back().time > keys.front().time)) {
        const V3 stays = piece == MotionState::There ? keys.front().value : keys.back().value;
        keys = {{stays, {2, 2, 2}}, {stays, {2, 2, 2}}};
        keys[1].time = length;
    }
    const bool out = piece == MotionState::There;
    const float begin = keys.front().time, span = keys.back().time - begin;
    for (std::size_t i = 0; i < 3; ++i) {
        if (more[i] == 0) continue;
        const float from = (out ? keys.front() : keys.back()).value[i], to = (out ? keys.back() : keys.front()).value[i];
        float most = 0;
        for (auto& k : keys) most = std::max(most, std::abs(k.value[i] - from));
        // in proportion where the way itself is what the keys do; where they end near where they began that would tear them apart
        const bool scaled = std::abs(to - from) > 1e-3f && std::abs(to - from) >= most * 0.5f;
        auto moved = [&](float value, float time) {
            if (scaled) return from + (value - from) * ((to - from + more[i]) / (to - from));
            const float s = std::clamp((time - begin) / span, 0.0f, 1.0f);
            return value + more[i] * (out ? s : 1 - s);
        };
        for (std::size_t n = 0; n < keys.size(); ++n) {
            auto& k = keys[n];
            // (the handles stand at a third of the way to their neighbours, whatever time they name)
            const float after = n + 1 < keys.size() ? k.time + (keys[n + 1].time - k.time) / 3 : k.time;
            const float before = n ? k.time - (k.time - keys[n - 1].time) / 3 : k.time;
            if (k.interpolation[i] == 5) set_handle(k, i * 16 + 4, moved(handle(k, i * 16 + 4), after));
            if (n && keys[n - 1].interpolation[i] == 5) set_handle(k, i * 16 + 12, moved(handle(k, i * 16 + 12), before));
            // a key that holds until the next one: what stood still on the way now has a way to go
            else if (!scaled && k.interpolation[i] == 1 && n + 1 < keys.size() && keys[n + 1].value[i] == k.value[i]) k.interpolation[i] = 2;
        }
        for (auto& k : keys) k.value[i] = moved(k.value[i], k.time);
    }
}

void quicken(AniTrack& t, float factor) {
    if (factor == 1) return;
    t.duration *= factor;
    for (auto& keys : t.keys)
        for (auto& k : keys) {
            k.time *= factor;
            for (std::size_t i = 0; i < 3; ++i) set_handle(k, i * 16, handle(k, i * 16) * factor), set_handle(k, i * 16 + 8, handle(k, i * 16 + 8) * factor);
        }
}

float seconds_of(const char* text, const std::string& what) {
    const float v = read(text, what);
    if (v < kShortest || v > kLongest) throw Error(std::format("{}: between {} and {} seconds", what, kShortest, kLongest));
    return v;
}

struct Times {
    std::string there, back;          // as the document says
    std::string was_there, was_back;  // and as the game has it
    float seconds = 0, seconds_back = 0;
    float factor(bool of_back) const {
        const auto &now = of_back ? back : there, &was = of_back ? was_back : was_there;
        return now == was ? 1 : read(now, "seconds") / (of_back ? seconds_back : seconds);
    }
};
std::map<std::string, Times> times_of(const pugi::xml_document& motions, const std::vector<Row>& game) {
    std::map<std::string, Times> out;
    for (auto& r : game) out[r.id] = {r.there, r.back, r.there, r.back, r.seconds, r.seconds_back};
    for (auto m : motions.child("motions").children("motion")) {
        const std::string name = m.attribute("name").value(), id = name.substr(0, name.find('/'));
        const auto it = out.find(id);
        if (it == out.end()) continue;
        // (they are one movement's: the first row that says something else than the game says it for all)
        auto& t = it->second;
        if (const std::string v = m.attribute("there").value(); t.there == t.was_there && !v.empty() && v != t.was_there) seconds_of(v.c_str(), name), t.there = v;
        if (const std::string v = m.attribute("back").value(); t.back == t.was_back && !t.was_back.empty() && !v.empty() && v != t.was_back) seconds_of(v.c_str(), name), t.back = v;
    }
    return out;
}

}  // namespace

std::optional<MotionState> motion_state(std::string_view animation) {
    const std::string name = normalize_path(animation);
    if (name == "loop" || name == "loop_active") return MotionState{MotionState::Loop, "loop"};
    const auto cut = name.rfind('_');
    if (cut == std::string::npos || cut == 0) return std::nullopt;
    const std::string id = name.substr(0, cut), piece = name.substr(cut + 1);
    if (id.starts_with("doors") || id.starts_with("turret_") || id == "turret" || id == "turretloop" || id == "gun" || id == "lasertower" || id.starts_with("chair") || id.find_first_of("/[ ") != std::string::npos)
        return std::nullopt;
    if (piece == "opening" || piece == "activating") return MotionState{MotionState::There, id};
    if (piece == "open" || piece == "active") return MotionState{MotionState::Held, id};
    if (piece == "closing" || piece == "deactivating") return MotionState{MotionState::Back, id};
    return std::nullopt;
}

std::vector<AniTrack> component_tracks(const GameFs& fs, const std::string& geometry) {
    const auto* vf = geometry.empty() ? nullptr : fs.find(geometry + ".ani");
    if (!vf || !vf->base) return {};
    try {
        return read_ani(fs.read(*vf->base));
    } catch (const Error&) {
        return {};
    }
}

XmlDoc motion_document(const pugi::xml_node& component, const std::vector<AniTrack>& now, const std::vector<AniTrack>& game) {
    auto doc = std::make_unique<pugi::xml_document>();
    auto root = doc->append_child("motions");
    std::map<std::string, pugi::xml_node> parts;
    for (auto con : component.child("connections").children("connection"))
        for (auto part : con.child("parts").children("part")) parts.try_emplace(normalize_path(part.attribute("name").value()), part);
    for (auto& r : rows_of(now, game)) {
        const auto part = parts.find(normalize_path(r.part));
        if (part == parts.end()) continue;  // (a track of something the component no longer has)
        auto m = root.append_child("motion");
        m.append_attribute("name") = (r.id + "/" + r.part).c_str();
        if (r.loop) m.append_attribute("loop") = "1";
        m.append_attribute("there") = r.there.c_str();
        if (!r.back.empty()) m.append_attribute("back") = r.back.c_str();
        if (r.loop) continue;
        m.append_attribute("x") = r.shift[0].c_str(), m.append_attribute("y") = r.shift[1].c_str(), m.append_attribute("z") = r.shift[2].c_str();
        m.append_attribute("turn") = r.turn.c_str();
        // where a track without keys has the part: a key takes the place of what the part itself says
        if (const auto rest = read_offset(part->second); rest.pos != V3{} || rest.rot != std::array<float, 4>{0, 0, 0, 1}) {
            const auto a = ani_angles(rest.rot);
            m.append_attribute("rest") = std::format("{} {} {} {} {} {}", rest.pos[0], rest.pos[1], rest.pos[2], a[0], a[1], a[2]).c_str();
        }
    }
    return doc;
}

std::vector<AniTrack> moved_tracks(const std::vector<AniTrack>& game, const pugi::xml_document& motions) {
    const auto rows = rows_of(game, game);
    const auto times = times_of(motions, rows);
    auto out = game;
    auto each = [&](const std::string& id, const std::string* part, auto&& change) {
        for (auto& t : out)
            if (const auto s = motion_state(t.animation); s && s->id == id && (!part || normalize_path(t.part) == *part)) change(t, s->piece);
    };
    for (auto m : motions.child("motions").children("motion")) {
        const std::string name = m.attribute("name").value();
        const auto cut = name.find('/');
        const std::string id = name.substr(0, cut), part = cut == std::string::npos ? "" : normalize_path(name.substr(cut + 1));
        const auto row = std::ranges::find_if(rows, [&](auto& r) { return r.id == id && normalize_path(r.part) == part; });
        if (row == rows.end()) throw Error("the ship has no such movement: " + name);
        if (row->loop) continue;
        std::array<V3, 2> more{}, rest{};
        for (std::size_t i = 0; i < 3; ++i) {
            const std::string text = m.attribute(i == 0 ? "x" : i == 1 ? "y" : "z").value();
            if (text != row->shift[i]) more[0][i] = (text.empty() ? 0 : read(text, name)) - row->way[i];
            if (std::abs(more[0][i]) > 100000) throw Error(name + ": too far");
        }
        if (const std::string text = m.attribute("turn").value(); text != row->turn) {
            const auto to = read3(text, name), from = read3(row->turn, name);  // (an angle left as it was stays to the last digit)
            for (std::size_t i = 0; i < 3; ++i) {
                if (std::abs(to[i]) > 3600) throw Error(name + ": more than ten turns");
                if (to[i] != from[i]) more[1][i] = to[i] / kDegrees - row->turned[i];
            }
        }
        std::array<float, 6> at{};
        std::size_t n = 0;
        for (std::string_view s = m.attribute("rest").value(); !s.empty() && n < 6;) {
            const auto end = std::min(s.find(' '), s.size());
            at[n++] = read(s.substr(0, end), name);
            s.remove_prefix(std::min(end + 1, s.size()));
        }
        rest = {V3{at[0], at[1], at[2]}, V3{at[3], at[4], at[5]}};
        each(id, &part, [&](AniTrack& t, MotionState::Piece piece) {
            for (std::size_t c = 0; c < 2; ++c) stretch(t, c, more[c], piece, rest[c]);
        });
    }
    for (auto& [id, time] : times) {
        const float there = time.factor(false), back = time.factor(true);
        each(id, nullptr, [&](AniTrack& t, MotionState::Piece piece) {
            if (piece == MotionState::There || piece == MotionState::Loop) quicken(t, there);
            else if (piece == MotionState::Back) quicken(t, back);
        });
    }
    return out;
}

void set_motion_frames(pugi::xml_node component, const pugi::xml_node& game, const pugi::xml_document& motions, const std::vector<AniTrack>& game_tracks) {
    const auto times = times_of(motions, rows_of(game_tracks, game_tracks));
    for (auto con : component.child("connections").children("connection")) {
        auto animations = con.child("animations");
        // moving textures count in the same frames: their keys would no longer meet them
        if (!animations || con.find_node([](const pugi::xml_node& n) { return std::string_view(n.name()) == "uv_animations"; })) continue;
        const auto before = game.child("connections").find_child_by_attribute("connection", "name", con.attribute("name").value()).child("animations");
        float shift = 0;
        for (auto a : animations.children("animation")) {
            auto start = a.attribute("start"), end = a.attribute("end");
            const auto was = before.find_child_by_attribute("animation", "name", a.attribute("name").value());
            if (!start || !end) continue;
            const float from = (was ? was.attribute("start") : start).as_float(), to = (was ? was.attribute("end") : end).as_float();
            float length = to - from;
            if (const auto s = motion_state(a.attribute("name").value()); s && s->piece != MotionState::Held)
                if (const auto t = times.find(s->id); t != times.end())
                    // (parts of one movement may take different times: each keeps its share)
                    if (const float factor = t->second.factor(s->piece == MotionState::Back); factor != 1) {
                        // (most of the game's count from their first frame to their last, which is one less than the time says)
                        float less = 0;
                        for (auto& track : game_tracks)
                            if (normalize_path(track.animation) == normalize_path(a.attribute("name").value()) && con.child("parts").find_child([&](const pugi::xml_node& p) { return normalize_path(p.attribute("name").value()) == normalize_path(track.part); }))
                                if (const float d = std::round(track.duration * 30 - length); std::abs(d) <= 1) less = d;
                        length = std::max(1.0f, std::round((length + less) * factor) - less);
                    }
            const float new_start = from + shift, new_end = new_start + length;
            if (start.as_float() != new_start) start.set_value(number(new_start, 3).c_str());
            if (end.as_float() != new_end) end.set_value(number(new_end, 3).c_str());
            shift += length - (to - from);
        }
    }
}

}  // namespace x4
