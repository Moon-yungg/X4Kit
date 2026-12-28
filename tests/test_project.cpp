#include <fstream>

#include "check.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/md5.h"
#include "x4/project.h"
#include "x4/xml.h"

namespace {

std::span<const std::uint8_t> bytes(std::string_view s) {
    return {reinterpret_cast<const std::uint8_t*>(s.data()), s.size()};
}

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        path = std::filesystem::temp_directory_path() / ("x4kit-test-" + std::to_string(std::rand()) + "-" +
                                                         std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void put(const std::filesystem::path& p, std::string_view text) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

}  // namespace

TEST(md5_rfc1321_vectors) {
    CHECK_EQ(x4::md5_hex(bytes("")), std::string("d41d8cd98f00b204e9800998ecf8427e"));
    CHECK_EQ(x4::md5_hex(bytes("abc")), std::string("900150983cd24fb0d6963f7d28e17f72"));
    CHECK_EQ(x4::md5_hex(bytes("12345678901234567890123456789012345678901234567890123456789012345678901234567890")),
             std::string("57edf4a22be3c955ac49da2e2107b67a"));
    std::string block55(55, 'a'), block56(56, 'a'), block64(64, 'a');  // padding edges
    CHECK_EQ(x4::md5_hex(bytes(block55)), std::string("ef1772b6dff9a122358552954ad0df65"));
    CHECK_EQ(x4::md5_hex(bytes(block56)), std::string("3b0c8ac703f828b04c6c197006d17218"));
    CHECK_EQ(x4::md5_hex(bytes(block64)), std::string("014842d480b571495a4a0363793f7367"));
}

TEST(catalog_write_reads_back) {
    TempDir t;
    put(t.path / "a.xml", "<a/>");
    put(t.path / "b dir" / "b.txt", "hello");
    put(t.path / "empty", "");
    x4::write_catalog(t.path / "ext_01.cat", {{"libraries/a.xml", t.path / "a.xml"},
                                              {"assets/b dir/b.txt", t.path / "b dir" / "b.txt"},
                                              {"empty", t.path / "empty"}});
    auto c = x4::Catalog::open(t.path / "ext_01.cat");
    CHECK_EQ(c.entries().size(), std::size_t(3));
    auto e = c.find("assets/b dir/b.txt");
    CHECK(e != nullptr);
    if (e) {
        auto body = c.read(*e);
        CHECK_EQ(std::string(body.begin(), body.end()), std::string("hello"));
        std::ifstream cat(t.path / "ext_01.cat", std::ios::binary);  // (the entry does not keep the md5: read what was written)
        const std::string text((std::istreambuf_iterator<char>(cat)), {});
        CHECK(text.find(" " + x4::md5_hex(bytes("hello")) + "\n") != std::string::npos);
        CHECK(e->mtime > 1'600'000'000);
    }
    CHECK_THROWS(x4::write_catalog(t.path / "bad.cat", {{"line\nbreak", t.path / "a.xml"}}));
    CHECK(!std::filesystem::exists(t.path / "bad.cat"));
}

TEST(project_new_scan_and_pack) {
    TempDir t;
    auto proj = t.path / "proj";
    x4::NewProject np;
    np.id = "my_mod";
    np.game_version = "800";
    np.optional_dependencies = {"ego_dlc_boron"};
    x4::create_project(proj, np);
    CHECK_THROWS(x4::create_project(proj, np));  // never overwrites
    auto ext = x4::parse_extension(proj);
    CHECK_EQ(ext.id, std::string("my_mod"));
    CHECK_EQ(ext.dependencies.size(), std::size_t(2));

    put(proj / "libraries" / "wares.xml", "<diff><add sel=\"/wares\"><ware id=\"x\"/></add></diff>");
    put(proj / "subst" / "assets" / "fx" / "logo.dds", "DDS");
    put(proj / "ui.xml", "<addon/>");
    put(proj / "ui" / "my.lua", "-- lua");
    put(proj / ".git" / "HEAD", "ref");
    auto files = x4::scan_project(proj);
    CHECK_EQ(files.ext.size(), std::size_t(1));
    CHECK_EQ(files.subst.size(), std::size_t(1));
    CHECK_EQ(files.subst.empty() ? std::string() : files.subst[0].path, std::string("assets/fx/logo.dds"));
    CHECK_EQ(files.loose.size(), std::size_t(2));

    auto out = t.path / "out";
    auto r = x4::pack_project(proj, out);
    CHECK(r.folder.filename() == "my_mod");  // by the id, not the project's folder: extensions/<id>/ paths need it
    CHECK(std::filesystem::exists(r.folder / "ext_01.cat"));
    CHECK(std::filesystem::exists(r.folder / "subst_01.cat"));
    CHECK(std::filesystem::exists(r.folder / "ui" / "my.lua"));
    CHECK(std::filesystem::exists(r.folder / "content.xml"));
    auto cat = x4::Catalog::open(r.folder / "ext_01.cat");
    CHECK(cat.find("libraries/wares.xml") != nullptr);
    x4::pack_project(proj, out);  // a second pack replaces its own earlier build

    std::filesystem::create_directories(out / "other" );
    put(t.path / "p2" / "content.xml", "<content id=\"other\"/>");
    CHECK_THROWS(x4::pack_project(t.path / "p2", out));  // a folder pack did not make is never replaced

    put(proj / "libraries" / "broken.xml", "<diff><add>");
    CHECK_THROWS(x4::pack_project(proj, out));  // broken XML is refused
}

// the game has no fallback language: the build brings the mod's texts for all of them
TEST(pack_brings_the_texts_in_every_language) {
    TempDir t;
    const auto proj = t.path / "proj";
    put(proj / "content.xml", "<content id=\"m\"/>");
    put(proj / "t" / "0001-l044.xml", "<diff><replace sel=\"/language/page[@id='20201']/t[@id='701']/text()\">Cells</replace><add sel=\"/language\">"
                                      "<page id=\"900001\"><t id=\"1\">One</t><t id=\"2\">Two</t></page><page id=\"900002\"><t id=\"1\">Other</t></page></add></diff>");
    const std::string german = "<diff><add sel=\"/language\"><page id=\"900001\"><t id=\"1\">Eins</t></page></add></diff>";
    put(proj / "t" / "0001-l049.xml", german);
    auto packed = [&] {
        const auto r = x4::pack_project(proj, t.path / "out");
        CHECK(!std::filesystem::exists(r.folder / ".x4kit-texts"));
        x4::unpack_extension(r.folder, t.path / "back");
        auto read = [&](const char* name) {
            const auto doc = x4::load_xml_file(t.path / "back" / "t" / name);
            std::string s;
            for (auto op : doc->document_element().children())
                for (auto page : op.children("page"))
                    for (auto text : page.children("t")) s += std::string(page.attribute("id").value()) + "," + text.attribute("id").value() + "=" + text.text().get() + " ";
            return s;
        };
        auto out = std::pair{read("0001.xml"), read("0001-l049.xml")};
        CHECK(!x4::load_xml_file(t.path / "back" / "t" / "0001.xml")->document_element().child("replace"));
        std::filesystem::remove_all(t.path / "back");
        return out;
    };
    auto [all, de] = packed();
    CHECK_EQ(all, std::string("900001,1=One 900001,2=Two 900002,1=Other "));
    CHECK_EQ(de, std::string("900001,1=Eins 900001,2=Two 900002,1=Other "));
    std::ifstream in(proj / "t" / "0001-l049.xml", std::ios::binary);
    CHECK_EQ(std::string(std::istreambuf_iterator<char>(in), {}), german);  // the project stays as it is
    CHECK(!std::filesystem::exists(proj / "t" / "0001.xml"));
    put(proj / "t" / "0001.xml", "<diff><add sel=\"/language\"><page id=\"900001\"><t id=\"1\">Mine</t></page></add></diff>");
    const auto [mine, filled] = packed();
    CHECK_EQ(mine, std::string("900001,1=Mine "));  // the author's own wins
    CHECK_EQ(filled, std::string("900001,1=Eins "));
    // what only stands in the file for all is put into the one that hides it
    put(proj / "t" / "0001.xml", "<language><page id=\"900001\"><t id=\"1\">Mine</t></page><page id=\"900003\"><t id=\"1\">Hidden</t></page></language>");
    CHECK_EQ(packed().second, std::string("900001,1=Eins 900003,1=Hidden "));
    // the whole mod somewhere else, under its name
    const auto copy = x4::copy_project(proj, t.path / "elsewhere");
    CHECK(copy.filename() == proj.filename() && std::filesystem::exists(copy / "t" / "0001-l049.xml"));
    CHECK_THROWS(x4::copy_project(proj, t.path / "elsewhere"));
    CHECK_THROWS(x4::copy_project(proj, proj));
}

TEST(install_and_uninstall_touch_only_their_own) {
    TempDir t;
    auto proj = t.path / "proj";
    x4::NewProject np;
    np.id = "inst_mod";
    x4::create_project(proj, np);
    put(proj / "md" / "x.xml", "<mdscript name='x'/>");
    CHECK_THROWS(x4::install_extension(proj, t.path / "ext"));  // sources are not installable, only pack output
    auto built = x4::pack_project(proj, t.path / "out").folder;
    std::filesystem::rename(built, t.path / "renamed");  // installed by its id all the same
    built = t.path / "renamed";
    auto written = x4::install_extension(built, t.path / "ext");
    CHECK(std::filesystem::exists(t.path / "ext" / "inst_mod" / "ext_01.cat"));
    CHECK(written.size() >= 3);
    x4::install_extension(built, t.path / "ext");  // reinstall over its own
    put(t.path / "ext" / "foreign" / "content.xml", "<content id='foreign'/>");
    CHECK_THROWS(x4::uninstall_extension(t.path / "ext", "foreign"));
    CHECK(std::filesystem::exists(t.path / "ext" / "foreign" / "content.xml"));
    x4::uninstall_extension(t.path / "ext", "inst_mod");
    CHECK(!std::filesystem::exists(t.path / "ext" / "inst_mod"));
    CHECK_THROWS(x4::uninstall_extension(t.path / "ext", "inst_mod"));
}

#ifdef _WIN32
// a running game holds the catalogs: the mod stays whole and can be taken out later
TEST(uninstall_takes_out_all_or_nothing) {
    TempDir t;
    put(t.path / "m" / "content.xml", "<content id='m'/>");
    put(t.path / "m" / "md" / "x.xml", "<mdscript name='x'/>");
    x4::install_extension(x4::pack_project(t.path / "m", t.path / "out").folder, t.path / "ext");
    {
        std::ifstream held(t.path / "ext" / "m" / "ext_01.dat", std::ios::binary);
        CHECK_THROWS(x4::uninstall_extension(t.path / "ext", "m"));
        for (auto name : {"content.xml", "ext_01.cat", ".x4kit-build"}) CHECK(std::filesystem::exists(t.path / "ext" / "m" / name));
    }
    x4::uninstall_extension(t.path / "ext", "m");
    CHECK(std::filesystem::is_empty(t.path / "ext"));
}
#endif

// an empty entry of a catalog takes a file away; it is no empty file
TEST(unpack_leaves_out_what_the_mod_takes_away) {
    TempDir t;
    put(t.path / "p" / "content.xml", "<content id='p'/>");
    put(t.path / "a.xml", "<a/>");
    put(t.path / "empty", "");
    x4::write_catalog(t.path / "p" / "ext_01.cat", {{"md/a.xml", t.path / "a.xml"}, {"md/b.xml", t.path / "a.xml"}});
    x4::write_catalog(t.path / "p" / "ext_02.cat", {{"MD/A.xml", t.path / "empty"}});
    x4::write_catalog(t.path / "p" / "subst_01.cat", {{"libraries/jobs.xml", t.path / "empty"}});
    const auto r = x4::unpack_extension(t.path / "p", t.path / "work");
    CHECK_EQ(r.ext + r.subst, std::size_t(1));
    CHECK(!std::filesystem::exists(t.path / "work" / "md" / "a.xml"));
    CHECK(!std::filesystem::exists(t.path / "work" / "subst"));
    CHECK_EQ(r.notes.size(), std::size_t(1));
    CHECK_EQ(x4::pack_project(t.path / "work", t.path / "out").ext, std::size_t(1));
}

TEST(pack_stays_out_of_the_project_and_takes_a_protected_one) {
    TempDir t;
    const auto m = t.path / "m";
    put(m / "content.xml", "<content id='m'/>");
    put(m / "assets" / "a-hull.jcs", "x");
    CHECK_THROWS(x4::pack_project(m, m / "build"));
    CHECK(!std::filesystem::exists(m / "build"));
    CHECK_EQ(x4::pack_project(m, m / ".build").ext, std::size_t(1));  // (dot folders are no part of the mod)
    x4::require_unpacked(m);
    CHECK_THROWS(x4::require_unpacked(m / ".build" / "m"));
    std::filesystem::permissions(m / "content.xml", std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
    x4::pack_project(m, t.path / "out", 900);  // (writes the version into its copy of content.xml)
    CHECK(x4::parse_extension(t.path / "out" / "m").dependencies.size() == 1);
    std::filesystem::permissions(m / "content.xml", std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
}

TEST(unpack_gives_the_project_pack_made) {
    auto root = std::filesystem::temp_directory_path() / "x4kit-unpack";
    std::filesystem::remove_all(root);
    auto put = [&](const std::filesystem::path& rel, std::string_view text) {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary) << text;
    };
    put("src/content.xml", "<content id='sw' name='SW'/>");
    put("src/libraries/wares.xml", "<diff>\n  <!-- the author's note -->\n  <remove sel=\"/wares/ware[@id='a']\"/>\n</diff>\n");
    put("src/assets/ship.xmf", std::string("\0\1\2xmf", 6));
    put("src/subst/assets/fx/x.gz", "gz");
    put("src/ui.xml", "<addon/>");
    x4::pack_project(root / "src", root / "out");
    auto r = x4::unpack_extension(root / "out/sw", root / "back");
    CHECK_EQ(r.ext, std::size_t(2));
    CHECK_EQ(r.subst, std::size_t(1));
    CHECK_EQ(r.loose, std::size_t(1));
    for (auto rel : {"libraries/wares.xml", "assets/ship.xmf", "subst/assets/fx/x.gz", "ui.xml", "content.xml"}) {
        std::ifstream a(root / "src" / rel, std::ios::binary), b(root / "back" / rel, std::ios::binary);
        CHECK(std::string(std::istreambuf_iterator<char>(a), {}) == std::string(std::istreambuf_iterator<char>(b), {}));
    }
    CHECK(x4::is_packed_extension(root / "out/sw"));
    CHECK(!x4::is_packed_extension(root / "back"));
    CHECK_THROWS(x4::unpack_extension(root / "out/sw", root / "back"));  // not into a folder that holds something
    std::filesystem::remove_all(root);
}

TEST(an_extension_is_known_by_its_published_folder) {
    // a published mod says id="SW Interworlds" in the folder starwarsmod_m1; its own paths say extensions/starwarsmod_m1/
    auto root = std::filesystem::temp_directory_path() / "x4kit-folder-name";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "src");
    std::ofstream(root / "src/content.xml") << "<content id='SW Interworlds' name='SW'/>";
    std::ofstream(root / "src/index.xml") << "<index/>";
    CHECK(x4::parse_extension(root / "src").dir == "SW Interworlds");  // a source project: its id
    std::filesystem::create_directories(root / "starwarsmod_m1");
    std::filesystem::copy_file(root / "src/content.xml", root / "starwarsmod_m1/content.xml");
    x4::write_catalog(root / "starwarsmod_m1/ext_01.cat", {{"index.xml", root / "src/index.xml"}});
    CHECK(x4::parse_extension(root / "starwarsmod_m1").dir == "starwarsmod_m1");  // packed: as it lies
    x4::unpack_extension(root / "starwarsmod_m1", root / "work");
    CHECK(x4::parse_extension(root / "work").dir == "starwarsmod_m1");  // unpacked: it remembers
    // a Workshop item copied by hand: its index says the folder, whatever the copy is called
    std::filesystem::create_directories(root / "copy/index");
    std::filesystem::create_directories(root / "copy/maps");
    std::ofstream(root / "copy/content.xml") << "<content id='ws_1' name='K'/>";
    std::ofstream(root / "copy/maps/a.xml") << "<macros/>";
    auto index = [&](std::string entries) {
        std::ofstream(root / "copy/index/macros.xml") << "<diff><add sel='/index'>" + entries + "</add></diff>";
        return x4::parse_extension(root / "copy").dir;
    };
    const std::string own = "<entry name='a' value='extensions\\Kaiori_9\\maps\\a'/>";
    CHECK_EQ(index(own), std::string("Kaiori_9"));
    CHECK_EQ(index(own + "<entry name='b' value='extensions\\ws_1\\maps\\a'/>"), std::string("ws_1"));  // as many each: the id
    CHECK_EQ(index("<entry name='a' value='extensions\\other\\maps\\none'/>"), std::string("ws_1"));   // of another mod
    CHECK_EQ(index("<entry name='a' value='extensions\\..\\maps\\a'/><entry name='b' value='extensions\\x\\..\\..\\a'/>"), std::string("ws_1"));
    std::filesystem::remove_all(root);
}
