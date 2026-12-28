// textures and icons on synthetic data: gzip, DDS formats and layouts, shrinking, PNG, icons.xml rules
#include <cmath>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "x4/error.h"
#include "x4/icons.h"
#include "x4/inflate.h"
#include "x4/texture.h"
#include "x4/xml.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

struct Dds {
    std::uint32_t w = 4, h = 4, mips = 1, depth = 0, caps2 = 0;
    std::uint32_t flags = 4, bits = 0, r = 0, g = 0, b = 0, a = 0;
    const char* cc = "";
    std::uint32_t dxgi = 0, dimension = 3, misc = 0, array = 1;  // with cc "DX10"
};

Bytes dds(const Dds& d, const Bytes& pixels) {
    const bool dx10 = std::string(d.cc) == "DX10";
    Bytes b(dx10 ? 148 : 128);
    std::memcpy(b.data(), "DDS ", 4);
    put(b, 4, 124);
    put(b, 12, d.h);
    put(b, 16, d.w);
    put(b, 24, d.depth);
    put(b, 28, d.mips);
    put(b, 76, 32);
    put(b, 80, d.flags);
    std::memcpy(b.data() + 84, d.cc, std::strlen(d.cc));
    put(b, 88, d.bits);
    put(b, 92, d.r);
    put(b, 96, d.g);
    put(b, 100, d.b);
    put(b, 104, d.a);
    put(b, 112, d.caps2);
    if (dx10) {
        put(b, 128, d.dxgi);
        put(b, 132, d.dimension);
        put(b, 136, d.misc);
        put(b, 140, d.array);
    }
    b.insert(b.end(), pixels.begin(), pixels.end());
    return b;
}

const Dds kBgra{.flags = 0x41, .bits = 32, .r = 0xff0000, .g = 0xff00, .b = 0xff, .a = 0xff000000};

Dds bgra(std::uint32_t w, std::uint32_t h, std::uint32_t mips = 1) {
    Dds d = kBgra;
    d.w = w, d.h = h, d.mips = mips;
    return d;
}

Bytes gz(const Bytes& data, std::uint8_t flags = 0, const Bytes& extra = {}) {
    Bytes z = x4::zlib_store(data);  // its body is raw deflate data: drop the zlib header and checksum
    Bytes b = {0x1f, 0x8b, 8, flags, 0, 0, 0, 0, 0, 0};
    b.insert(b.end(), extra.begin(), extra.end());
    b.insert(b.end(), z.begin() + 2, z.end() - 4);
    std::uint32_t crc = 0xffffffff;
    for (auto v : data) {
        crc ^= v;
        for (int i = 0; i < 8; ++i) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
    }
    b.resize(b.size() + 8);
    put(b, b.size() - 8, ~crc);
    put(b, b.size() - 4, static_cast<std::uint32_t>(data.size()));
    return b;
}

std::string px(const x4::Image& i, std::uint32_t x, std::uint32_t y) {
    auto* p = &i.rgba[(std::size_t{y} * i.width + x) * 4];
    return std::to_string(p[0]) + "," + std::to_string(p[1]) + "," + std::to_string(p[2]) + "," + std::to_string(p[3]);
}

template <class F>
bool throws(F&& f) {
    try {
        f();
    } catch (const x4::Error&) {
        return true;
    }
    return false;
}

}  // namespace

TEST(texture_gunzip) {
    const Bytes data = {'h', 'e', 'l', 'l', 'o'};
    CHECK(x4::gunzip(gz(data)) == data);
    CHECK(x4::gunzip(gz(data, 8, {'a', '.', 'd', 0})) == data);                                // file name
    CHECK(x4::gunzip(gz(data, 4 | 8 | 16 | 2, {2, 0, 9, 9, 'n', 0, 'c', 0, 1, 2})) == data);  // every optional field
    const Bytes whole = gz(data);
    for (std::size_t n = 0; n < whole.size(); ++n)
        CHECK(throws([&] { x4::gunzip(std::span(whole).first(n)); }));
    Bytes bad = whole;
    bad[bad.size() - 8] ^= 1;
    CHECK(throws([&] { x4::gunzip(bad); }));  // checksum
    CHECK(throws([&] { x4::gunzip(gz(data, 8, {'a', 'b'})); }));  // a name that eats the data
    CHECK(throws([&] { x4::gunzip(gz(data, 4, {255, 255})); }));
}

