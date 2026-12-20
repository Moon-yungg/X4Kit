#include "check.h"
#include "x4/error.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

namespace {

// make_diff checks itself with the patch engine and throws when the patch does not reproduce the target;
// these tests add what the patch should look like
x4::DiffResult diff(const char* a, const char* b, x4::DiffOptions o = {}) {
    auto da = x4::parse_xml(std::string_view(a), "a");
    auto db = x4::parse_xml(std::string_view(b), "b");
    return x4::make_diff(*da, *db, o);
}

std::string ops(const x4::DiffResult& r) {
    std::string s;
    for (auto op : r.diff->document_element().children()) {
        s += op.name();
        s += " ";
        s += op.attribute("sel").value();
        if (auto p = op.attribute("pos")) s += std::string(" pos=") + p.value();
        if (auto t = op.attribute("type")) s += std::string(" type=") + t.value();
        s += "\n";
    }
    return s;
}

const char* kBase = R"~(<wares>
  <ware id="energycells" name="Energy Cells"><price min="10" max="22"/></ware>
  <ware id="water" name="Water"><price min="20" max="40"/></ware>
  <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
</wares>)~";

}  // namespace

TEST(diff_equal_documents_give_no_ops) {
    auto r = diff(kBase, kBase);
    CHECK_EQ(r.ops, std::size_t(0));
}

TEST(diff_attribute_changes_use_key_selectors) {
    auto r = diff(kBase, R"~(<wares>
      <ware id="energycells" name="Energy Cells" tags="x"><price min="10" max="25"/></ware>
      <ware id="water"><price min="20" max="40"/></ware>
      <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
    </wares>)~");
    CHECK_EQ(ops(r), std::string("add /wares/ware[@id='energycells'] type=@tags\n"
                                 "replace /wares/ware[@id='energycells']/price/@max\n"
                                 "remove /wares/ware[@id='water']/@name\n"));
}

TEST(diff_insertions_anchor_on_neighbours_and_append_at_end) {
    auto r = diff(kBase, R"~(<wares>
      <ware id="new0"/>
      <ware id="energycells" name="Energy Cells"><price min="10" max="22"/></ware>
      <ware id="new1"/><ware id="new2"/>
      <ware id="water" name="Water"><price min="20" max="40"/></ware>
      <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
      <ware id="new3"/>
    </wares>)~");
    CHECK_EQ(ops(r), std::string("add /wares pos=prepend\n"
                                 "add /wares/ware[@id='energycells'] pos=after\n"
                                 "add /wares\n"));
    CHECK_EQ(std::distance(r.diff->document_element().child("add").next_sibling().children().begin(),
                           r.diff->document_element().child("add").next_sibling().children().end()),
             2);  // the two neighbours travel in one op
}

TEST(diff_removal_and_reorder) {
    auto r = diff(kBase, R"~(<wares>
      <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
      <ware id="energycells" name="Energy Cells"><price min="10" max="22"/></ware>
    </wares>)~");
    CHECK(ops(r).find("remove /wares/ware[@id='water']") != std::string::npos);
}

TEST(diff_unkeyed_siblings_fall_back_to_positions) {
    auto r = diff("<cue><actions><a v='1'/><a v='2'/><a v='3'/></actions></cue>",
                  "<cue><actions><a v='1'/><a v='2b'/><a v='3'/><a v='4'/></actions></cue>");
    CHECK_EQ(r.ops, std::size_t(3));  // remove [2], add after [1], append the new last one
}

TEST(diff_text_changes) {
    auto r = diff("<l><t id='1'>Hello</t><t id='2'>Bye</t><t id='3'/></l>",
                  "<l><t id='1'>Hallo</t><t id='2'/><t id='3'>New</t></l>");
    CHECK_EQ(ops(r), std::string("replace /l/t[@id='1']/text()\n"
                                 "remove /l/t[@id='2']/text()\n"
                                 "add /l/t[@id='3']\n"));
}

TEST(diff_key_change_is_a_new_entity) {
    auto r = diff("<f><faction id='argon'/></f>", "<f><faction id='antigone'/></f>");
    CHECK_EQ(ops(r), std::string("remove /f/faction[@id='argon']\nadd /f\n"));
}

TEST(diff_values_with_quotes) {
    diff("<m><cue name=\"it's\"/></m>", "<m><cue name=\"it's\" x=\"1\"/></m>");
    diff("<m><a n='x&quot;y&apos;z'/><a n='q'/></m>", "<m><a n='x&quot;y&apos;z' v='1'/><a n='q'/></m>");
}

TEST(diff_short_selectors) {
    x4::DiffOptions o;
    o.short_selectors = true;
    auto r = diff(kBase, R"~(<wares>
      <ware id="energycells" name="Energy Cells"><price min="10" max="23"/></ware>
      <ware id="water" name="Water"><price min="20" max="40"/></ware>
      <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
    </wares>)~", o);
    CHECK_EQ(ops(r), std::string("replace //ware[@id='energycells']/price/@max\n"));
}

TEST(diff_replace_threshold) {
    x4::DiffOptions o;
    o.replace_threshold = 2;
    auto r = diff(kBase, R"~(<wares>
      <ware id="energycells" name="EC" tags="a" volume="3"><price min="1" max="2"/></ware>
      <ware id="water" name="Water"><price min="20" max="40"/></ware>
      <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
    </wares>)~", o);
    CHECK_EQ(ops(r), std::string("replace /wares/ware[@id='energycells']\n"));
}

TEST(diff_root_mismatch_throws) {
    CHECK_THROWS(diff("<a/>", "<b/>"));
}

TEST(diff_large_keyed_lists) {
    // beyond the exact LCS table size: the keyed fast path must still be exact
    std::string a = "<page>", b = "<page>";
    for (int i = 0; i < 3000; ++i) {
        a += "<t id='" + std::to_string(i) + "'>v" + std::to_string(i) + "</t>";
        if (i % 7 == 3) continue;  // removed
        b += "<t id='" + std::to_string(i) + "'>v" + std::to_string(i) + (i % 11 == 0 ? "x" : "") + "</t>";
        if (i % 13 == 0) b += "<t id='n" + std::to_string(i) + "'/>";
    }
    a += "</page>";
    b += "</page>";
    auto r = diff(a.c_str(), b.c_str());
    CHECK(r.ops > 0);
}

TEST(diff_ignores_text_beside_elements) {
    // a broken DLC comment leaves " -->" inside a container: not data, so not compared and not patched
    auto r = diff("<m><a/></m>", "<m> --><a/><b/></m>");
    CHECK_EQ(ops(r), std::string("add /m\n"));
    auto r2 = diff("<m><t>x</t></m>", "<m><t>y<i/></t></m>");  // text that becomes container text is dropped
    CHECK_EQ(r2.ops, std::size_t(2));
}
