// lip sync files made of curves and read back; a project's lines saved, listed once and taken out without a trace
#include <cmath>
#include <fstream>

#include "check.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/error.h"
#include "x4/film.h"
#include "x4/media.h"
#include "x4/sound.h"
#include "x4/sound_file.h"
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

TEST(recordings_become_the_games_four_files) {
    // a quarter of a second of nothing, half a second of two tones, nothing again: stereo, 48 kHz, 16 bit
    x4::Recording r{48000, std::vector<float>(48000)};
    for (std::size_t i = 12000; i < 36000; ++i) r.samples[i] = 0.05f * (std::sin(static_cast<float>(i) * 0.0262f) + std::sin(static_cast<float>(i) * 0.262f));  // 200 and 2000 Hz
    const auto wav = x4::write_wav(r);
    CHECK_EQ(x4::read_recording(wav).samples.size(), std::size_t(48000));
    CHECK(std::abs(x4::read_recording(wav).samples[20000] - r.samples[20000]) < 0.001f);
    const auto files = x4::spoken_files(x4::read_recording(wav));
    CHECK(files == x4::spoken_files(x4::read_recording(wav)));
    const auto part = [](const x4::Recording& x, double hz) {  // how much of one tone is in it
        double a = 0, b = 0;
        for (std::size_t i = 0; i < x.samples.size(); ++i) a += x.samples[i] * std::cos(hz * 6.2831853 * static_cast<double>(i) / x.rate), b += x.samples[i] * std::sin(hz * 6.2831853 * static_cast<double>(i) / x.rate);
        return std::hypot(a, b) / static_cast<double>(x.samples.size());
    };
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto back = x4::read_recording(files[i]);
        CHECK_EQ(back.rate, 44100);
        CHECK(back.seconds() > 0.55 && back.seconds() < 0.62);  // the silence went, but for a breath on either side
        const double low = part(back, 200.2), high = part(back, 2001.5);
        CHECK(i ? low < high * 0.02 : low > high * 0.8);
        float peak = 0;
        for (float v : back.samples) peak = std::max(peak, std::abs(v));
        CHECK(peak > 0.1f && peak < 1.05f);
    }
    CHECK_THROWS(x4::spoken_files({44100, std::vector<float>(44100)}));
    CHECK_THROWS(x4::spoken_files({44100, {}}));
    CHECK_THROWS(x4::spoken_files({8000, std::vector<float>(8000 * 61, 0.5f)}));
    for (std::size_t cut : {0, 3, 11, 20, 43}) CHECK_THROWS(x4::read_recording(std::span(wav).first(cut)));
    for (std::size_t cut : {5, 60, 2000}) CHECK_THROWS(x4::read_recording(std::span(files[0]).first(cut)));
}

TEST(sound_tracks_of_a_choice) {
    const auto dir = scratch("x4kit-test-sound");
    std::filesystem::create_directories(dir / "game/mods/m/music/Cluster");
    std::ofstream(dir / "game/version.dat") << "800";
    x4::write_catalog(dir / "game/01.cat", {});
    std::ofstream(dir / "game/mods/m/content.xml") << "<content id='m' version='1'/>";
    std::ofstream(dir / "game/mods/m/music/Cluster/P1_Amb.ogg") << "x";
    x4::GameFsOptions o;
    o.game = dir / "game";
    o.select = x4::ExtensionSelect::None;
    o.extension_folders = {dir / "game/mods/m"};
    const auto fs = x4::GameFs::open(o);
    pugi::xml_document d;
    d.load_string("<soundlibrary><sound id='a'><sample selection='random'>"
                  "<select weight='3' start='extensions\\m\\music\\Cluster\\P1_Amb'/><select start='music\\gone'/><select weight='nan' start='x'/></sample></sound>"
                  "<sound id='b'><sample start='one'/></sound><sound id='c'/></soundlibrary>");
    const auto t = x4::sound_tracks(*fs, d, "a");
    CHECK_EQ(t.size(), std::size_t(3));
    CHECK_EQ(t[0].path, std::string("extensions/m/music/cluster/p1_amb.ogg"));
    CHECK(t[0].title == "P1_Amb" && t[0].weight == 3);
    CHECK(t[1].path.empty() && t[1].title == "gone" && t[1].weight == 1 && t[2].weight == 0);
    CHECK_EQ(x4::sound_tracks(*fs, d, "b").size(), std::size_t(1));
    CHECK(x4::sound_tracks(*fs, d, "c").empty() && x4::sound_tracks(*fs, d, "none").empty());
}