TEST(texture_uncompressed) {
    auto i = x4::decode_dds(dds(bgra(2, 1), {1, 2, 3, 4, 5, 6, 7, 8}));
    CHECK(i.width == 2 && i.height == 1);
    CHECK_EQ(px(i, 0, 0), std::string("3,2,1,4"));
    CHECK_EQ(px(i, 1, 0), std::string("7,6,5,8"));
    // no alpha flag: opaque, whatever the mask says
    Dds x = bgra(1, 1);
    x.flags = 0x40;
    CHECK_EQ(px(x4::decode_dds(dds(x, {1, 2, 3, 4})), 0, 0), std::string("3,2,1,255"));
    Dds rgb{.w = 1, .h = 1, .flags = 0x40, .bits = 24, .r = 0xff0000, .g = 0xff00, .b = 0xff};
    CHECK_EQ(px(x4::decode_dds(dds(rgb, {1, 2, 3})), 0, 0), std::string("3,2,1,255"));
    Dds a8{.w = 1, .h = 1, .flags = 2, .bits = 8, .a = 0xff};
    CHECK_EQ(px(x4::decode_dds(dds(a8, {77})), 0, 0), std::string("255,255,255,77"));
    Dds l8{.w = 1, .h = 1, .flags = 0x20000, .bits = 8, .r = 0xff};
    CHECK_EQ(px(x4::decode_dds(dds(l8, {77})), 0, 0), std::string("77,77,77,255"));
    Dds r565{.w = 1, .h = 1, .flags = 0x40, .bits = 16, .r = 0xf800, .g = 0x7e0, .b = 0x1f};
    CHECK_EQ(px(x4::decode_dds(dds(r565, {0x00, 0xf8})), 0, 0), std::string("255,0,0,255"));
    // half floats: 1.0, 0.0, 2.0 (clamped), alpha 0.5 (alpha stays linear)
    Dds f16{.w = 1, .h = 1};
    Bytes b = dds(f16, {0, 0x3c, 0, 0, 0, 0x40, 0, 0x38});
    put(b, 84, 113);
    CHECK_EQ(px(x4::decode_dds(b), 0, 0), std::string("255,0,255,128"));
}

