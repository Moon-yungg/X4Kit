// Reading, writing and patching XML at the edges: what X4.exe (libxml2) does with them, docs/formats/xml_diff.md
#include <chrono>
#include <random>

#include "check.h"
#include "x4/error.h"
#include "x4/xml.h"
#include "x4/xml_diff.h"
#include "x4/xml_patch.h"

namespace {

x4::XmlDoc read(const std::string& text) { return x4::parse_xml(std::string_view(text), "test"); }

std::string flat(const pugi::xml_node& n) {
    std::ostringstream os;
    n.print(os, "", pugi::format_raw | pugi::format_no_declaration);
    return os.str();
}

// the root element after the ops
std::string patched(const std::string& base, const std::string& ops, x4::PatchReport* report = nullptr) {
    auto doc = read(base);
    auto rep = x4::apply_diff(*doc, read("<diff>" + ops + "</diff>")->document_element(), true);
    if (report) *report = rep;
    return flat(doc->document_element());
}

bool throws(const std::string& a, const std::string& b) {
    try {
        x4::make_diff(*read(a), *read(b));
        return false;
    } catch (const x4::Error&) {
        return true;
    }
}

// the patch from a to b through its written form and back
std::string trip(const std::string& a, const std::string& b, x4::DiffOptions o = {}) {
    auto from = read(a);
    const auto text = x4::to_string(*x4::make_diff(*from, *read(b), o).diff);
    x4::apply_diff(*from, read(text)->document_element());
    return flat(from->document_element());
}

}  // namespace

TEST(xml_text_of_spaces_counts_only_where_it_is_everything) {
    CHECK_EQ(flat(*read("<a><b> </b><c>\n  </c><d> <e/> </d></a>")), std::string("<a><b> </b><c/><d><e/></d></a>"));
    CHECK_EQ(x4::to_string(*read("<a><b> </b></a>")), std::string("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<a>\n  <b> </b>\n</a>\n"));
}

TEST(xml_keeps_what_stands_beside_the_root) {
    const std::string text = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<?xml-stylesheet href=\"a.xsl\"?>\n<!DOCTYPE a SYSTEM \"a.dtd\">\n<!-- c -->\n<a />\n";
    CHECK_EQ(x4::to_string(*read(text)), text);
    CHECK_EQ(flat(read("<a><?pi x?><b/></a>")->document_element()), std::string("<a><b/></a>"));
}

TEST(xml_fault_names_what_costs_the_game_the_file) {
    for (auto good : {"<a/>", "\xef\xbb\xbf<?xml version='1.0'?>\r\n<!-- c --><?p q?><a b='1' c=\"x&lt;&#65;&#xe4;\">t &amp; u &gt; --> <![CDATA[<&]]></a >\n<!-- end -->",
                      "<!DOCTYPE a [<!ENTITY x 'y>'>]><a>&x;</a>", "<?xml version='1.0' encoding='ISO-8859-1'?><a b='\xe4'/>", "<a:b xmlns:a='u' a:c='1' c='2'/>"}) {
        CHECK_EQ(x4::xml_fault(good), std::string());
        read(good);
    }
    for (auto bad : {"<a b='1' b='2'/>", "<a>x & y</a>", "<a b='x & y'/>", "<a>&nbsp;</a>", "<a b='<'/>", "<a/><b/>", "\n<?xml version='1.0'?><a/>", "<a><!-- x -- y --></a>",
                     "<a>]]></a>", "<a b='\xe4'/>", "<a>\x01</a>", "<a>&#1;</a>", "<?xml encoding='utf-8'?><a/>"}) {
        CHECK(!x4::xml_fault(bad).empty());
    }
    CHECK(x4::xml_fault("<a>\n <b c='1' c='2'/></a>").starts_with("2:11: "));
}

TEST(patch_text_payloads_as_the_game) {
    // text joins the text that is there, at the end whatever pos says; so one text() selects it afterwards
    x4::PatchReport rep;
    CHECK_EQ(patched("<r><a>x</a></r>", "<add sel='/r/a' pos='before'>y</add><replace sel='/r/a/text()'>z</replace>", &rep), std::string("<r><a>z</a></r>"));
    CHECK_EQ(rep.errors(), std::size_t(0));
    CHECK_EQ(patched("<r><a>x</a><!--c--></r>", "<add sel='/r/a/text()'>y</add><add sel='/r/comment()'>d</add>"), std::string("<r><a>xy</a><!--cd--></r>"));
    CHECK_EQ(patched("<r a='1'/>", "<add sel='/r/@a'>2</add>"), std::string("<r a=\"12\"/>"));
    // the last text of an op counts; CDATA in an op does not
    CHECK_EQ(patched("<r a='1' b='1'/>", "<replace sel='/r/@a'>x<!--c-->y</replace><replace sel='/r/@b'><![CDATA[z]]></replace>", &rep), std::string("<r a=\"y\" b=\"1\"/>"));
    CHECK(rep.ops[1].status == x4::OpStatus::Invalid);
    CHECK_EQ(patched("<r a='1'/>", "<replace sel='/r/@a'> </replace>"), std::string("<r a=\" \"/>"));
    CHECK_EQ(patched("<r a='1'><b>x</b></r>", "<replace sel='/r/@a'>\n</replace><add sel='/r/b'>\n</add>"), std::string("<r a=\"&#10;\"><b>x\n</b></r>"));
    // a type without "@" says nothing to the game
    CHECK_EQ(patched("<r/>", "<add sel='/r' type='node'><a/></add>"), std::string("<r><a/></r>"));
}

