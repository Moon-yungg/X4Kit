// x4kit-fuzz: mutates real (or synthetic) inputs and feeds them to every parser that reads game or mod files.
// A parser must answer hostile input with x4::Error or a result: never a crash, another exception, a huge
// allocation or a run of seconds (CLAUDE.md). Deterministic: --seed N reproduces a run; a crashing input is written
// to x4kit-fuzz-crash.bin beside the working folder before the process dies.
//
//   x4kit-fuzz [--seconds 10] [--seed 1] [--game <folder>] [--synthetic] [--keep]
//   --keep: every input goes to x4kit-fuzz-last.bin (its parser: .txt) before it is tried, for a death no handler sees (0xC0000409)
//   --input <parser> <file>: that one input alone
//   without a game (or with --synthetic) only the built-in seeds are used (ctest runs that for a few seconds)
#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <functional>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#include "../core/src/own_meshes.h"
#include "x4/ani.h"
#include "x4/catalog.h"
#include "x4/character.h"
#include "x4/collision.h"
#include "x4/error.h"
#include "x4/gamefs.h"
#include "x4/gamelog.h"
#include "x4/gametest.h"
#include "x4/gltf.h"
#include "x4/image.h"
#include "x4/inflate.h"
#include "x4/script.h"
#include "x4/text.h"
#include "x4/material.h"
#include "x4/texture.h"
#include "x4/ui.h"
#include "x4/motion.h"
#include "x4/report.h"
#include "x4/voice.h"
#include "x4/xac.h"
#include "x4/station.h"
#include "x4/station_check.h"
#include "x4/film.h"
#include "x4/sound_file.h"
#include "x4/xmf.h"
#include "x4/scene.h"
#include "x4/ship.h"
#include "x4/walkmap.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace {

using Bytes = std::vector<std::uint8_t>;

struct Target {
    const char* name;
    std::vector<Bytes> seeds;
    std::function<void(const Bytes&)> run;
    std::size_t runs = 0, errors = 0, slow = 0;
};

// the input being parsed right now, for the crash handler
const Bytes* g_current = nullptr;
const char* g_target = "";

#ifdef _WIN32
[[noreturn]] void died(unsigned long code, const void* where = nullptr) {
    std::FILE* f = nullptr;
    if (fopen_s(&f, "x4kit-fuzz-crash.bin", "wb") == 0 && f) {
        if (g_current && !g_current->empty()) std::fwrite(g_current->data(), 1, g_current->size(), f);
        std::fclose(f);
    }
    std::fprintf(stderr, "CRASH 0x%08lx at +0x%llx in %s (%zu bytes): input saved to x4kit-fuzz-crash.bin\n", code,  // (the place: link with /MAP)
                 where ? static_cast<unsigned long long>(static_cast<const char*>(where) - reinterpret_cast<const char*>(GetModuleHandleW(nullptr))) : 0ull, g_target, g_current ? g_current->size() : 0);
    std::fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 3);
    std::abort();
}
LONG WINAPI on_crash(EXCEPTION_POINTERS* e) { died(e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress); }

std::size_t peak_memory() {
    PROCESS_MEMORY_COUNTERS c{};
    GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c);
    return c.PeakWorkingSetSize;
}
#else
void on_crash(int signal) {
    if (std::FILE* f = std::fopen("x4kit-fuzz-crash.bin", "wb")) {
        if (g_current && !g_current->empty()) std::fwrite(g_current->data(), 1, g_current->size(), f);
        std::fclose(f);
    }
    std::fprintf(stderr, "CRASH signal %d in %s (%zu bytes): input saved to x4kit-fuzz-crash.bin\n", signal, g_target, g_current ? g_current->size() : 0);
    std::_Exit(3);
}

std::size_t peak_memory() {
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    return static_cast<std::size_t>(u.ru_maxrss) * 1024;
}
#endif

Bytes to_bytes(std::string_view s) { return Bytes(s.begin(), s.end()); }
std::string_view as_text(const Bytes& b) { return {reinterpret_cast<const char*>(b.data()), b.size()}; }

// one to a few edits: the interesting integers (0, 1, -1, INT_MAX, near the file size) hit size and count fields,
// block moves and repeats hit structure, single bytes hit everything else
Bytes mutate(const Bytes& seed, std::mt19937_64& rng) {
    Bytes b = seed;
    auto pick = [&](std::size_t n) { return n ? static_cast<std::size_t>(rng() % n) : 0; };
    int edits = 1 + static_cast<int>(pick(4));
    for (int i = 0; i < edits; ++i) {
        switch (pick(8)) {
            case 0:  // flip a bit
                if (!b.empty()) b[pick(b.size())] ^= static_cast<std::uint8_t>(1u << pick(8));
                break;
            case 1:  // overwrite a byte
                if (!b.empty()) b[pick(b.size())] = static_cast<std::uint8_t>(rng());
                break;
            case 2: {  // an interesting 32-bit little-endian value
                if (b.size() < 4) break;
                const std::uint32_t values[] = {0, 1, 0xffffffffu, 0x7fffffffu, 0x80000000u,
                                                static_cast<std::uint32_t>(b.size()),
                                                static_cast<std::uint32_t>(b.size() * 2), 0x10000u};
                std::uint32_t v = values[pick(std::size(values))];
                std::memcpy(b.data() + pick(b.size() - 3), &v, 4);
                break;
            }
            case 3:  // cut the end off
                b.resize(pick(b.size() + 1));
                break;
            case 4: {  // delete a block
                if (b.empty()) break;
                auto at = pick(b.size());
                b.erase(b.begin() + static_cast<std::ptrdiff_t>(at),
                        b.begin() + static_cast<std::ptrdiff_t>(std::min(b.size(), at + 1 + pick(64))));
                break;
            }
            case 5: {  // repeat a block
                if (b.empty()) break;
                auto at = pick(b.size());
                Bytes block(b.begin() + static_cast<std::ptrdiff_t>(at),
                            b.begin() + static_cast<std::ptrdiff_t>(std::min(b.size(), at + 1 + pick(256))));
                b.insert(b.begin() + static_cast<std::ptrdiff_t>(pick(b.size() + 1)), block.begin(), block.end());
                break;
            }
            case 6: {  // insert random bytes
                Bytes junk(1 + pick(16));
                for (auto& j : junk) j = static_cast<std::uint8_t>(rng());
                b.insert(b.begin() + static_cast<std::ptrdiff_t>(pick(b.size() + 1)), junk.begin(), junk.end());
                break;
            }
            default: {  // text: a digit or quote somewhere (selectors, sizes, attribute ends)
                static const char chars[] = "0123456789'\"<>[]@/{}()\\&;=-,. \n";
                if (!b.empty()) b[pick(b.size())] = static_cast<std::uint8_t>(chars[pick(sizeof chars - 1)]);
                break;
            }
        }
    }
    return b;
}