TEST(films_and_voices_of_the_menu) {
    const auto dir = scratch("x4kit-test-film");
    const auto put = [&](const char* rel, const char* text) {
        std::filesystem::create_directories((dir / rel).parent_path());
        std::ofstream(dir / rel, std::ios::binary) << text;
    };
    put("version.dat", "800");
    put("videos/one.mkv", "x");
    std::vector<x4::CatalogInput> in;
    const auto add = [&](const char* path, const char* text) {
        put((std::string("source/") + path).c_str(), text);
        in.push_back({path, dir / "source" / path});
    };
    add("cutscenes/a.xml", "<cutscene><director key='one'/><p><shot><video name='videos/one'/></shot></p></cutscene>");
    add("cutscenes/b.xml", "<cutscene><director key='none'/></cutscene>");
    add("cutscenes/c.xml", "<cutscene><p><shot><video name='../../secret'/></shot></p></cutscene>");
    add("libraries/gamestarts.xml", "<gamestarts><gamestart id='s' name='{1,2}'><cutscene ref='one'/></gamestart></gamestarts>");
    add("voice-l044/7/normal/1.ogg", "x");
    add("voice-l049/7/normal/1.ogg", "x");
    add("voice-l044/8/normal/2.ogg", "x");
    x4::write_catalog(dir / "01.cat", in);
    x4::GameFsOptions o;
    o.game = dir;
    const auto fs = x4::GameFs::open(o);
    const auto films = x4::film_library(*fs);
    CHECK_EQ(films->select_nodes("/films/film").size(), std::size_t(2));  // the scene without a video is none
    CHECK_EQ(std::string(films->select_node("//film[@id='one']/@name").attribute().value()), std::string("{1,2}"));
    CHECK_EQ(x4::film_file(*fs, "videos/one").filename().string(), std::string("one.mkv"));
    for (const char* bad : {"videos/gone", "videos/../../secret", "c:/one", "01", ""}) CHECK(x4::film_file(*fs, bad).empty());

    pugi::xml_document d;
    d.load_string("<voicesequences><voicesequence id='v' page='7'><delay time='1'/><speak line='1'/><speak page='8' line='2'/><speak line='99'/></voicesequence></voicesequences>");
    const auto t = x4::voice_tracks(*fs, d, "v", 49);
    CHECK_EQ(t.size(), std::size_t(3));
    CHECK_EQ(t[0].path, std::string("voice-l049/7/normal/1.ogg"));
    CHECK_EQ(t[1].path, std::string("voice-l044/8/normal/2.ogg"));  // not spoken in that language: English
    CHECK(t[2].path.empty() && t[2].title == "{7,99}");
}

TEST(media_of_a_mod_and_what_names_them) {
    const auto dir = scratch("x4kit-test-media");
    const auto put = [&](const std::string& rel, const char* text) {
        std::filesystem::create_directories((dir / rel).parent_path());
        std::ofstream(dir / rel, std::ios::binary) << text;
    };
    put("game/version.dat", "900");
    put("source/a", "x");
    put("source/icons", "<icons/>");
    x4::write_catalog(dir / "game/01.cat", {{"assets/textures/ui/old.gz", dir / "source/a"}, {"libraries/icons.xml", dir / "source/icons"}});
    put("mod/content.xml", "<content id='my_mod' name='M' version='100'/>");
    put("mod/libraries/icons.xml", "<diff><add sel='/icons'><icon name='a' texture='Extensions\\my_mod\\assets\\textures\\ui\\Mine.tga'/></add></diff>");
    put("mod/assets/textures/ui/mine.gz", "abc");
    put("mod/assets/textures/ui/idle.gz", "x");
    put("mod/assets/textures/ui/note.txt", "x");
    put("mod/voice-l049/7/normal/1.ogg", "x");
    put("mod/videos/one.mkv", "x");
    x4::GameFsOptions o;
    o.game = dir / "game", o.extension_folders = {dir / "mod"};
    const auto project = x4::parse_extension(dir / "mod");
    auto views = x4::open_views(o);
    const auto all = x4::project_media(*views.with, *views.without, project);
    CHECK_EQ(all.size(), std::size_t(4));
    auto one = [&](std::string_view end) {
        for (auto& m : all)
            if (m.path.ends_with(end)) return m;
        return x4::MediaFile{};
    };
    CHECK(one("mine.gz").used_by == std::vector<std::string>{"libraries/icons.xml"} && one("mine.gz").kind == "picture" && one("mine.gz").size == 3);
    CHECK(one("idle.gz").used_by.empty() && one("1.ogg").voice == 49 && one("1.ogg").kind == "sound" && one("one.mkv").kind == "film");
    CHECK_THROWS(x4::remove_media(*views.with, *views.without, project, "libraries/icons.xml"));
    CHECK_THROWS(x4::remove_media(*views.with, *views.without, project, "../mod/content.xml"));
    CHECK_THROWS(x4::remove_media(*views.with, *views.without, project, "assets/textures/ui/old.gz"));
    x4::remove_media(*views.with, *views.without, project, one("idle.gz").path);
    CHECK(!std::filesystem::exists(dir / "mod/assets/textures/ui/idle.gz") && std::filesystem::exists(dir / "mod/assets/textures/ui/mine.gz"));
}