TEST(patch_refuses_what_the_game_refuses) {
    x4::PatchReport rep;
    // text by an element, an element by text, CDATA selected
    CHECK_EQ(patched("<r><a>x</a><b/><c><![CDATA[x]]></c></r>",
                     "<replace sel='/r/a/text()'><n/></replace><replace sel='/r/b'>t</replace><replace sel='/r/c/text()'>t</replace><remove sel='/r/c/text()'/>", &rep),
             std::string("<r><a>x</a><b/><c><![CDATA[x]]></c></r>"));
    CHECK_EQ(rep.count(x4::OpStatus::Invalid), std::size_t(4));
    // each part by itself: the element goes in, the text beside it does not
    CHECK_EQ(patched("<r><b/></r>", "<replace sel='/r/b'>t<n/></replace>", &rep), std::string("<r><n/></r>"));
    CHECK(rep.ops[0].status == x4::OpStatus::Applied && !rep.ops[0].message.empty());
}

TEST(patch_reads_a_replaced_text_twice) {
    auto text = [](const std::string& value) { return patched("<r>x</r>", "<replace sel='/r/text()'>" + value + "</replace>"); };
    CHECK_EQ(text("A &amp; B"), std::string("<r>A  B</r>"));
    CHECK_EQ(text("&amp;amp;&amp;#65;&amp;#xe4;&amp;lt;"), std::string("<r>&amp;A\xc3\xa4&lt;</r>"));
    CHECK_EQ(text("a&amp;foo;b"), std::string("<r>ab</r>"));
}

TEST(patch_selectors_as_the_game_reads_them) {
    auto hit = [](const std::string& sel) {
        x4::PatchReport rep;
        patched("<r><a id='x or.y'/><a id='2' n='1'/><b xsi:t='1'/></r>", "<add sel=\"" + sel + "\" type='@hit'>1</add>", &rep);
        return rep.ops[0].status;
    };
    using enum x4::OpStatus;
    // operators end by themselves, and nothing changes within a literal
    for (auto sel : {"//a[@id='x or.y' or.='q']", "//a[@id='2'and@n='1']", "//a[@id='9'or@n='1']", "//a[@n=1 and2=2]", "//a[position()mod2=0]", "(//a)[1]", "//a[2]/self::a",
                     "//a[@id='2']/../b", "/r/a[following-sibling::a]", "/r/b[not(@id)]"})
        CHECK(hit(sel) == Applied);
    // a path that does not begin at the root finds nothing
    for (auto sel : {"r", "r/b", "./r/b", "(r/b)[1]"}) CHECK(hit(sel) == NotFound);
    CHECK(hit("//b[@xsi:t='1']") == Invalid);
    x4::PatchReport rep;
    patched("<r><a/></r>", "<add sel='/r' if='r/a'><b/></add><add sel='/r' if='not(r/a)'><b/></add>", &rep);
    CHECK(rep.ops[0].status == SkippedByIf && rep.ops[1].status == Applied);
}

TEST(diff_writes_only_what_the_game_applies) {
    auto same = [](const std::string& a, const std::string& b, const char* ops = nullptr) {
        CHECK_EQ(trip(a, b), flat(read(b)->document_element()));
        if (ops) {
            std::string kinds;
            for (auto op : x4::make_diff(*read(a), *read(b)).diff->document_element().children()) kinds += std::string(op.name()) + " " + op.attribute("sel").value() + ";";
            CHECK_EQ(kinds, std::string(ops));
        }
    };
    same("<r><a t='x'/></r>", "<r><a t=' '/></r>", "replace /r/a/@t;");           // spaces as they are, not as CDATA
    same("<r><a t='x'/></r>", "<r><a t='&#10;'/></r>", "replace /r/a;");          // a line break alone would be layout
    same("<r><a t='x'/></r>", "<r><a t='a&#13;b'/></r>", "replace /r/a;");
    same("<r><a>x</a></r>", "<r><a>A &amp; B</a></r>", "replace /r/a;");          // the game would lose the "&"
    same("<r><a>x<!--c-->\n</a></r>", "<r><a>y</a></r>", "replace /r/a;");        // the line break is a second text() to it
    same("<r>x</r>", "<r>A &amp; B</r>", "remove /r/text();add /r;");
    same("<r><a><![CDATA[x]]></a></r>", "<r><a>y</a></r>", "replace /r/a;");
    same("<r><a>stray<b/></a></r>", "<r><a/></r>", "replace /r/a;");
    same("<r><a x:t='1'/></r>", "<r><a x:t='2'/></r>", "replace /r/a;");
    same("<r x:t='1' a='1'/>", "<r a='1'/>", "remove /r/@*[name()='x:t'];");      // the Star Wars mod's roots have no xsi:...
    same("<r><x:a t='1'/><b/></r>", "<r><x:a t='2'/><b/></r>", "replace /r/*[name()='x:a']/@t;");
    CHECK(throws("<r a='1'/>", "<r a=''/>") && throws("<r><![CDATA[x]]></r>", "<r>y</r>"));
}