TEST(texture_blocks) {
    // BC1: colour 0 red (565), colour 1 black, every index 0
    const Bytes red = {0x00, 0xf8, 0, 0, 0, 0, 0, 0};
    CHECK_EQ(px(x4::decode_dds(dds({.cc = "DXT1"}, red)), 3, 3), std::string("255,0,0,255"));
    // colour 0 <= colour 1 and index 3: transparent
    CHECK_EQ(px(x4::decode_dds(dds({.cc = "DXT1"}, {0, 0, 0, 0xf8, 255, 255, 255, 255})), 0, 0), std::string("0,0,0,0"));
    Bytes bc3 = {128, 0, 0, 0, 0, 0, 0, 0};
    bc3.insert(bc3.end(), red.begin(), red.end());
    CHECK_EQ(px(x4::decode_dds(dds({.cc = "DXT5"}, bc3)), 0, 0), std::string("255,0,0,128"));
    Bytes bc2 = {0x0f, 0, 0, 0, 0, 0, 0, 0};
    bc2.insert(bc2.end(), red.begin(), red.end());
    auto i2 = x4::decode_dds(dds({.cc = "DXT3"}, bc2));
    CHECK_EQ(px(i2, 0, 0), std::string("255,0,0,255"));
    CHECK_EQ(px(i2, 1, 0), std::string("255,0,0,0"));
    CHECK_EQ(px(x4::decode_dds(dds({.cc = "ATI1"}, {200, 0, 0, 0, 0, 0, 0, 0})), 0, 0), std::string("200,200,200,255"));
    // BC5 at rest (128, 128) points straight up
    CHECK_EQ(px(x4::decode_dds(dds({.cc = "DX10", .dxgi = 83}, {128, 0, 0, 0, 0, 0, 0, 0, 128, 0, 0, 0, 0, 0, 0, 0})), 0, 0),
             std::string("128,128,255,255"));
    // BC7 mode 5, everything zero: black, alpha 0
    Bytes bc7(16);
    bc7[0] = 1 << 5;
    CHECK_EQ(px(x4::decode_dds(dds({.cc = "DX10", .dxgi = 98}, bc7)), 0, 0), std::string("0,0,0,0"));
    // a picture that is no multiple of 4: the block's rest is cut off
    auto odd = x4::decode_dds(dds({.w = 5, .h = 2, .cc = "DXT1"}, [&] {
        Bytes two = red;
        two.insert(two.end(), {0xe0, 0x07, 0, 0, 0, 0, 0, 0});
        return two;
    }()));
    CHECK(odd.width == 5 && odd.height == 2 && odd.rgba.size() == 40);
    CHECK_EQ(px(odd, 3, 1), std::string("255,0,0,255"));
    CHECK_EQ(px(odd, 4, 1), std::string("0,255,0,255"));
}

TEST(texture_mips_layers) {
    // 2x2 + 1x1 per layer, the first byte tells which picture it is
    auto chain = [](std::uint8_t tag) {
        Bytes b(20);
        b[0] = tag, b[16] = static_cast<std::uint8_t>(tag + 1);
        return b;
    };
    Dds cube = bgra(2, 2, 2);
    cube.caps2 = 0xfe00;
    Bytes six;
    for (int f = 0; f < 6; ++f) {
        auto c = chain(static_cast<std::uint8_t>(f * 10));
        six.insert(six.end(), c.begin(), c.end());
    }
    auto b = dds(cube, six);
    CHECK_EQ(x4::dds_info(b).layers, 6u);
    CHECK_EQ(int(x4::decode_dds(b, 0, 3).rgba[2]), 30);
    CHECK_EQ(int(x4::decode_dds(b, 1, 5).rgba[2]), 51);
    CHECK(throws([&] { x4::decode_dds(b, 2, 0); }));
    CHECK(throws([&] { x4::decode_dds(b, 0, 6); }));
    // a volume 2x2x2 with 2 levels: two slices of level 0, one of level 1
    Dds vol = bgra(2, 2, 2);
    vol.caps2 = 0x200000, vol.depth = 2;
    Bytes v(16 + 16 + 4);
    v[0] = 1, v[16] = 2, v[32] = 3;
    auto vb = dds(vol, v);
    CHECK_EQ(int(x4::decode_dds(vb, 0, 1).rgba[2]), 2);
    CHECK_EQ(int(x4::decode_dds(vb, 1, 0).rgba[2]), 3);
    CHECK(throws([&] { x4::decode_dds(vb, 1, 1); }));
    // the mip read_texture takes: the smallest that is large enough
    auto two = gz(dds(bgra(2, 2, 2), chain(0)));
    CHECK_EQ(x4::read_texture(two, 1).width, 1u);
    CHECK_EQ(x4::read_texture(two, 2).width, 2u);
    CHECK_EQ(x4::read_texture(two, 9).width, 2u);
    CHECK_EQ(x4::read_texture(two).width, 2u);
}

