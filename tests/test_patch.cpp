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

TEST(patch_add_attribute_and_refuse_existing) {
    auto r = patch(R"~(<diff>
      <add sel="//ware[@id='water']" type="@tags">liquid</add>
      <add sel="//ware[@id='water']" type="@volume">7</add>
    </diff>)~");
    CHECK_EQ(attr(r, "//ware[@id='water']/@tags"), std::string("liquid"));
    CHECK(r.rep.ops[1].status == x4::OpStatus::Invalid);
    CHECK_EQ(attr(r, "//ware[@id='water']/@volume"), std::string("6"));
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

TEST(patch_add_with_an_empty_type_is_refused_not_thrown) {
    // found by x4kit-fuzz: type="" made the trace throw std::out_of_range before the op was checked
    auto r = patch(R"~(<diff>
      <add sel="//ware[@id='water']" type="">x</add>
      <add sel="//ware[@id='water']" type="@">x</add>
    </diff>)~");
    CHECK(r.rep.ops[0].status == x4::OpStatus::Invalid);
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
