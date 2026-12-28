// writing files whole or not at all, and paths that must stay in their folder (x4/files.h)
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "check.h"
#include "x4/inflate.h"
#include "x4/blender.h"
#include "x4/catalog.h"
#include "x4/collision.h"
#include "x4/extension.h"
#include "x4/files.h"
#include "x4/message.h"
#include "x4/project.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

namespace {

struct Folder {
    std::filesystem::path root = std::filesystem::temp_directory_path() / ("x4kit-files-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
    Folder() {
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root);
    }
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void put(const std::filesystem::path& rel, std::string_view text) const {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary) << text;
    }
    std::string get(const std::filesystem::path& rel) const {
        std::ifstream f(root / rel, std::ios::binary);
        return {std::istreambuf_iterator<char>(f), {}};
    }
    std::size_t entries() const {
        std::size_t n = 0;
        for ([[maybe_unused]] auto& e : std::filesystem::recursive_directory_iterator(root)) ++n;
        return n;
    }
};

template <class F>
std::string refusal(F&& f) {
    try {
        f();
    } catch (const x4::Error& e) {
        return e.what();
    }
    return {};
}

}  // namespace

TEST(files_are_written_whole_or_not_at_all) {
    Folder f;
    x4::write_file(f.root / "a/b/new.txt", "one");
    x4::write_file(f.root / "a/b/new.txt", "two");
    CHECK_EQ(f.get("a/b/new.txt"), std::string("two"));
    CHECK_EQ(f.entries(), std::size_t(3));  // nothing beside it

    // write-protected: said, and left as it is
    f.put("locked.txt", "mine");
    const auto writable = std::filesystem::perms::owner_write | std::filesystem::perms::group_write | std::filesystem::perms::others_write;
    std::filesystem::permissions(f.root / "locked.txt", writable, std::filesystem::perm_options::remove);  // (Windows: its attribute)
    CHECK(refusal([&] { x4::write_file(f.root / "locked.txt", "x"); }).contains("locked.txt is write-protected"));
    // a set with one file that cannot be written changes none of the others, and makes no folders
    CHECK(!refusal([&] {
        x4::FileSet set;
        set.write(f.root / "a/b/new.txt", "three");
        set.write(f.root / "c/d/more.txt", "x");
        set.remove(f.root / "locked.txt");
        set.commit();
    }).empty());
    std::filesystem::permissions(f.root / "locked.txt", std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
    CHECK_EQ(f.get("a/b/new.txt") + f.get("locked.txt"), std::string("twomine"));
    CHECK(!std::filesystem::exists(f.root / "c"));

#ifdef _WIN32  // (Linux replaces a file whoever has it open)
    // held open by another program
    const HANDLE h = CreateFileW((f.root / "locked.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(refusal([&] { x4::write_file(f.root / "locked.txt", "x"); }).contains("open in another program"));
    CloseHandle(h);
#endif
    CHECK_EQ(f.get("locked.txt"), std::string("mine"));
    CHECK_EQ(f.entries(), std::size_t(4));
    x4::write_file(f.root / "locked.txt", "x");
    CHECK_EQ(f.get("locked.txt"), std::string("x"));
}

TEST(files_paths_of_a_mod_stay_in_their_folder) {
    for (auto bad : {"", "/", "/a", "\\a", "..", "../a", "a/../../b", "a\\..\\b", "c:/a", "c:a", "a.txt:stream", "nul", "a/CON.xml", "com1", "aux .txt", "a/.. /b", "...", "a\nb"})
        CHECK_THROWS(x4::safe_relative(bad));
    CHECK(x4::safe_relative("a//b/./c..d.xml") == std::filesystem::path("a/b/c..d.xml"));
    CHECK(x4::safe_relative("console/com10.xml") == std::filesystem::path("console/com10.xml"));
    for (auto bad : {"", "..", ".", "a/b", "a\\b", "c:", "nul", "x.", "x ", "a?b"}) CHECK(!x4::is_folder_name(bad));
    for (auto good : {"my_mod", "SW Interworlds", "ws_123", ".hidden", "Mod 1.2", "\xc3\xa4mod"}) CHECK(x4::is_folder_name(good));
    Folder f;
    f.put("Mod/content.xml", "x");
#ifdef _WIN32
    CHECK(x4::is_inside(f.root / "Mod", f.root / "mod"));
    CHECK(x4::is_inside(f.root / "Mod/sub/..", f.root / "x/../mod/"));
#else
    CHECK(!x4::is_inside(f.root / "Mod", f.root / "mod"));
    CHECK(x4::is_inside(f.root / "Mod/sub/..", f.root / "x/../Mod/"));
    // the game's paths know no case: a file is found, and written again, as the mod spells it
    f.put("Mod/Libraries/Wares.xml", "x");
    CHECK_EQ(x4::in_folder(f.root / "Mod", "libraries/wares.xml").string(), (f.root / "Mod/Libraries/Wares.xml").string());
    CHECK_EQ(x4::in_folder(f.root / "Mod", "libraries/Jobs.xml").string(), (f.root / "Mod/Libraries/Jobs.xml").string());
    CHECK_EQ(x4::in_folder(f.root / "Mod", "md/new.xml").string(), (f.root / "Mod/md/new.xml").string());
#endif
    CHECK(x4::is_inside(f.root / "Mod/content.xml", f.root));
    CHECK(!x4::is_inside(f.root / "Mod2", f.root / "Mod"));
    CHECK_THROWS(x4::files_below(f.root / "nowhere"));  // not "no files"
}

TEST(unpack_refuses_a_catalog_that_leads_out) {
    Folder f;
    f.put("mod/content.xml", "<content id='m'/>");
    f.put("a.txt", "x");
    x4::write_catalog(f.root / "mod/ext_01.cat", {{"libraries/a.txt", f.root / "a.txt"}, {"../../evil.txt", f.root / "a.txt"}});
    const auto n = f.entries();
    CHECK_THROWS(x4::unpack_extension(f.root / "mod", f.root / "to/here"));
    CHECK_EQ(f.entries(), n);  // not even the good one
}

TEST(xml_refuses_what_is_nested_without_end) {
    auto nested = [](std::size_t n) {
        std::string s;
        for (std::size_t i = 0; i < n; ++i) s += "<a>";
        for (std::size_t i = 0; i < n; ++i) s += "</a>";
        return s;
    };
    auto deepest = x4::parse_xml(std::string_view(nested(x4::kMaxXmlDepth)), "deep");
    auto changed = x4::clone(*deepest);
    changed->document_element().append_child("b");
    CHECK_EQ(x4::make_diff(*deepest, *changed).ops, std::size_t(1));
    CHECK(refusal([&] { x4::parse_xml(std::string_view(nested(100'000)), "deep.xml"); }).contains("nested"));
}

TEST(xml_operations_cannot_nest_without_end) {
    auto d = x4::parse_xml(std::string_view("<a/>"), "a");
    std::string ops = "<diff><add sel='/a'><b/></add>";
    for (int i = 0; i < 1000; ++i) ops += "<add sel='//b[not(b)]'><b/></add>";
    const auto rep = x4::apply_diff(*d, x4::parse_xml(std::string_view(ops + "</diff>"), "diff")->document_element());
    CHECK(rep.errors() > 700 && rep.errors() < 1000);
}

TEST(xml_text_of_spaces_survives) {
    auto a = x4::parse_xml(std::string_view("<r><w id='1' tags='x'/><w id='2'>t</w></r>"), "a"), b = x4::clone(*a);
    b->document_element().first_child().attribute("tags").set_value(" ");
    b->document_element().last_child().first_child().set_value("  ");
    const auto text = x4::to_string(*x4::make_diff(*a, *b).diff);
    auto again = x4::clone(*a);
    CHECK_EQ(x4::apply_diff(*again, x4::parse_xml(std::string_view(text), "diff")->document_element()).errors(), std::size_t(0));
    CHECK(x4::xml_equal(*again, *b));
    CHECK(x4::xml_equal(*x4::parse_xml(std::string_view(x4::to_string(*b)), "b"), *b));
}

TEST(diff_of_a_long_list_that_changes_on_the_way) {
    // the counts of siblings are kept while the list changes: selectors must stay what a fresh count gives
    std::string from = "<r><p>", to = from;
    for (int i = 0; i < 300; ++i) {
        const auto n = std::to_string(i), k = std::to_string(i % 7);
        from += "<t u='" + n + "' v='" + k + "'/><s v='" + k + "'>" + n + "</s>";
        if (i % 5) to += "<t u='" + std::to_string(i % 3 ? i : i + 1000) + "' w='1'/>";
        if (i % 4 == 0) to += "<t v='new'/>";
        to += "<s v='" + std::to_string(i % 11) + "'>" + n + "</s>";
    }
    auto a = x4::parse_xml(std::string_view(from + "</p></r>"), "a"), b = x4::parse_xml(std::string_view(to + "</p></r>"), "b");
    x4::DiffOptions o;
    for (bool in_place : {false, true}) {
        o.pair_in_place = in_place;
        CHECK(x4::make_diff(*a, *b, o).ops > 100);  // (it checks itself with the patch engine)
        CHECK(x4::make_diff(*b, *a, o).ops > 100);
    }
}

TEST(pack_refuses_xml_the_game_cannot_load) {
    Folder f;
    f.put("m/content.xml", "<content id='m' version='100' name='M'/>");
    f.put("m/libraries/wares.xml", "<diff><!-- a -- b --></diff>");
    CHECK(refusal([&] { x4::pack_project(f.root / "m", f.root / "out"); }).contains("wares.xml:1:"));
    CHECK(!std::filesystem::exists(f.root / "out/m"));
}

TEST(zip_of_a_mod_to_hand_on) {
    Folder f;
    f.put("src/my_mod/content.xml", "<content id='my_mod' version='105'/>");
    f.put("src/my_mod/ui.xml", "<addon name='z'/>");
    f.put("src/my_mod/libraries/wares.xml", "<diff/>");
    const auto z = x4::zip_project(f.root / "src/my_mod", f.root / "out");
    CHECK_EQ(z.file.filename().string(), std::string("my_mod-1.05.zip"));
    CHECK_EQ(z.files, std::size_t(4));  // content.xml, the catalog's two, ui.xml
    const auto bytes = f.get("out/my_mod-1.05.zip");
    CHECK_EQ(z.bytes, std::uint64_t(bytes.size()));
    CHECK(bytes.starts_with("PK\3\4") && bytes.contains("my_mod/content.xml") && bytes.contains("my_mod/ext_01.dat"));
    CHECK(!bytes.contains(".x4kit"));  // nothing of X4Kit's own, nothing about the author's computer
    // the first file, unpacked again
    auto field = [&](std::size_t at, int n) {
        std::uint32_t v = 0;
        for (int i = n; i-- > 0;) v = v << 8 | static_cast<std::uint8_t>(bytes[at + i]);
        return v;
    };
    const std::size_t data = 30 + field(26, 2);
    const auto text = x4::raw_inflate({reinterpret_cast<const std::uint8_t*>(bytes.data()) + data, field(18, 4)}, field(22, 4));
    CHECK_EQ(std::string(text.begin(), text.end()), std::string("<content id='my_mod' version='105'/>"));
    // one that is there stays
    CHECK_EQ(x4::zip_project(f.root / "src/my_mod", f.root / "out").file.filename().string(), std::string("my_mod-1.05 (2).zip"));
    std::size_t left = 0;
    for ([[maybe_unused]] auto& e : std::filesystem::directory_iterator(f.root / "out")) ++left;
    CHECK_EQ(left, std::size_t(2));
    // not into the mod itself: the next build would hold it
    CHECK_THROWS(x4::zip_project(f.root / "src/my_mod", f.root / "src/my_mod/sub"));
    CHECK(!std::filesystem::exists(f.root / "src/my_mod/sub"));
}

TEST(collision_shapes_for_the_version_a_build_is_for) {
    Folder f;
    const std::vector<float> cube = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 1, 1, 1};
    const auto old = x4::write_hull_jcs({cube}), now = x4::jcs_for(old, 900);
    const std::string old_text(old.begin(), old.end()), now_text(now.begin(), now.end());
    f.put("src/my_mod/content.xml", "<content id='my_mod' version='105'><dependency id='ego_dlc_split' version='700'/></content>");
    f.put("src/my_mod/assets/a-hull.jcs", old_text);
    f.put("src/my_mod/assets/b-hull.jcs", "not a shape");  // (goes along as it is)
    const auto mod = f.root / "src/my_mod";
    CHECK_EQ(x4::pack_project(mod, f.root / "out", 900).shapes, std::size_t(2));
    CHECK(f.get("out/my_mod/ext_01.dat") == now_text + "not a shape");
    CHECK(!std::filesystem::exists(f.root / "out/my_mod/.x4kit-shapes"));
    CHECK(f.get("out/my_mod/content.xml").contains("<dependency version=\"900\""));  // (8.00 would crash on it)
    f.put("src/my_mod/content.xml", "<content id='my_mod' version='105'><dependency version='900'/></content>");
    x4::pack_project(mod, f.root / "out", 800);
    CHECK(f.get("out/my_mod/ext_01.dat") == old_text + "not a shape");
    CHECK(f.get("out/my_mod/content.xml").contains("<dependency version=\"800\""));  // (8.00 would not load it)
    x4::pack_project(mod, f.root / "out");
    CHECK(f.get("out/my_mod/content.xml").contains("version='900'"));
    CHECK(f.get("out/my_mod/ext_01.dat") == old_text + "not a shape");
    CHECK_EQ(x4::zip_project(mod, f.root / "zip", 900).file.filename().string(), std::string("my_mod-1.05-X4-9.00.zip"));
    CHECK(f.get("src/my_mod/assets/a-hull.jcs") == old_text);  // the project keeps its own
    CHECK_EQ(x4::project_shapes(mod, 900).other.size(), std::size_t(1));
    // the same by name, of the project and of the mod packed from it
    for (auto& folder : {mod, f.root / "out/my_mod"}) {
        const auto s = x4::mod_shapes(folder);
        CHECK_EQ(s.count, std::size_t(2));
        CHECK(s.v9.empty() && s.v8.size() == 1 && s.v8[0] == "assets/a-hull.jcs");
    }
    // what no part asks for is left over; without the component (another mod's) that is not known
    CHECK(x4::mod_shapes(mod).unused.empty());
    f.put("src/my_mod/assets/s.xml", "<components><component name='s'><source geometry='extensions\\my_mod\\assets'/><part name='B'/></component></components>");
    CHECK_EQ(x4::mod_shapes(mod).unused.size(), std::size_t(1));
    x4::pack_project(mod, f.root / "out2");
    CHECK(x4::mod_shapes(f.root / "out2/my_mod").unused.contains("assets/a-hull.jcs"));
    f.put("src/my_mod/assets/more.xml", "<diff><add sel='//parts'><part name='A'/></add></diff>");
    CHECK(x4::mod_shapes(mod).unused.empty());
    // the shape of a wreck is asked for by the part it was; one that nothing can hit, or that is another component's, asks for none
    auto unused = [&](const std::string& connection, const char* more = "<diff/>") {
        f.put("src/my_mod/assets/s.xml", "<components><component name='s'><source geometry='extensions\\my_mod\\assets'/><connections>" + connection + "</connections></component></components>");
        f.put("src/my_mod/assets/more.xml", more);
        return x4::mod_shapes(mod).unused.size();
    };
    CHECK_EQ(unused("<connection tags='part'><parts><part name='b' wreck='A'/></parts></connection>"), std::size_t(0));
    CHECK_EQ(unused("<connection tags='part nocollision'><parts><part name='b' wreck='a'/><part name='a'/></parts></connection>"), std::size_t(1));
    CHECK_EQ(unused("<connection tags='part nocollision_x'><parts><part name='a'/></parts></connection>"), std::size_t(0));
    CHECK_EQ(unused("<connection tags='part'><parts><part name='a' ref='other.a'/></parts></connection>"), std::size_t(1));
    CHECK_EQ(unused("<connection tags='nocollision'><parts><part name='a'/></parts></connection><connection><parts><part name='A'/></parts></connection>"), std::size_t(0));
    CHECK_EQ(unused("", "<diff><add sel='//part' type='@wreck'>A</add></diff>"), std::size_t(0));
    CHECK_EQ(unused("", "<diff><add sel='//connections'><connection tags='nocollision'><parts><part name='A'/></parts></connection></add></diff>"), std::size_t(1));
    CHECK_EQ(x4::convert_shapes(mod, 900), std::size_t(1));
    CHECK(f.get("src/my_mod/assets/a-hull.jcs") == now_text);
    CHECK_EQ(x4::project_shapes(mod, 900).other.size(), std::size_t(0));
}

TEST(pack_and_install_leave_the_source_alone) {
    Folder f;
    f.put("src/my_mod/content.xml", "<content id='my_mod'/>");
    f.put("src/my_mod/libraries/wares.xml", "<diff/>");
    x4::pack_project(f.root / "src/my_mod", f.root / "out");
    x4::pack_project(f.root / "src/my_mod", f.root / "out");  // over its own
    const auto n = f.entries();
    // onto itself: the marker of a build makes the folder look replaceable
    f.put("src/my_mod/.x4kit-build", "x");
    CHECK(refusal([&] { x4::pack_project(f.root / "src/my_mod", f.root / "src"); }).contains("the mod itself"));
    CHECK(f.get("src/my_mod/libraries/wares.xml") == "<diff/>");
#ifdef _WIN32  // (Linux: another folder)
    CHECK(refusal([&] { x4::install_extension(f.root / "out/my_mod", f.root / "OUT"); }).contains("the mod itself"));
#else
    CHECK(refusal([&] { x4::install_extension(f.root / "out/my_mod", f.root / "out"); }).contains("the mod itself"));
#endif
    CHECK_EQ(f.entries(), n + 1);
    CHECK_EQ(x4::install_extension(f.root / "out/my_mod", f.root / "ext").size(), std::size_t(5));
    x4::install_extension(f.root / "out/my_mod", f.root / "ext");
    CHECK(std::filesystem::exists(f.root / "ext/my_mod/ext_01.dat"));
    CHECK_EQ(f.entries(), n + 1 + 7);  // nothing is left beside
#ifdef _WIN32
    // something of the installed one is in use: it stays whole
    const HANDLE h = CreateFileW((f.root / "ext/my_mod/ext_01.dat").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(refusal([&] { x4::install_extension(f.root / "out/my_mod", f.root / "ext"); }).contains("in use"));
    CloseHandle(h);
#endif
    CHECK_EQ(f.entries(), n + 1 + 7);

    // an id that is no folder name: the mod opens, but is not built elsewhere
    for (auto id : {"../../evil", "a/b", "..", "nul", "c:x"}) {
        f.put("bad/content.xml", std::string("<content id='") + id + "'/>");
        CHECK_EQ(x4::parse_extension(f.root / "bad").id, std::string(id));
        CHECK(refusal([&] { x4::pack_project(f.root / "bad", f.root / "o1/o2/o3"); }).contains("change the id"));
    }
    CHECK(!std::filesystem::exists(f.root / "o1"));
    CHECK_THROWS(x4::uninstall_extension(f.root / "ext/my_mod", ".."));
}

// "Open in Blender": the source is never what Blender writes, and work begun there is found again
TEST(blender_files_never_overwrite_the_source) {
    const auto root = std::filesystem::temp_directory_path() / "x4kit-blender-files";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    auto put = [&](const char* name) { std::ofstream(root / name, std::ios::binary) << "x"; };
    auto names = [&](const char* source) {
        const auto f = x4::blender_files(root / source);
        CHECK(f.source == root / source);
        return f.blend.filename().string() + " " + f.model.filename().string();
    };
    put("ship.fbx");
    CHECK_EQ(names("ship.fbx"), std::string("ship_x4kit.blend ship_x4kit.glb"));
    put("ship_x4kit.blend");  // opened, not saved yet: goes on
    std::filesystem::last_write_time(root / "ship_x4kit.blend", std::filesystem::last_write_time(root / "ship.fbx") + std::chrono::seconds(5));
    CHECK_EQ(names("ship.fbx"), std::string("ship_x4kit.blend ship_x4kit.glb"));
    std::filesystem::last_write_time(root / "ship.fbx", std::filesystem::last_write_time(root / "ship.fbx") + std::chrono::seconds(9));
    CHECK_EQ(names("ship.fbx"), std::string("ship_x4kit_2.blend ship_x4kit_2.glb"));  // the model is newer than that work
    put("ship_x4kit.glb");
    CHECK_EQ(names("ship.fbx"), std::string("ship_x4kit_2.blend ship_x4kit_2.glb"));
    CHECK_EQ(names("ship_x4kit.glb"), std::string("ship_x4kit.blend ship_x4kit.glb"));  // Blender's own: its .blend again
    std::filesystem::remove(root / "ship_x4kit.blend");
    CHECK_EQ(names("ship_x4kit.glb"), std::string("ship_x4kit_2.blend ship_x4kit_2.glb"));  // without it a new pair
    bool said = false;
    try {
        (void)x4::blender_start("blender", x4::blender_files(root / "gone.glb"));
    } catch (const x4::MessageError&) {
        said = true;
    }
    CHECK(said);
    CHECK(x4::find_blender(root).empty());
    std::filesystem::create_directories(root / "Blender 4.10");
    std::filesystem::create_directories(root / "Blender 4.9");
#ifdef _WIN32
    const char* program = "blender.exe";
#else
    const char* program = "blender";
#endif
    for (auto v : {"Blender 4.10", "Blender 4.9"}) {
        std::ofstream(root / v / program) << "x";
        std::filesystem::permissions(root / v / program, std::filesystem::perms::owner_all);
    }
    CHECK(x4::find_blender(root) == root / "Blender 4.10" / program);
    std::filesystem::remove_all(root);
}

TEST(collision_a_tree_whose_words_overlap_is_refused) {
    // a block of triangles that begins on a node's word: read alone it fits, in the other layout that word is another
    std::vector<std::uint8_t> tree(200, 0);
    auto word = [&](std::size_t at, std::uint32_t v) { std::memcpy(tree.data() + at, &v, 4); };
    const std::uint32_t none = 15u << 28;
    word(24, 13);  // the root: four children at byte 52
    word(100, 32), word(104, none), word(108, none), word(112, 1u << 28 | 25);
    for (std::size_t at : {176, 180, 184, 188}) word(at, none);
    std::vector<std::uint8_t> file(4 + 1 + 8, 0);
    file[4] = 12;  // a mesh
    auto size = [&](std::uint64_t v) {
        for (int i = 0; i < 8; ++i) file.push_back(static_cast<std::uint8_t>(v >> 8 * i));
    };
    size(tree.size());
    file.insert(file.end(), tree.begin(), tree.end());
    size(0), size(0);
    CHECK_EQ(x4::jcs_layout(file), 800);
    CHECK_THROWS(x4::jcs_for(file, 900));
}