TEST(texture_hostile) {
    const Bytes ok = dds(bgra(4, 4), Bytes(64));
    for (std::size_t n = 0; n < ok.size(); ++n) CHECK(throws([&] { x4::decode_dds(std::span(ok).first(n)); }));
    // sizes the data cannot hold are refused before anything is allocated
    CHECK(throws([] { x4::decode_dds(dds(bgra(16384, 16384), {})); }));
    CHECK(throws([] { x4::decode_dds(dds(bgra(0, 4), Bytes(64))); }));
    CHECK(throws([] { x4::decode_dds(dds(bgra(0xffffffff, 0xffffffff), Bytes(64))); }));
    CHECK(throws([] { x4::decode_dds(dds(bgra(4, 4, 0xffffffff), Bytes(64))); }));
    CHECK(throws([] { x4::decode_dds(dds({.cc = "DX10", .dxgi = 98, .array = 0xffffffff}, Bytes(64))); }));
    CHECK(throws([] { x4::decode_dds(dds({.cc = "DX10", .dxgi = 98, .array = 2}, Bytes(16)), 0, 1); }));
    CHECK(throws([] { x4::decode_dds(dds({.cc = "WHAT"}, Bytes(64))); }));
    CHECK(x4::dds_info(dds({.cc = "WHAT"}, {})).format == x4::PixelFormat::Unknown);
}

TEST(texture_shrink) {
    x4::Image i{4, 2, {}};
    for (int k = 0; k < 8; ++k) {
        const bool left = k % 4 < 2;
        const Bytes p = left ? Bytes{200, 100, 0, 255} : Bytes{0, 0, 255, static_cast<std::uint8_t>(k % 4 == 2 ? 0 : 255)};
        i.rgba.insert(i.rgba.end(), p.begin(), p.end());
    }
    auto s = x4::shrink(i, 2);
    CHECK(s.width == 2 && s.height == 1);
    CHECK_EQ(px(s, 0, 0), std::string("200,100,0,255"));
    CHECK_EQ(px(s, 1, 0), std::string("0,0,255,128"));  // the transparent half dims alpha, not the colour
    CHECK_EQ(x4::shrink(i, 9).width, 4u);  // never enlarged
    CHECK_EQ(x4::shrink(i, 0).width, 4u);
    // an odd factor keeps an even picture even, and a flat side at least one pixel
    x4::Image flat{7, 1, Bytes(28, 90)};
    auto f = x4::shrink(flat, 3);
    CHECK(f.width == 3 && f.height == 1);
    for (auto v : f.rgba) CHECK_EQ(int(v), 90);
}

TEST(texture_png) {
    x4::Image i{3, 2, {}};
    for (int k = 0; k < 24; ++k) i.rgba.push_back(static_cast<std::uint8_t>(k * 10));
    auto p = x4::write_png(i);
    auto be = [&](std::size_t at) { return p[at] << 24 | p[at + 1] << 16 | p[at + 2] << 8 | p[at + 3]; };
    CHECK(std::memcmp(p.data(), "\x89PNG\r\n\x1a\n", 8) == 0);
    CHECK_EQ(be(16), 3);
    CHECK_EQ(be(20), 2);
    CHECK_EQ(be(p.size() - 4), static_cast<int>(0xae426082));  // IEND's well-known checksum
    const std::size_t n = static_cast<std::size_t>(be(33));
    CHECK(std::memcmp(p.data() + 37, "IDAT", 4) == 0);
    auto raw = x4::zlib_inflate(std::span(p).subspan(41, n), 26);
    CHECK(raw[0] == 0 && raw[13] == 2);
    for (int k = 0; k < 12; ++k) {
        CHECK_EQ(int(raw[1 + k]), k * 10);
        CHECK_EQ(int(static_cast<std::uint8_t>(raw[14 + k] + raw[1 + k])), (k + 12) * 10 % 256);  // filter Up
    }
    CHECK(throws([] { x4::write_png({2, 2, Bytes(3)}); }));
    CHECK(throws([] { x4::write_png({}); }));
}