// small valid inputs, so the smoke run needs no game
void synthetic_seeds(std::vector<Target>& t) {
    auto add = [&](const char* name, Bytes b) {
        for (auto& x : t)
            if (std::string_view(x.name) == name) x.seeds.push_back(std::move(b));
    };
    add("catalog", to_bytes("libraries/wares.xml 10 1600000000 0123456789abcdef0123456789abcdef\n"
                            "assets/a b.xml 5 1600000001 0123456789abcdef0123456789abcdef\n"));
    const char* base = "<wares><ware id=\"a\" name=\"{1,2}\"><price min=\"1\"/><x/><x/></ware><!-- m --><ware id='b'/></wares>";
    const char* diff = "<diff><add sel=\"/wares\" pos=\"prepend\"><ware id='c'/></add><replace sel=\"//ware[@id='a']/@name\">x</replace>"
                       "<remove sel=\"//comment()\"/><add sel=\"//ware[@id='b']\" type=\"@v\" if=\"not(//ware[@id='z'])\">1</add></diff>";
    add("xml", to_bytes(base));
    add("xml", to_bytes(diff));
    add("patch", to_bytes(diff));
    add("diffgen", to_bytes(base));
    add("script", to_bytes("<mdscript name='A'><cues><cue name=\"S\"><!-- c --><x a=\"[ware.a, {1,2}, macro.b, md.Setup.Start.$x, 'q\\'']\"/></cue></cues></mdscript>"));
    add("texts", to_bytes("<language id=\"44\"><page id=\"1\"><t id=\"2\">Hi (note) \\(x\\) {1,3}</t><t id=\"3\">{1,2}\\n\\033</t></page></language>"));
    add("log", to_bytes("Logfile started, time Sun Dec 20 22:36:53 2026\n[=ERROR=] 0.00 A():\nmore\n[General] 1.5 =====\n"));
    for (const char* cc : {"DXT1", "DXT5", "ATI1", "DX10", ""}) {  // 8x8 with two mip levels; "": 32-bit BGRA
        Bytes b(128 + 20 + 340, 0x5a);
        std::memset(b.data(), 0, 148);
        std::memcpy(b.data(), "DDS ", 4);
        auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(b.data() + at, &v, 4); };
        put(4, 124), put(12, 8), put(16, 8), put(28, 2), put(76, 32);
        put(80, *cc ? 4 : 0x41), put(88, 32), put(92, 0xff0000), put(96, 0xff00), put(100, 0xff), put(104, 0xff000000);
        std::memcpy(b.data() + 84, cc, std::strlen(cc));
        put(128, 98), put(132, 3), put(140, 1);  // (DX10 header: BC7; pixels to the others)
        add("dds", std::move(b));
    }
    add("gzip", {0x1f, 0x8b, 8, 8, 0, 0, 0, 0, 0, 0, 'n', 0, 1, 2, 0, 0xfd, 0xff, 'h', 'i', 0xac, 0x2a, 0x93, 0xd8, 2, 0, 0, 0});
    {
        // a model of two bones and one triangle; mutated headers reach every table it has
        x4::GltfFile g;
        g.nodes.resize(3);
        g.nodes[0].name = "Hips";
        g.nodes[1].name = "Head";
        g.nodes[1].parent = 0;
        g.nodes[1].translation = {0, 0.6f, 0};
        g.nodes[2].mesh = g.nodes[2].skin = 0;
        g.skins.push_back({"s", {0, 1}, {g.nodes[0].local, g.nodes[0].local}});
        x4::GltfPrimitive p;
        p.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        p.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1};
        p.uvs = {0, 0, 1, 0, 0, 1};
        p.influences = 4;
        p.joints = {0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
        p.weights = {0.5f, 0.5f, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
        p.indices = {0, 1, 2};
        p.targets = {{{0, 2}, {0, 1, 0, 0, 0, 1}, {0, 0, 1, 0, 0, 1}, {}}, {}};
        g.meshes.push_back({"m", {p}, {"eyeBlinkLeft", "eyeBlinkRight"}});
        add("gltf", x4::write_glb(g));
        const auto text = std::string(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":36,"uri":"data:x;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],)") +
                          R"("bufferViews":[{"buffer":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3","count":3}],)" +
                          R"("meshes":[{"primitives":[{"mode":6,"attributes":{"POSITION":0}}]}],"nodes":[{"mesh":0,"scale":[2,2,2]}]})";
        add("gltf", to_bytes(text));
        x4::Image img{16, 16, {}};
        for (int i = 0; i < 1024; ++i) img.rgba.push_back(static_cast<std::uint8_t>(i * 7));
        add("image", x4::write_png(img));
    }
    add("inflate", x4::zlib_store(to_bytes("some data some data")));
    // models of other programs (x4/scene.h): an OBJ quad with two materials, an ASCII FBX triangle with a material
    add("obj", to_bytes("mtllib m.mtl\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvn 0 0 1\n"
                        "usemtl a\nf 1/1/1 2/2/1 3/3/1\nusemtl b\nf 1/1/1 3/3/1 4/1/1\no second\nf 4 3 2 1\n"));
    add("component", to_bytes("<components><component name='a' class='ship_s'><source geometry='a_data'/><connections>"
                              "<connection name='c1' tags='part'><offset><position x='10' y='0' z='1'/><quaternion qx='0' qy='0' qz='0' qw='1'/></offset><parts><part name='p'/></parts></connection>"
                              "<connection name='c2' parent='p' tags='engine'/><connection name='c3' parent='p' tags='part'><parts><part name='p'/><part name='q'/></parts></connection>"
                              "</connections></component></components>"));
    add("fbx", to_bytes("; FBX 7.4.0 project file\nFBXHeaderExtension:  {\n FBXHeaderVersion: 1003\n FBXVersion: 7400\n}\n"
                        "GlobalSettings:  {\n Version: 1000\n Properties70:  {\n  P: \"UpAxis\", \"int\", \"Integer\", \"\",2\n"
                        "  P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",100\n }\n}\nObjects:  {\n"
                        " Geometry: 1, \"Geometry::tri\", \"Mesh\" {\n  Vertices: *9 {\n   a: 0,0,0,1,0,0,0,1,0\n  }\n"
                        "  PolygonVertexIndex: *3 {\n   a: 0,1,-3\n  }\n  GeometryVersion: 124\n }\n"
                        " Model: 2, \"Model::tri\", \"Mesh\" {\n  Version: 232\n  Properties70:  {\n"
                        "   P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",1,2,3\n  }\n }\n"
                        " Material: 3, \"Material::hull\", \"\" {\n  Properties70:  {\n   P: \"DiffuseColor\", \"Color\", \"\", \"A\",0.8,0.2,0.1\n  }\n }\n}\n"
                        "Connections:  {\n C: \"OO\",1,2\n C: \"OO\",2,0\n C: \"OO\",3,2\n}\n"));
    {
        // a hull quad as X4Kit writes them: 36-byte vertices, 16-bit indices, one material
        x4::XmfFile f;
        f.primitive = 4, f.vertex_count = 4, f.index_count = 6;
        x4::XmfBuffer v;
        v.format = x4::kXmfDeclared, v.compressed = true, v.item_count = 4, v.item_size = 16;
        v.elements = {{x4::kFloat3, x4::kPosition, 0, 0}, {x4::kD3dColor, x4::kNormal, 0, 12}};
        for (int i = 0; i < 4; ++i) {
            const float p[3] = {float(i & 1), float(i >> 1), 0};
            const auto* q = reinterpret_cast<const std::uint8_t*>(p);
            v.data.insert(v.data.end(), q, q + 12);
            v.data.insert(v.data.end(), {127, 127, 255, 255});
        }
        x4::XmfBuffer ix;
        ix.type = 30, ix.format = x4::kXmfIndex16, ix.compressed = true, ix.item_count = 6, ix.item_size = 2;
        ix.data = {0, 0, 1, 0, 2, 0, 2, 0, 1, 0, 3, 0};
        f.buffers = {v, ix};
        f.materials = {{0, 6, "x.hull"}};
        add("xmf", x4::write_xmf(f));
    }
    {
        const std::vector<float> at = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1};
        const std::vector<std::uint32_t> ix = {0, 1, 2, 0, 1, 3, 0, 2, 3, 1, 2, 4, 1, 3, 4, 2, 3, 4};
        for (const auto& shape : {x4::write_hull_jcs({at}), x4::write_hull_jcs({at, at}), x4::write_mesh_jcs(at, ix)}) add("jcs", shape), add("jcs", x4::jcs_for(shape, 900));
    }
    {
        // part animations: one track that moves and turns, one without keys
        auto gun = x4::ani_track("part_gun", "gun_firing", 0.5f);
        gun.keys[0].resize(3), gun.keys[1].resize(1);
        add("ani", x4::write_ani({gun, x4::ani_track("part_socket", "gun_firing", 0.5f)}));
    }
    {
        // a TGA picture (as FBX and OBJ models bring them): 2 x 2, 32 bits, run-length encoded
        add("image", {0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 0, 32, 8, 0x81, 1, 2, 3, 255, 0x81, 4, 5, 6, 128});
    }
    {
        // a motion of each kind, and a scene that moves two bones and a face shape
        x4::Motion m;
        m.bones.resize(2);
        m.bones[0].name = "Bip01";
        m.bones[0].positions = {{{0, 90, 0}, 0}, {{0, 92, 5}, 0.5f}};
        m.bones[1].name = "Bip01 Head";
        m.bones[1].rotations = {{{0, 0, 0, 1}, 0}, {{0, 0.38268f, 0, 0.92388f}, 0.5f}};
        x4::set_motion_chunks(m);
        add("motion", x4::write_motion(m));
        x4::Motion f;
        f.skeletal = false;
        f.morphs.push_back({"arm.emote_blink", 0, 0, 1, 0, {{0, 0, 0}, {0.2f, 65535, 0}}});
        f.morphs.push_back({"", 0, 0, 1, 4, {{0.1f, 30000, 0}}});
        x4::set_motion_chunks(f);
        add("motion", x4::write_motion(f));
        add("lipsync", x4::write_motion(x4::lip_motion({49, 1, 1}, {{4, "", {0, 0.5f, 1}, {0, 1, 0}}, {0, "arf.arf_emote_blink", {0, 1}, {1, 0}}})));
        x4::GltfFile g;
        g.nodes.resize(2);
        g.nodes[0].name = "Bip01";
        g.nodes[1].name = "Bip01 Head";
        g.nodes[1].parent = 0;
        g.clips.push_back({"wave", {{1, x4::GltfChannel::Path::Rotation, {0, 0.5f}, {0, 0, 0, 1, 0, 0.38268f, 0, 0.92388f}},
                                    {0, x4::GltfChannel::Path::Translation, {0, 1}, {0, 0.9f, 0, 0, 0.92f, 0.1f}}}});
        add("animation", x4::write_glb(g));
        x4::GltfPrimitive p;
        p.positions = {-1, 0, 0, 1, 0, 0, 0, 1, 2}, p.indices = {0, 1, 2};
        g.meshes.push_back({"m", {p}, {}});
        g.nodes[0].mesh = g.nodes[1].mesh = 0;
        g.clips.push_back({"nod", {{1, x4::GltfChannel::Path::Translation, {0, 1}, {0, 0, 0, 1, 2, 3}}}});
        add("shipmoves", x4::write_glb(g));
    }
}

