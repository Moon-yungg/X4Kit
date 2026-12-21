// lip sync files made of curves and read back; a project's lines saved, listed once and taken out without a trace
#include <cmath>
#include <fstream>

#include "check.h"
#include "x4/error.h"
#include "x4/voice.h"

namespace {

std::filesystem::path scratch(const char* name) {
    auto dir = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

x4::LipCurve curve(std::uint32_t sound, std::string shape = {}) {
    x4::LipCurve c;
    c.sound = sound;
    c.shape = std::move(shape);
    for (int i = 0; i <= 60; ++i) {
        c.times.push_back(static_cast<float>(i) / 30.0f);
        c.weights.push_back(i < 20 || i > 40 ? 0.0f : std::sin(static_cast<float>(i - 20) / 20.0f * 3.14159265f));
    }
    return c;
}

float at(const x4::LipCurve& c, float time) {
    for (std::size_t i = 1; i < c.times.size(); ++i)
        if (time <= c.times[i]) return c.weights[i - 1] + (c.weights[i] - c.weights[i - 1]) * (time - c.times[i - 1]) / (c.times[i] - c.times[i - 1]);
    return c.weights.back();
}

}  // namespace

TEST(voice_names) {
    const x4::VoiceLine l{49, 10201, 1000001};
    CHECK_EQ(l.key(), std::string("l049/10201/1000001"));
    CHECK_EQ(x4::lip_sync_path(l), std::string("voice-l049/10201/lipsync/1000001.xpm"));
    CHECK_EQ(x4::voice_path(l), std::string("voice-l049/10201/normal/1000001.ogg"));
    CHECK(x4::VoiceLine::parse(l.key()) == l);
    for (auto bad : {"", "l049", "l049/1", "l049/../1", "049/1/2", "l049/1/2/3", "l-49/1/2", "l049/1/2.xpm"}) CHECK(!x4::VoiceLine::parse(bad));
}

TEST(voice_lip_sync_round_trip) {
    const x4::VoiceLine l{44, 1, 2};
    const std::vector<x4::LipCurve> curves{curve(4), curve(128), curve(0, "arf.arf_emote_smile")};
    const auto file = x4::write_motion(x4::lip_motion(l, curves));
    const auto m = x4::read_motion(file);
    CHECK_EQ(m.morphs.size(), std::size_t(13));  // the rest, eleven sounds, one shape
    CHECK_EQ(m.chunks.size(), std::size_t(14));
    CHECK_EQ(m.morphs[1].max, 0.0f);  // M does not occur
    const auto back = x4::lip_curves(m);
    CHECK_EQ(back.size(), curves.size());
    for (std::size_t i = 0; i < back.size(); ++i) {
        CHECK_EQ(back[i].sound, curves[i].sound);
        CHECK_EQ(back[i].shape, curves[i].shape);
        CHECK(back[i].times.size() < 25);  // of 61: the still parts need no keys
        for (float t = 0; t <= 2; t += 0.01f) CHECK(std::abs(at(back[i], t) - at(curves[i], t)) < 0.004f);
    }
}

TEST(voice_lip_sync_refuses) {
    const x4::VoiceLine l{44, 1, 2};
    auto with = [&](auto change) {
        auto c = curve(4);
        change(c);
        return x4::lip_motion(l, {c});
    };
    CHECK_THROWS(with([](auto& c) { c.sound = 5; }));
    CHECK_THROWS(with([](auto& c) { c.sound = 1; }));
    CHECK_THROWS(with([](auto& c) { c.weights.pop_back(); }));
    CHECK_THROWS(with([](auto& c) { c.times[3] = c.times[2]; }));
    CHECK_THROWS(with([](auto& c) { c.weights[3] = NAN; }));
    CHECK_THROWS(x4::lip_motion(l, {curve(4), curve(4)}));
}

TEST(voice_project_lines) {
    const auto dir = scratch("x4kit-voice-test");
    const x4::VoiceLine a{49, 10201, 7}, b{44, 10002, 1};
    x4::save_lip_sync(dir, a, {curve(4)});
    x4::save_lip_sync(dir, b, {curve(8)});
    x4::save_lip_sync(dir, b, {curve(16)});  // again: replaced
    std::ofstream(dir / "subst" / "voice-l049" / "notes.txt") << "x";
    CHECK(x4::project_lines(dir) == (std::vector<x4::VoiceLine>{b, a}));
    x4::ProjectChange file;
    file.path = "subst/" + x4::lip_sync_path(a);
    auto told = x4::with_voice_changes(dir, {file}, [](auto& l) { return "line " + std::to_string(l.id); });
    CHECK_EQ(told.size(), std::size_t(2));
    CHECK_EQ(told[1].name, std::string("line 7"));
    CHECK_EQ(told[1].kind, std::string("voiceline"));
    CHECK(x4::remove_lip_sync(dir, b));
    CHECK(!x4::remove_lip_sync(dir, b));
    CHECK(!std::filesystem::exists(dir / "subst" / "voice-l044"));
    CHECK(x4::remove_lip_sync(dir, a));
    CHECK(std::filesystem::exists(dir / "subst" / "voice-l049" / "notes.txt"));  // somebody's file stays
    std::filesystem::remove(dir / "subst" / "voice-l049" / "notes.txt");
    std::filesystem::remove_all(dir);
}
