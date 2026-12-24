#include "check.h"
#include "x4/xml.h"
#include "x4/xml_patch.h"

namespace {

const char* kWares = R"~(<?xml version="1.0" encoding="utf-8"?>
<wares>
  <production>
    <method id="default" name="Universal"/>
  </production>
  <ware id="energycells" name="Energy Cells" volume="1">
    <price min="10" average="16" max="22"/>
  </ware>
  <ware id="water" name="Water" volume="6">
    <price min="20" average="30" max="40"/>
    <note>cold</note>
  </ware>
</wares>)~";

struct Run {
    x4::XmlDoc doc;
    x4::PatchReport rep;
};

Run patch(const char* diff_text, const char* base = kWares) {
    Run r;
    r.doc = x4::parse_xml(std::string_view(base), "base");
    auto diff = x4::parse_xml(std::string_view(diff_text), "diff");
    r.rep = x4::apply_diff(*r.doc, diff->document_element());
    return r;
}

std::string attr(const Run& r, const char* xpath) {
    auto n = r.doc->select_node(xpath);
    return n.attribute() ? n.attribute().value() : n.node().child_value();
}

}  // namespace

TEST(patch_add_append_prepend_before_after) {
    auto r = patch(R"~(<diff>
      <add sel="/wares"><ware id="last"/></add>
      <add sel="/wares" pos="prepend"><ware id="first"/></add>
      <add sel="/wares/ware[@id='water']" pos="before"><ware id="b1"/><ware id="b2"/></add>
      <add sel="/wares/ware[@id='water']" pos="after"><ware id="a1"/></add>
    </diff>)~");
    CHECK_EQ(r.rep.count(x4::OpStatus::Applied), std::size_t(4));
    std::string order;
    for (auto c : r.doc->document_element().children()) order += std::string(c.attribute("id").value()) + ",";
    CHECK_EQ(order, std::string("first,,energycells,b1,b2,water,a1,last,"));  // production has no id
}

TEST(patch_add_attribute_and_overwrite) {
    auto r = patch(R"~(<diff>
      <add sel="//ware[@id='water']" type="@tags">liquid</add>
      <add sel="//ware[@id='water']" type="@volume">7</add>
    </diff>)~");
    CHECK_EQ(attr(r, "//ware[@id='water']/@tags"), std::string("liquid"));
    CHECK(r.rep.ops[1].status == x4::OpStatus::Applied);  // the game overwrites one that is there
    CHECK_EQ(attr(r, "//ware[@id='water']/@volume"), std::string("7"));
}

// what X4.exe does with the odd forms (docs/formats/xml_diff.md, "Read in the game's code")
TEST(patch_follows_the_game_where_it_is_odd) {
    auto r = patch(R"~(<Diff>
      <ADD Sel="/wares" Pos="Prepend"><ware id="one"/><!--c--></ADD>
      <add sel="/wares" pos="append"><ware id="two"/></add>
      <replace sel="//ware[@id='water']/@name"></replace>
      <add sel="//ware[@id='water']" type="@tags"/>
      <add sel="//ware[@id='water']" type="@tags"><b/></add>
      <add sel="/wares" if="]["><ware id="three"/></add>
      <remove sel="//gone" silent="YES"/>
      <remove sel="/wares/comment()"/>
    </Diff>)~", "<wares><!--mark--><ware id='water' name='Water'/></wares>");
    const x4::OpStatus want[] = {x4::OpStatus::Applied, x4::OpStatus::Invalid, x4::OpStatus::Invalid, x4::OpStatus::Invalid,
                                 x4::OpStatus::Invalid, x4::OpStatus::Applied, x4::OpStatus::NotFound, x4::OpStatus::Invalid};
    CHECK_EQ(r.rep.ops.size(), std::size(want));
    for (std::size_t i = 0; i < std::size(want); ++i) CHECK(r.rep.ops[i].status == want[i]);
    CHECK_EQ(r.rep.errors(), std::size_t(5));
    CHECK_EQ(attr(r, "/wares/*[1]/@id") + attr(r, "/wares/*[3]/@id"), std::string("onethree"));
    CHECK_EQ(attr(r, "//ware[@id='water']/@name"), std::string("Water"));

    // a text stands for the whole content of its element
    auto t = patch("<diff><replace sel='/a/b/text()'>new</replace><remove sel='/a/c/text()'/></diff>", "<a><b>old<x/></b><c>old<x/></c></a>");
    CHECK_EQ(attr(t, "/a/b"), std::string("new"));
    CHECK(!t.doc->select_node("//x"));
}

TEST(whole_files_are_appended_with_their_root_attributes) {
    auto base = x4::parse_xml(std::string_view("<list a='1'><x/></list>"), "base");
    auto more = x4::parse_xml(std::string_view("<List a='2' b='3'><!--c--><x/><y/></List>"), "more");
    auto other = x4::parse_xml(std::string_view("<other><z/></other>"), "other");
    CHECK(x4::append_whole(*base, *more) && !x4::append_whole(*base, *other));
    auto root = base->document_element();
    CHECK_EQ(std::string(root.attribute("a").value()) + root.attribute("b").value(), std::string("13"));
    CHECK_EQ(std::distance(root.begin(), root.end()), std::ptrdiff_t(3));
}