// samples of the real thing: random small files of each kind from the installed game and its extensions
void game_seeds(std::vector<Target>& t, const x4::GameFs& fs, std::mt19937_64& rng) {
    auto target = [&](const char* name) -> Target& {
        return *std::find_if(t.begin(), t.end(), [&](auto& x) { return std::string_view(x.name) == name; });
    };
    std::vector<const x4::VirtualFile*> xmf, xac, xml, diffs, textures, motions, faces, parts, shapes;
    for (auto& [path, vf] : fs.files()) {
        if (!vf.base || vf.base->size == 0) continue;
        if (path.ends_with(".xmf") && vf.base->size < 200'000) xmf.push_back(&vf);
        else if (path.ends_with(".xac") && vf.base->size < 2'000'000) xac.push_back(&vf);
        else if (path.ends_with(".ani") && vf.base->size < 100'000) parts.push_back(&vf);
        else if (path.ends_with(".jcs") && vf.base->size < 50'000) shapes.push_back(&vf);
        else if (path.ends_with(".xsm") && vf.base->size < 300'000) motions.push_back(&vf);
        else if (path.ends_with(".xpm") && vf.base->size < 300'000) faces.push_back(&vf);  // (lip sync: 72 000 of them)
        else if (path.ends_with(".xml") && vf.base->size < 60'000) xml.push_back(&vf);
        else if ((path.ends_with(".gz") || path.ends_with(".dds")) && vf.base->size < 60'000) textures.push_back(&vf);
        for (auto& p : vf.patches)
            if (path.ends_with(".xml") && p.size < 60'000) { diffs.push_back(&vf); break; }
    }
    auto sample = [&](std::vector<const x4::VirtualFile*>& v, std::size_t n, auto&& take) {
        std::shuffle(v.begin(), v.end(), rng);
        for (std::size_t i = 0; i < v.size() && i < n; ++i) take(*v[i]);
    };
    sample(shapes, 40, [&](auto& vf) { target("jcs").seeds.push_back(fs.read(*vf.base)); });
    sample(xmf, 60, [&](auto& vf) { target("xmf").seeds.push_back(fs.read(*vf.base)); });
    for (auto path : {"voice-l044/20101/normal/10301.ogg", "voice-l049/20101/comm_npc/10301.ogg"})
        if (const auto* vf = fs.find(path); vf && vf->base) target("ogg").seeds.push_back(fs.read(*vf->base));
    sample(parts, 30, [&](auto& vf) { target("ani").seeds.push_back(fs.read(*vf.base)); });
    sample(motions, 40, [&](auto& vf) {
        auto b = fs.read(*vf.base);
        try {
            if (const auto m = x4::read_motion(b); m.skeletal && b.size() < 150'000) {
                x4::GltfFile g;  // (a node for each bone it moves is enough to carry it)
                for (auto& bone : m.bones) g.nodes.emplace_back().name = bone.name;
                x4::add_clip(g, x4::clip_of(m));
                target("animation").seeds.push_back(x4::write_glb(g));
            }
        } catch (const x4::Error&) {
        }
        target("motion").seeds.push_back(std::move(b));
    });
    sample(faces, 20, [&](auto& vf) {
        target("motion").seeds.push_back(fs.read(*vf.base));
        target("lipsync").seeds.push_back(fs.read(*vf.base));
    });
    sample(xac, 20, [&](auto& vf) {
        const auto b = fs.read(*vf.base);
        target("xac").seeds.push_back(b);
        target("character").seeds.push_back(b);
        try {
            if (b.size() < 700'000) target("gltf").seeds.push_back(x4::write_glb(x4::export_character(x4::read_xac(b), {}, {})));
        } catch (const x4::Error&) {  // (an actor without meshes)
        }
    });
    sample(textures, 60, [&](auto& vf) {
        auto b = fs.read(*vf.base);
        target("gzip").seeds.push_back(b);
        target("dds").seeds.push_back(x4::is_gzip(b) ? x4::gunzip(b) : b);  // mutated behind the checksum
    });
    sample(xml, 60, [&](auto& vf) {
        auto b = fs.read(*vf.base);
        target("xml").seeds.push_back(b);
        target("script").seeds.push_back(b);
        if (b.size() < 20'000) target("diffgen").seeds.push_back(b);
    });
    sample(diffs, 60, [&](auto& vf) {
        for (auto& p : vf.patches)
            if (p.size < 60'000) target("patch").seeds.push_back(fs.read(p));
    });
    if (auto vf = fs.find("t/0001-l044.xml"); vf && vf->base) {
        // a page of the big text file is enough
        auto b = fs.read(*vf->base);
        target("texts").seeds.push_back(Bytes(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(b.size(), 40'000))));
    }
}

}  // namespace

int main(int argc, char** argv) {
    double seconds = 10;
    std::uint64_t seed = 1;
    bool synthetic = false, keep = false;
    std::string only, input_file;
    x4::GameFsOptions options;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--synthetic") synthetic = true;
        else if (a == "--keep") keep = true;
        else if (i + 2 < argc && a == "--input") only = argv[++i], input_file = argv[++i];
        else if (i + 1 < argc && a == "--seconds") seconds = std::atof(argv[++i]);
        else if (i + 1 < argc && a == "--seed") seed = std::strtoull(argv[++i], nullptr, 10);
        else if (i + 1 < argc && a == "--game") options.game = x4::utf8_path(argv[++i]);
    }
#ifdef _WIN32
    SetUnhandledExceptionFilter(on_crash);
    // abort() and the runtime's own checks end the process past that filter (0xC0000409)
    std::signal(SIGABRT, [](int) { died(SIGABRT); });
    _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned, std::uintptr_t) { died(STATUS_INVALID_PARAMETER); });
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#else
    for (int s : {SIGSEGV, SIGABRT, SIGFPE, SIGBUS, SIGILL}) std::signal(s, on_crash);
#endif
    std::mt19937_64 rng(seed);

    // the base the patch target applies mutated patches to, and the generator's other side
    const auto patch_base = x4::parse_xml(std::string_view("<wares><ware id='a' name='n'><price min='1'/></ware><ware id='b'/></wares>"), "base");

    std::vector<Target> targets;
    targets.push_back({"catalog", {}, [](const Bytes& b) { x4::Catalog::parse(as_text(b), 1'000'000); }});
    targets.push_back({"xml", {}, [](const Bytes& b) {
                           auto d = x4::parse_xml(as_text(b), "fuzz");
                           if (x4::to_string(*d).size() > 64 * b.size() + 1000) throw std::runtime_error("output blow-up");
                       }});
    // the page of a script reads a text somebody is typing: tags and names in anything (the rest goes through "xml")
    targets.push_back({"script", {}, [](const Bytes& b) {
        x4::scan_tags(as_text(b), [](const x4::ScriptTag& t) {
            for (auto& a : t.attributes) x4::script_literals(a.value);
        });
        x4::script_literals(as_text(b).substr(0, 20'000));
    }});
    // a file of station plans somebody hands to the import
    targets.push_back({"plans", {}, [](const Bytes& b) {
        const auto d = x4::parse_xml(as_text(b), "fuzz");
        for (auto p : d->document_element().children("plan")) {
            x4::known_part_of_plan(*d, p.attribute("id").value(), [](std::string_view m) { return m.size() % 5 != 0; });
            break;
        }
    }});
    targets.push_back({"patch", {}, [&](const Bytes& b) {
                           auto d = x4::parse_xml(as_text(b), "fuzz");
                           auto doc = x4::clone(*patch_base);
                           x4::apply_diff(*doc, d->document_element(), true);
                           x4::to_string(*doc);
                       }});
    targets.push_back({"diffgen", {}, [&](const Bytes& b) {
                           // generate the patch from the unmutated twin to the mutated document and re-apply it: the
                           // generator's own self-check throws x4::Error on any mismatch
                           auto d = x4::parse_xml(as_text(b), "fuzz");
                           if (!d->document_element()) return;
                           auto orig = x4::clone(*d);
                           auto root = orig->document_element();
                           if (auto c = root.first_child()) root.remove_child(c);
                           x4::make_diff(*orig, *d);
                       }});
    targets.push_back({"texts", {}, [](const Bytes& b) {
                           auto d = x4::parse_xml(as_text(b), "fuzz");
                           x4::TextDb db;
                           db.add(*d);
                           for (auto& [k, raw] : db.texts()) x4::resolve_text(db, raw, k.page);
                       }});
    targets.push_back({"log", {}, [](const Bytes& b) {
                           auto l = x4::parse_game_log(as_text(b));
                           for (auto& e : l.entries) x4::missing_model(e);
                           x4::ModTraces mod;
                           mod.dir = "a";
                           x4::log_findings(l, mod);
                           x4::log_findings(x4::parse_ui_log(as_text(b)), mod);
                       }});
    // (19: the synthetic seed's size, so mutated streams reach the decoder; real streams run inside the xmf target)
    targets.push_back({"inflate", {}, [](const Bytes& b) { x4::zlib_inflate(b, 19); }});
    targets.push_back({"gzip", {}, [](const Bytes& b) {
                           if (x4::gunzip(b).size() > 1100 * b.size()) throw std::runtime_error("output blow-up");
                       }});
    targets.push_back({"dds", {}, [](const Bytes& b) {
                           auto d = x4::dds_info(b);
                           auto img = x4::read_texture(b, 128);
                           if (img.rgba.size() > 8 * b.size()) throw std::runtime_error("output blow-up");
                           x4::write_png(x4::shrink(img, 64));
                           x4::decode_dds(b, d.mips - 1, d.depth > 1 ? 0 : d.layers - 1);
                           x4::texture_levels(b, 64);
                       }});
    targets.push_back({"xmf", {}, [](const Bytes& b) {
                           // what reads is written again byte for byte (x4kit-cli mesh --rewrite proves it on the game's files)
                           const auto f = x4::read_xmf(b);
                           if (const std::array meshes{x4::xmf_mesh(f)}; !meshes[0].indices.empty()) x4::make_solid(meshes, std::array{x4::Transform{}});
                           if (f.data_end == b.size() && f.notes.empty() && x4::write_xmf(f) != b && x4::read_xmf(x4::write_xmf(f)).buffers.size() != f.buffers.size())
                               throw std::runtime_error("written again, it reads otherwise");
                       }});
    targets.push_back({"jcs", {}, [](const Bytes& b) {
                           // (the walk through the layouts alone: Jolt itself reads trusted files only)
                           if (const int layout = x4::jcs_layout(b); layout && x4::jcs_for(x4::jcs_for(b, layout == 900 ? 800 : 900), layout).size() != b.size())
                               throw std::runtime_error("there and back it has another size");
                       }});
    targets.push_back({"ani", {}, [](const Bytes& b) {
                           const auto t = x4::read_ani(b);
                           for (auto& x : t) x4::ani_pose(x);
                           if (x4::write_ani(t) != b) throw std::runtime_error("written again, it differs");
                       }});
    // a recording from anywhere: read, made into the game's four files, and those read again
    const auto fuzz_recording = [](const Bytes& b) {
        try {
            x4::music_ending(b);
        } catch (const x4::Error&) {
        }
        auto r = x4::read_recording(b);
        if (r.samples.size() > 20000) r.samples.resize(20000);  // (longer ones only take longer)
        try {
            for (auto& f : x4::spoken_files(r)) x4::read_recording(f);
        } catch (const x4::Error&) {  // (silence)
        }
    };
    // a film's head: the boxes of an .mp4, the elements of an .mkv
    {
        const auto box = [](const std::string& name, const std::string& inner) {
            const auto n = static_cast<std::uint32_t>(inner.size() + 8);
            return std::string{char(n >> 24), char(n >> 16), char(n >> 8), char(n)} + name + inner;
        };
        const std::string zero(80, '\0');
        const auto mp4 = box("ftyp", "isom0000") + box("moov", box("trak", box("mdia", box("hdlr", zero.substr(0, 8) + "vide" + zero.substr(0, 12)) +
                                                                                  box("minf", box("stbl", box("stsd", zero.substr(0, 8) + box("avc1", zero.substr(0, 78) + box("avcC", "\1\x64\3\x1f"))))))));
        const std::string mkv("\x1A\x45\xDF\xA3\x80\x18\x53\x80\x67\xA5\x16\x54\xAE\x6B\xA0\xAE\x9E\x83\x81\x01\x86\x8FV_MPEG4/ISO/AVC\xE0\x88\xB0\x82\x05\x00\xBA\x82\x02\xD0", 47);
        const auto bytes = [](const std::string& s) { return Bytes(s.begin(), s.end()); };
        targets.push_back({"film", {bytes(mp4), bytes(mkv)}, [](const Bytes& b) { (void)x4::read_film(b); }});
    }
    {
        x4::Recording tone{8000, std::vector<float>(1600)};
        for (std::size_t i = 0; i < tone.samples.size(); ++i) tone.samples[i] = 0.4f * std::sin(static_cast<float>(i) * 0.5f);
        targets.push_back({"wav", {x4::write_wav(tone)}, fuzz_recording});
        // each page's checksum is put right first: the reader drops a changed page otherwise, and its packets stay untried
        targets.push_back({"ogg", {x4::write_ogg(tone)}, [fuzz_recording](const Bytes& b) {
                               auto whole = b;
                               for (std::size_t at = 0; at + 27 <= whole.size() && !std::memcmp(&whole[at], "OggS", 4);) {
                                   std::size_t size = 27u + whole[at + 26];
                                   if (at + size > whole.size()) break;
                                   for (std::size_t i = 27, n = size; i < n; ++i) size += whole[at + i];
                                   if (at + size > whole.size()) break;
                                   std::fill_n(whole.begin() + static_cast<std::ptrdiff_t>(at + 22), 4, std::uint8_t{0});
                                   std::uint32_t crc = 0;
                                   for (std::size_t i = 0; i < size; ++i) {
                                       crc ^= std::uint32_t{whole[at + i]} << 24;
                                       for (int k = 0; k < 8; ++k) crc = crc & 0x80000000u ? (crc << 1) ^ 0x04c11db7u : crc << 1;
                                   }
                                   for (int k = 0; k < 4; ++k) whole[at + 22 + k] = static_cast<std::uint8_t>(crc >> (8 * k));
                                   at += size;
                               }
                               fuzz_recording(whole);
                           }});
    }
    // models of X4 (core/src/scene_x4.cpp): a component's XML beside a sound mesh
    targets.push_back({"component", {}, [](const Bytes& b) {
                           static const auto folder = [] {
                               const auto at = std::filesystem::temp_directory_path() / ("x4kit-fuzz-" + std::to_string(std::random_device{}()));
                               std::filesystem::create_directories(at / "a_data");
                               x4::Mesh m;
                               m.positions = {0, 0, 0, 0, 2, 0, 3, 0, 0}, m.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1}, m.uvs = {0, 0, 0, 1, 1, 0}, m.indices = {0, 1, 2}, m.groups = {{"", 0, 3}};
                               const auto mesh = x4::hull_xmf(m, {"a.b"});
                               std::ofstream(at / "a_data/p-lod0.xmf", std::ios::binary).write(reinterpret_cast<const char*>(mesh.data()), static_cast<std::streamsize>(mesh.size()));
                               static struct Gone { std::filesystem::path at; ~Gone() { std::error_code e; std::filesystem::remove_all(at, e); } } gone{at};
                               return at;
                           }();
                           std::ofstream(folder / "a.xml", std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
                           x4::read_scene(folder / "a.xml");
                       }});
    targets.push_back({"fbx", {}, [](const Bytes& b) { x4::read_scene(b, x4::SceneFormat::Fbx); }});
    // own floors (x4/walkmap.h): any corners in any order, stretched as a model file may stretch them
    targets.push_back({"walk", {}, [](const Bytes& b) {
                           x4::WalkPiece p;
                           p.name = "floor";
                           const auto n = std::min<std::size_t>(b.size() / 8, 300);  // (more triangles only take longer)
                           p.mesh.positions.resize(n), p.mesh.indices.resize(n);
                           std::memcpy(p.mesh.positions.data(), b.data(), p.mesh.positions.size() * 4);
                           std::memcpy(p.mesh.indices.data(), b.data() + p.mesh.positions.size() * 4, p.mesh.indices.size() * 4);
                           for (auto& i : p.mesh.indices) i %= static_cast<std::uint32_t>(p.mesh.positions.size() / 3 + 2);
                           for (auto& f : p.mesh.positions) f = std::fmod(f, 60.0f);
                           x4::walk_map(std::vector{p}, {});
                       }});
    targets.push_back({"obj", {}, [](const Bytes& b) { x4::read_scene(b, x4::SceneFormat::Obj); }});
    targets.push_back({"xac", {}, [](const Bytes& b) {
                           // what reads can be written, and that reads again
                           const auto file = x4::write_xac(x4::read_xac(b));
                           if (x4::write_xac(x4::read_xac(file)) != file) throw std::runtime_error("the written actor differs");
                       }});
    // models from other programs: read, put on a small game skeleton, and out again
    const auto fuzz_skeleton = [] {
        x4::XacActor a;
        for (auto name : {"Bip01", "Bip01 Pelvis", "Bip01 Spine", "Bip01 Head"}) {
            x4::XacNode n;
            n.name = name;
            n.parent = static_cast<std::int32_t>(a.nodes.size()) - 1;
            n.position = {0, 40, 0};
            a.nodes.push_back(n);
        }
        return a;
    }();
    targets.push_back({"gltf", {}, [&](const Bytes& b) {
                           const auto g = x4::read_gltf(b);
                           x4::write_xac(x4::import_character(g, fuzz_skeleton, {.id = "fuzz", .rigid_bone = "Bip01 Head", .shapes = {{"arm.emote_blink"}, {"arm.phon_aa", 0, 1, 4}}}).actor);
                       }});
    targets.push_back({"character", {}, [](const Bytes& b) { x4::write_glb(x4::export_character(x4::read_xac(b), {}, {})); }});
    // a lip sync file's curves made into a file again (x4/voice.h), as the face recorder writes them
    targets.push_back({"lipsync", {}, [](const Bytes& b) { x4::write_motion(x4::lip_motion({49, 1, 1}, x4::lip_curves(x4::read_motion(b)))); }});
    targets.push_back({"motion", {}, [&](const Bytes& b) {
                           const auto m = x4::read_motion(b);
                           const auto file = x4::write_motion(m);
                           if (x4::write_motion(x4::read_motion(file)) != file) throw std::runtime_error("the written motion differs");
                           auto c = x4::clip_of(m);
                           if (m.skeletal) x4::write_motion(x4::skeletal_motion(c, fuzz_skeleton));
                           x4::trim_clip(c, 0, c.duration, 1);
                           x4::reduce_clip(c);
                       }});
    targets.push_back({"animation", {}, [&](const Bytes& b) {
                           const auto g = x4::read_gltf(b, true);
                           if (g.clips.empty()) return;
                           auto r = x4::import_clip(g, fuzz_skeleton, {});
                           x4::loop_clip(r.clip, 0.2f);
                           x4::reduce_clip(r.clip);
                           if (!r.clip.bones.empty()) x4::write_motion(x4::skeletal_motion(r.clip, fuzz_skeleton));
                       }});
    // a ship of any model whose animations all move something (x4/ship.h, OwnClip)
    targets.push_back({"shipmoves", {}, [](const Bytes& b) {
                           const auto g = x4::read_gltf(b, true);
                           x4::ShipTemplate like;
                           like.cls = "ship_s", like.size = "s";
                           like.hull.positions = {-1, -1, -1, 1, 1, 1, 1, -1, 1}, like.hull.indices = {0, 1, 2};
                           like.bounds = x4::bounds(like.hull);
                           x4::ShipImportOptions o;
                           const x4::MoveWhen when[] = {x4::MoveWhen::Landing, x4::MoveWhen::Always, x4::MoveWhen::Travel};
                           for (std::size_t i = 0; i < g.clips.size(); ++i) o.clips[g.clips[i].name] = {when[i % 3], i % 2 == 1};
                           for (std::size_t i = 0; i < g.nodes.size() && i < 8; ++i) o.poses[g.nodes[i].name] = {when[i % 3], {10, 20, 90}, {1, 0, 0}, 1};
                           for (auto& p : x4::fit_ship(g, like, o).own) x4::read_ani(x4::write_ani(p.tracks));
                       }});
    targets.push_back({"image", {}, [](const Bytes& b) { x4::decode_image(b); }});

    // a mod's own menu: what reads gives a script that parses, whatever its texts hold
    const std::string menu_seed = R"({"id":"m","title":"Shop","picture":"p","width":600,"bar":true,"rows":[{"id":"r1","type":"heading","text":"{1001,2}"},)"
        R"({"id":"r2","type":"button","text":"\u0007Buy","action":"effects","cost":500,"once":true,"effects":[{"type":"item","target":"w","amount":2},{"type":"message","text":"{1,2}"}]},)"
        R"({"id":"r3","type":"value","text":"x","value":"relation","faction":"argon"},{"id":"r4","type":"space","size":9}]})";
    targets.push_back({"menu", {Bytes(menu_seed.begin(), menu_seed.end())}, [](const Bytes& b) {
                           const auto m = x4::read_ui_menu({reinterpret_cast<const char*>(b.data()), b.size()});
                           if (x4::write_ui_menu(x4::read_ui_menu(x4::write_ui_menu(m))) != x4::write_ui_menu(m)) throw std::runtime_error("the written menu differs");
                           x4::menus_lua("fuzz", {m});
                           if (const auto s = x4::menus_script("fuzz", {m}); !s.empty()) x4::parse_xml(std::string_view(s), "menu");
                       }});

    const std::string panel_seed = R"({"id":"p","title":"T","flight":true,"menus":true,"side":"right","items":[{"id":"i1","type":"box","x":1,"y":2.5,"w":30,"h":4,"colour":"#102030","opacity":80,"angle":30},)"
        R"({"id":"i2","type":"text","text":"\u0007Hull {1,2}","value":"hull","size":18,"align":"centre"},{"id":"i3","type":"bar","value":"shield","back":"#000000"},{"id":"i4","type":"picture","picture":"p"}]})";
    targets.push_back({"panel", {Bytes(panel_seed.begin(), panel_seed.end())}, [](const Bytes& b) {
                           const auto p = x4::read_ui_panel({reinterpret_cast<const char*>(b.data()), b.size()});
                           if (x4::write_ui_panel(x4::read_ui_panel(x4::write_ui_panel(p))) != x4::write_ui_panel(p)) throw std::runtime_error("the written panel differs");
                           x4::panels_lua("fuzz", {p});
                       }});
    const std::string hud_seed = R"({"parts":[{"id":"radar","x":10,"y":-20,"scale":0.7},{"id":"ticker","x":5}],"made_from":"a"})";
    targets.push_back({"hud", {Bytes(hud_seed.begin(), hud_seed.end())}, [](const Bytes& b) { x4::hud_lua(x4::read_ui_hud({reinterpret_cast<const char*>(b.data()), b.size()}).parts); }});

    // the kept values of a game version (versions/<n>.txt)
    const std::string snapshot_seed = "x4kit snapshot 1\t900\nk\tware\ne\tcells\tEnergy Cells\nv\tprice\t16\nv\towners\ta\\nb\ne\tice\tIce\n";
    targets.push_back({"snapshot", {Bytes(snapshot_seed.begin(), snapshot_seed.end())}, [](const Bytes& b) {
                           const auto s = x4::read_snapshot({reinterpret_cast<const char*>(b.data()), b.size()});
                           if (x4::write_snapshot(x4::read_snapshot(x4::write_snapshot(s))) != x4::write_snapshot(s)) throw std::runtime_error("the written snapshot differs");
                           x4::compare_versions(s, s, {});
                       }});

    if (!only.empty()) {
        std::ifstream f(x4::utf8_path(input_file), std::ios::binary);
        const Bytes b((std::istreambuf_iterator<char>(f)), {});
        for (auto& t : targets)
            if (only == t.name) try {
                    t.run(b);
                    std::cout << only << ": read\n";
                } catch (const x4::Error& e) {
                    std::cout << only << ": rejected: " << e.what() << "\n";
                }
        return 0;
    }
    synthetic_seeds(targets);
    {
        const float places[] = {0, 0, 0, 0, 0, 9, 9, 0, 9, 9, 3, 0, 9, 1, 20, 2, 0, 5};
        const std::uint32_t corners[] = {0, 1, 2, 0, 2, 3, 3, 2, 4, 5, 1, 0, 2, 4, 5, 0, 1, 5};
        Bytes b(sizeof places + sizeof corners);
        std::memcpy(b.data(), places, sizeof places), std::memcpy(b.data() + sizeof places, corners, sizeof corners);
        for (auto& t : targets)
            if (std::string_view(t.name) == "walk") t.seeds.push_back(b);
    }
    if (!synthetic) {
        try {
            auto fs = x4::GameFs::open(options);
            game_seeds(targets, *fs, rng);
        } catch (const x4::Error& e) {
            std::cerr << "no game seeds (" << e.what() << "); synthetic only\n";
        }
    }

    const std::size_t memory_before = peak_memory();
    auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    bool failed = false;
    std::size_t total = 0;
    while (!failed && std::chrono::steady_clock::now() < deadline) {
        for (auto& t : targets) {
            if (t.seeds.empty()) continue;
            Bytes input = mutate(t.seeds[rng() % t.seeds.size()], rng);
            g_current = &input;
            g_target = t.name;
            if (keep) {
                std::ofstream f("x4kit-fuzz-last.bin", std::ios::binary);
                f.write(reinterpret_cast<const char*>(input.data()), static_cast<std::streamsize>(input.size()));
                std::ofstream("x4kit-fuzz-last.txt") << t.name << "\n";
            }
            auto start = std::chrono::steady_clock::now();
            ++t.runs;
            ++total;
            try {
                t.run(input);
            } catch (const x4::Error&) {
                ++t.errors;  // the documented answer to bad input
            } catch (const std::exception& e) {
                std::ofstream("x4kit-fuzz-crash.bin", std::ios::binary)
                    .write(reinterpret_cast<const char*>(input.data()), static_cast<std::streamsize>(input.size()));
                std::cerr << "FAILED " << t.name << ": " << typeid(e).name() << ": " << e.what()
                          << " (input saved to x4kit-fuzz-crash.bin)\n";
                failed = true;
                break;
            }
            auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (ms > 1000) {
                ++t.slow;
                std::ofstream("x4kit-fuzz-slow.bin", std::ios::binary)
                    .write(reinterpret_cast<const char*>(input.data()), static_cast<std::streamsize>(input.size()));
                std::cerr << "SLOW " << t.name << ": " << ms << " ms for " << input.size()
                          << " bytes (input saved to x4kit-fuzz-slow.bin)\n";
            }
        }
    }
    g_current = nullptr;
    std::size_t slow = 0;
    for (auto& t : targets) {
        std::cout << t.name << ": " << t.runs << " runs, " << t.errors << " rejected, " << t.slow << " slow, "
                  << t.seeds.size() << " seeds\n";
        slow += t.slow;
    }
    const std::size_t mb = (peak_memory() - std::min(peak_memory(), memory_before)) / (1024 * 1024);
    std::cout << total << " runs, seed " << seed << ", peak memory +" << mb << " MB\n";
    if (mb > 1500) {
        std::cerr << "FAILED: a parser allocated far more than its input\n";
        failed = true;
    }
    if (failed || slow) return 1;
    std::cout << "all good\n";
    return 0;
}
