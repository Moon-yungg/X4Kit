#include <fstream>

#include "check.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/extension.h"
#include "x4/md5.h"
#include "x4/project.h"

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
        CHECK_EQ(e->md5, x4::md5_hex(bytes("hello")));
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