TEST(patch_replace_attribute_element_and_text) {
    auto r = patch(R"~(<diff>
      <replace sel="/wares/ware[@id='energycells']/price/@max">99</replace>
      <replace sel="/wares/production/method[@id='default']"><method id="default" name="Changed"/></replace>
      <replace sel="//ware[@id='water']/note/text()">warm</replace>
    </diff>)~");
    CHECK_EQ(r.rep.errors(), std::size_t(0));
    CHECK_EQ(attr(r, "//ware[@id='energycells']/price/@max"), std::string("99"));
    CHECK_EQ(attr(r, "//method/@name"), std::string("Changed"));
    CHECK_EQ(attr(r, "//note"), std::string("warm"));
}

TEST(patch_remove_element_attribute_text) {
    auto r = patch(R"~(<diff>
      <remove sel="//ware[@id='energycells']/price"/>
      <remove sel="//ware[@id='water']/@volume"/>
      <remove sel="//ware[@id='water']/note/text()"/>
    </diff>)~");
    CHECK_EQ(r.rep.errors(), std::size_t(0));
    CHECK(!r.doc->select_node("//ware[@id='energycells']/price"));
    CHECK(!r.doc->select_node("//ware[@id='water']/@volume"));
    CHECK_EQ(attr(r, "//note"), std::string(""));
}

TEST(patch_if_condition_and_silent) {
    // the DLCs guard ops with if="not(...)" so a patch only applies when another DLC did not already do it
    auto r = patch(R"~(<diff>
      <add sel="/wares" if="not(//ware[@id='water'])"><ware id="water2"/></add>
      <add sel="/wares" if="//ware[@id='water']"><ware id="ice"/></add>
      <remove sel="//ware[@id='nope']" silent="true"/>
      <remove sel="//ware[@id='nope2']"/>
    </diff>)~");
    CHECK(r.rep.ops[0].status == x4::OpStatus::SkippedByIf);
    CHECK(r.rep.ops[1].status == x4::OpStatus::Applied);
    CHECK(r.rep.ops[2].status == x4::OpStatus::NotFound);
    CHECK(r.rep.ops[3].status == x4::OpStatus::NotFound);
    CHECK_EQ(r.rep.errors(), std::size_t(1));  // only the non-silent miss counts
}

TEST(patch_x4_dialect_replace_many_comment_markers_lenient_xpath) {
    // seen in the DLCs (docs/formats/xml_diff.md): an element replaced by two, a comment "patchmarker" replaced by
    // content and anchored on, and `or.=` without a space
    auto r = patch(R"~(<diff>
      <replace sel="//ware[@id='energycells']"><ware id="ec1"/><ware id="ec2"/></replace>
      <replace sel="//comment()[. = ' marker ']"><method id="patched"/></replace>
      <add sel="//comment()[. = ' second ']" pos="after"><method id="after_marker"/></add>
      <replace sel="//ware/@id[.='ec1' or.='nope']">ec1b</replace>
    </diff>)~",
                   R"~(<wares><production><!-- marker --><!-- second --></production>
                       <ware id="energycells"/><ware id="water"/></wares>)~");
    CHECK_EQ(r.rep.errors(), std::size_t(0));
    std::string order;
    for (auto c : r.doc->document_element().children("ware")) order += std::string(c.attribute("id").value()) + ",";
    CHECK_EQ(order, std::string("ec1b,ec2,water,"));
    CHECK(r.doc->select_node("/wares/production/method[@id='patched']"));
    CHECK(r.doc->select_node("/wares/production/method[@id='after_marker']"));
    CHECK(!r.rep.ops[3].message.empty());  // says it read the XPath leniently
}

TEST(patch_add_with_an_empty_type_does_not_throw) {
    // found by x4kit-fuzz: type="" made the trace throw std::out_of_range before the op was checked
    auto r = patch(R"~(<diff>
      <add sel="//ware[@id='water']" type="">x</add>
      <add sel="//ware[@id='water']" type="@">x</add>
    </diff>)~");
    CHECK(r.rep.ops[0].status == x4::OpStatus::Applied);  // no type at all to the game: text beside elements, which says nothing
    CHECK(r.rep.ops[1].status == x4::OpStatus::Invalid);
    auto orig = x4::parse_xml(std::string_view(kWares), "base");
    CHECK(x4::xml_equal(*r.doc, *orig));
}

TEST(patch_ambiguous_and_invalid_ops_change_nothing) {
    auto r = patch(R"~(<diff>
      <remove sel="//ware"/>
      <replace sel="//ware[@id='water']">just text</replace>
      <add sel="//ware[@id='water'" ><x/></add>
      <frobnicate sel="/wares"/>
      <remove sel="/wares"/>
    </diff>)~");
    CHECK(r.rep.ops[0].status == x4::OpStatus::Ambiguous);
    CHECK(r.rep.ops[1].status == x4::OpStatus::Invalid);
    CHECK(r.rep.ops[2].status == x4::OpStatus::Invalid);
    CHECK(r.rep.ops[3].status == x4::OpStatus::Invalid);
    CHECK(r.rep.ops[4].status == x4::OpStatus::Invalid);
    auto orig = x4::parse_xml(std::string_view(kWares), "base");
    CHECK(x4::xml_equal(*r.doc, *orig));
}

TEST(xml_equal_ignores_attribute_order_comments_whitespace) {
    auto a = x4::parse_xml(std::string_view("<a x='1' y='2'><!-- c --><b/>\n  <c>t</c></a>"), "a");
    auto b = x4::parse_xml(std::string_view("<a y='2' x='1'><b></b><c>t</c></a>"), "b");
    auto c = x4::parse_xml(std::string_view("<a y='2' x='1'><c>t</c><b/></a>"), "c");
    CHECK(x4::xml_equal(*a, *b));
    std::string where;
    CHECK(!x4::xml_equal(*a, *c, &where));
    CHECK(!where.empty());
}