// Trees and changes at random, always the same ones: the patch must turn one into the other, also written and read again.
// (make_diff compares by itself; the comparison here does not go through its code)
TEST(diff_of_random_trees_gives_the_other_tree) {
    std::mt19937 rng(20260101);
    auto pick = [&](std::size_t n) { return static_cast<std::size_t>(rng() % n); };
    const std::vector<std::string> names = {"a", "b", "do_if", "ware"}, attributes = {"id", "name", "x", "value"},
                                   values = {"1", "2", "3", "x", "", " ", "it's", "say \"x\"", "both ' \"", "\xc3\xa4\xe2\x82\xac", "A & B", "&lt;", "<t>", "tab\tnl\n.", "]]>", "\n", " v "};
    std::function<void(pugi::xml_node, int)> fill = [&](pugi::xml_node n, int depth) {
        for (auto& a : attributes)
            if (pick(3) == 0) n.append_attribute(a.c_str()).set_value(values[pick(values.size())].c_str());
        if (depth && pick(4)) {
            for (auto k = pick(5); k-- > 0;) {
                if (pick(9) == 0) n.append_child(pugi::node_comment).set_value("c");
                else if (pick(12) == 0) n.append_child(pick(3) ? pugi::node_pcdata : pugi::node_cdata).set_value(values[pick(values.size() - 3)].c_str());
                else fill(n.append_child(names[pick(names.size())].c_str()), depth - 1);
            }
        } else if (pick(2)) {
            n.append_child(pick(6) ? pugi::node_pcdata : pugi::node_cdata).set_value(values[pick(values.size() - 3)].c_str());
        }
    };
    auto any = [&](pugi::xml_document& d) {
        std::vector<pugi::xml_node> all;
        for (auto& x : d.select_nodes("//*[parent::*]")) all.push_back(x.node());
        return all.empty() ? pugi::xml_node() : all[pick(all.size())];
    };
    auto change = [&](pugi::xml_document& d) {
        auto n = any(d);
        if (!n) return fill(d.document_element().append_child("a"), 1);
        switch (pick(7)) {
            case 0: n.parent().remove_child(n); break;
            case 1: fill(n.parent().insert_child_before(names[pick(names.size())].c_str(), n), 1); break;
            case 2: n.parent().insert_copy_after(n, n); break;  // one more of the same
            case 3: if (auto m = n.parent().last_child(); m != n) n.parent().insert_move_before(n, m); break;
            case 4: n.remove_children(); break;
            case 5: if (!n.first_child()) n.append_child(pugi::node_pcdata).set_value(values[pick(values.size() - 3)].c_str()); break;
            default: {
                auto& name = attributes[pick(attributes.size())];
                if (auto a = n.attribute(name.c_str()); a && pick(3) == 0) n.remove_attribute(a);
                else (a ? a : n.append_attribute(name.c_str())).set_value(values[pick(values.size())].c_str());
            }
        }
    };
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::getenv("X4KIT_LONG") ? 600'000 : 1200);
    const int rounds = std::getenv("X4KIT_LONG") ? 2'000'000 : 1500;
    int failed = 0;
    for (int round = 0; round < rounds && failed < 5 && std::chrono::steady_clock::now() < until; ++round) {
        pugi::xml_document made;
        auto root = made.append_child("r");
        for (auto k = 1 + pick(round % 50 ? 6 : 90); k-- > 0;) fill(root.append_child(names[pick(names.size())].c_str()), 3);
        auto a = read(x4::to_string(made));
        auto b = x4::clone(*a);
        for (auto k = 1 + pick(6); k-- > 0;) change(*b);
        x4::DiffOptions o;
        o.pair_in_place = pick(2);
        o.short_selectors = pick(2);
        if (pick(4) == 0) o.replace_threshold = 1 + pick(4);
        std::string why;
        try {
            auto text = x4::to_string(*x4::make_diff(*a, *b, o).diff);
            auto now = x4::clone(*a);
            auto rep = x4::apply_diff(*now, read(text)->document_element());
            if (rep.errors() || rep.count(x4::OpStatus::Applied) != rep.ops.size() || !x4::xml_equal(*now, *b, &why)) why += " / patch: " + text;
            if (auto f = x4::xml_fault(text); !f.empty()) why = f;
        } catch (const std::exception& e) {
            why = e.what();
        }
        if (why.empty()) continue;
        ++failed;
        std::cerr << "round " << round << ": " << why << "\n  from " << flat(*a) << "\n  to   " << flat(*b) << "\n";
    }
    CHECK_EQ(failed, 0);
}