TEST(icon_rules) {
    auto doc = x4::parse_xml(std::string_view(R"~(<icons>
      <icon name="ware_a" texture="assets\ui\Ware_A.tga" width="128" height="64"/>
      <icon name="ware_a" texture="assets\ui\second.tga"/>
      <icon name="gone" texture="assets\ui\gone.tga"/>
      <icon name="png" texture="extensions\dlc\ui\p.png"/>
      <icon name="states" active="states_on" inactive="ware_a" selected="ware_a"/>
      <icon name="states_on" texture="assets\ui\on.tga"/>
      <icon name="loop1" active="loop2"/> <icon name="loop2" active="loop1"/>
      <icon name="*" texture="assets\ui\paint\*.tga"/>
      <icon name="ship_*" texture="assets\ui\ships\*.tga"/>
      <icon name="ship_*" texture="extensions\dlc\ui\ships\*.tga"/>
      <icon name="ship_exact" texture="assets\ui\on.tga"/>
      <icon name="logo_*" texture="logos\*.*"/>
      <icon name="screen_*_x" texture="assets\ui\s_*_diff.tga"/>
    </icons>)~"), "icons");
    const std::set<std::string> files = {"assets/ui/ware_a.gz", "assets/ui/second.gz", "extensions/dlc/ui/p.dds", "assets/ui/on.gz",
                                         "assets/ui/paint/pm1.gz", "assets/ui/ships/s1.gz", "extensions/dlc/ui/ships/s2.gz",
                                         "assets/ui/ships/exact.gz", "logos/mine.png", "assets/ui/s_7_diff.gz",
                                         "assets/ui/paint/ship_s1.gz", "secret.gz"};
    auto x = x4::IconIndex::build(*doc, [&](const std::string& p) { return files.contains(p); });
    auto file = [&](const char* n) { return x.find(n).file; };
    CHECK_EQ(file("ware_a"), std::string("assets/ui/ware_a.gz"));
    CHECK_EQ(file("WARE_A"), std::string("assets/ui/ware_a.gz"));
    CHECK_EQ(x.find("ware_a").entry->width, 128u);
    CHECK_EQ(file("png"), std::string("extensions/dlc/ui/p.dds"));
    CHECK(x.find("gone").entry && x.find("gone").file.empty());
    CHECK_EQ(x.find("gone").wanted, std::string("assets/ui/gone"));
    CHECK_EQ(file("states"), std::string("assets/ui/on.gz"));
    CHECK(file("loop1").empty());
    CHECK_EQ(file("ship_s1"), std::string("assets/ui/paint/ship_s1.gz"));  // the first in the file, "*", keeps the name
    CHECK_EQ(file("ship_s2"), std::string("extensions/dlc/ui/ships/s2.gz"));
    CHECK_EQ(file("ship_exact"), std::string("assets/ui/ships/exact.gz"));  // a pattern before it had the name already
    CHECK_EQ(file("pm1"), std::string("assets/ui/paint/pm1.gz"));
    CHECK_EQ(file("screen_7_x"), std::string("assets/ui/s_7_diff.gz"));
    CHECK(!x.find("nothing").entry);
    CHECK(!x.find("").entry);
    CHECK(!x.find("ship_").entry);
    CHECK(!x.find("../../../secret").entry);
    CHECK(!x.find("logo_mine").entry);  // the player's own PNG: not a texture we read
    CHECK_EQ(x.texture_file("Assets\\UI\\on"), std::string("assets/ui/on.gz"));
    CHECK_EQ(x.texture_file("logos/mine.png"), std::string("logos/mine.png"));
    CHECK(x.texture_file("").empty());
    CHECK_EQ(x4::icon_fallback("ship_arg_s_x_macro"), std::string("ship_notfound"));
    CHECK_EQ(x4::icon_fallback("ship_s_fighter_01"), std::string("solid"));
    CHECK_EQ(x4::icon_fallback("ware_new"), std::string("ware_default"));
}
