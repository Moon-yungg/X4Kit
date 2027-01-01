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

TEST(diff_unkeyed_siblings_use_unique_attributes) {
    // no key attribute, but @v tells them apart: no positions, as a modder would write it
    auto r = diff("<cue><actions><a v='1'/><a v='2'/><a v='3'/></actions></cue>",
                  "<cue><actions><a v='1'/><a v='2b'/><a v='3'/><a v='4'/></actions></cue>");
    CHECK_EQ(ops(r), std::string("remove /cue/actions/a[@v='2']\n"
                                 "add /cue/actions/a[@v='1'] pos=after\n"
                                 "add /cue/actions\n"));
    CHECK_EQ(r.positional_steps, std::size_t(0));
}

TEST(diff_md_actions_use_attribute_combinations) {
    // set_value is repeated with the same @name: the pair name+exact is unique, a single attribute is not
    // (unkeyed elements are matched by content, so a changed one is a remove + add; removals show the selectors)
    auto r = diff(R"~(<mdscript name="m"><cues><cue name="Start"><actions>
        <set_value name="$a" exact="1"/><set_value name="$a" exact="2"/><set_value name="$b" exact="2"/>
        <do_elseif value="$x == 1"/><do_elseif value="$x == 2"/>
      </actions></cue></cues></mdscript>)~",
                  R"~(<mdscript name="m"><cues><cue name="Start"><actions>
        <set_value name="$a" exact="1"/><set_value name="$b" exact="2"/>
        <do_elseif value="$x == 1"/>
      </actions></cue></cues></mdscript>)~");
    CHECK_EQ(ops(r), std::string(
        "remove /mdscript/cues/cue[@name='Start']/actions/set_value[@name='$a'][@exact='2']\n"
        "remove /mdscript/cues/cue[@name='Start']/actions/do_elseif[@value='$x == 2']\n"));
}

TEST(diff_identical_siblings_are_named_from_a_neighbour) {
    // <item/> twice: nothing on them differs, so the step counts from a neighbour that has a unique attribute
    auto r = diff("<g><info><item name='a'/><item/><item name='b'/><item/></info></g>",
                  "<g><info><item name='a'/><item name='b'/><item/></info></g>");
    CHECK_EQ(ops(r), std::string("remove /g/info/item[@name='a']/following-sibling::item[1]\n"));
    CHECK_EQ(r.positional_steps, std::size_t(0));
    CHECK_EQ(r.relative_steps, std::size_t(1));
    auto r2 = diff("<g><item/><item/><item name='b'/></g>", "<g><item/><item name='b'/></g>");
    CHECK_EQ(ops(r2), std::string("remove /g/item[@name='b']/preceding-sibling::item[1]\n"));
    auto r3 = diff("<g><item/><item/><item/></g>", "<g><item/><item/></g>");
    CHECK_EQ(ops(r3), std::string("remove /g/item[3]\n"));  // nothing to anchor on: a position remains
    CHECK_EQ(r3.positional_steps, std::size_t(1));
}

TEST(diff_insertion_anchors_on_the_steadier_neighbour) {
    // the preceding <a/> is only named relatively; `before` the single <b> needs no position at all
    auto r = diff("<x><a/><a/><b k='1'/></x>", "<x><a/><a/><n/><b k='1'/></x>");
    CHECK_EQ(ops(r), std::string("add /x/b pos=before\n"));
    // a tie keeps `after` the preceding sibling
    auto r2 = diff("<x><a i='1'/><a i='2'/></x>", "<x><a i='1'/><n/><a i='2'/></x>");
    CHECK_EQ(ops(r2), std::string("add /x/a[@i='1'] pos=after\n"));
}

TEST(diff_count_positional_steps) {
    std::size_t rel = 0;
    CHECK_EQ(x4::count_positional_steps("/a/b[2]/c[@n='x[3]']/d[1]", &rel), std::size_t(2));
    CHECK_EQ(x4::count_positional_steps("/a/b[@n='x']/following-sibling::c[1]/d", &rel), std::size_t(0));
    CHECK_EQ(rel, std::size_t(1));
    CHECK_EQ(x4::count_positional_steps("//cue[@name='Q'][not(x[2])]"), std::size_t(0));  // nested predicate
}

TEST(diff_append_new_for_unordered_lists) {
    const char* edited = R"~(<wares>
      <ware id="ice" name="Ice"><price min="5" max="9"/></ware>
      <ware id="energycells" name="Energy Cells"><price min="10" max="22"/></ware>
      <ware id="new1"/>
      <ware id="water" name="Water"><price min="20" max="40"/></ware>
    </wares>)~";
    // default: the moved ware is removed and re-added, the new one anchors on a neighbour
    auto ordered = diff(kBase, edited);
    CHECK(ops(ordered).find("pos=after") != std::string::npos);
    x4::DiffOptions o;
    o.append_new = true;
    auto r = diff(kBase, edited, o);
    CHECK_EQ(ops(r), std::string("add /wares\n"));  // order is no data here: one append, no move
    CHECK_EQ(std::distance(r.diff->document_element().child("add").children().begin(),
                           r.diff->document_element().child("add").children().end()),
             1);
}

TEST(diff_changes_the_first_of_two_with_one_name_in_place) {
    // the game takes the first of a name: moved to the end, the changed one would lose to its twin
    const char* text = "<effects><effect name='a' x='1'><p v='1'/></effect><effect name='b' x='1'><p v='1'/></effect><effect name='b' x='1'><p v='1'/></effect><effect name='c' x='1'><p v='1'/></effect><effect name='d' x='1'><p v='1'/></effect></effects>";
    auto from = x4::parse_xml(text, "a"), to = x4::parse_xml(text, "b");
    to->select_node("//effect[2]/p/@v").attribute().set_value("7");
    x4::DiffOptions o;
    o.append_new = true;
    o.unordered_lists = {"/effects/effect"};
    const auto diff = x4::make_diff(*from, *to, o);
    CHECK(!diff.diff->select_node("//remove"));
    x4::apply_diff(*from, diff.diff->document_element());
    CHECK_EQ(std::string(from->select_node("//effect[@name='b'][1]/p/@v").attribute().value()), std::string("7"));
    CHECK_EQ(std::string(from->select_node("//effect[@name='b'][2]/p/@v").attribute().value()), std::string("1"));
    CHECK_EQ(diff.ops, std::size_t(1));
}

TEST(diff_append_new_keeps_other_lists_ordered) {
    x4::DiffOptions o;
    o.append_new = true;
    // not a listed parent: anchored insert as without the flag
    auto r = diff("<cue><actions><a v='1'/><a v='2'/></actions></cue>",
                  "<cue><actions><a v='1'/><a v='n'/><a v='2'/></actions></cue>", o);
    CHECK_EQ(ops(r), std::string("add /cue/actions/a[@v='1'] pos=after\n"));
    // a listed parent's other children keep their order: <wares> starts with <production>
    auto r2 = diff("<wares><production><m id='1'/></production><ware id='a'/><ware id='b'/><x i='1'/><x i='2'/></wares>",
                   "<wares><production><m id='1'/></production><ware id='n'/><x i='1'/><ware id='b'/><x i='n'/><ware id='a'/><x i='2'/></wares>", o);
    CHECK_EQ(ops(r2), std::string("add /wares/x[@i='1'] pos=after\nadd /wares\n"));
    auto r2b = diff("<wares><a/><ware id='a'/></wares>", "<wares><n/><a/><ware id='a'/><ware id='n'/></wares>", o);
    CHECK_EQ(ops(r2b), std::string("add /wares pos=prepend\nadd /wares\n"));
    // a custom list
    o.unordered_lists = {"/cue/actions/a"};
    auto r3 = diff("<cue><actions><a v='1'/><a v='2'/></actions></cue>",
                   "<cue><actions><a v='2'/><a v='n'/><a v='1'/></actions></cue>", o);
    CHECK_EQ(ops(r3), std::string("add /cue/actions\n"));
}

TEST(diff_text_changes) {
    auto r = diff("<l><t id='1'>Hello</t><t id='2'>Bye</t><t id='3'/></l>",
                  "<l><t id='1'>Hallo</t><t id='2'/><t id='3'>New</t></l>");
    CHECK_EQ(ops(r), std::string("replace /l/t[@id='1']/text()\n"
                                 "remove /l/t[@id='2']/text()\n"
                                 "add /l/t[@id='3']\n"));
}

// the game ignores a patch that sets an attribute to nothing, and clears an element's children with its text
TEST(diff_never_writes_what_the_game_ignores) {
    auto r = diff("<a><b id='1' n='x'/><b id='2'/></a>", "<a><b id='1' n=''/><b id='2' m=''/></a>");
    CHECK_EQ(ops(r), std::string("replace /a/b[@id='1']\nreplace /a/b[@id='2']\n"));
    bool threw = false;
    try {
        diff("<a n='x'><b/></a>", "<a n=''><b/></a>");
    } catch (const x4::Error&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(diff_key_change_is_a_new_entity) {
    // in a list a changed key is another entity
    auto r = diff("<f><faction id='argon'/><faction id='xenon'/></f>", "<f><faction id='antigone'/><faction id='xenon'/></f>");
    CHECK_EQ(ops(r), std::string("remove /f/faction[@id='argon']\nadd /f pos=prepend\n"));
}

TEST(diff_single_element_key_change_is_an_attribute) {
    // seen in the editor: renaming the one <identification name=...> must not remove and re-add it
    auto r = diff("<m><macro name='a'><identification name='Irturi Thoald' race='argon'/></macro></m>",
                  "<m><macro name='a'><identification name='Irturi Testname' race='argon'/></macro></m>");
    CHECK_EQ(ops(r), std::string("replace /m/macro[@name='a']/identification[@name='Irturi Thoald']/@name\n"));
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

TEST(diff_doubled_keys_do_not_cost_the_others) {
    // libraries/mapdefaults.xml: demo entries stand several times, every other macro once
    const char* a = "<d><s macro='demo'><v n='1'/></s><s macro='demo'><v n='2'/></s><s macro='a'><v n='1'/></s>"
                    "<s macro='b'><v n='1'/></s><s macro='c'><v n='1'/></s></d>";
    const char* b = "<d><s macro='demo'><v n='1'/></s><s macro='demo'><v n='2'/></s><s macro='a'><v n='1'/></s>"
                    "<s macro='b'><v n='7'/></s><s macro='c'><v n='1'/></s></d>";
    CHECK_EQ(ops(diff(a, b)), std::string("replace /d/s[@macro='b']/v/@n\n"));
    // a changed doubled entry is still found (the generator checks its own result)
    CHECK(diff(a, "<d><s macro='demo'><v n='1'/></s><s macro='demo'><v n='9'/></s><s macro='a'><v n='1'/></s>"
                  "<s macro='b'><v n='1'/></s><s macro='c'><v n='1'/></s></d>").ops > 0);
}

TEST(diff_ignores_text_beside_elements) {
    // a broken DLC comment leaves " -->" inside a container: not data, so not compared and not patched
    auto r = diff("<m><a/></m>", "<m> --><a/><b/></m>");
    CHECK_EQ(ops(r), std::string("add /m\n"));
    auto r2 = diff("<m><t>x</t></m>", "<m><t>y<i/></t></m>");  // text that becomes container text is dropped
    CHECK_EQ(r2.ops, std::size_t(2));
}

TEST(diff_front_first_puts_leading_entries_in_front) {
    x4::DiffOptions o;
    o.append_new = o.front_first = true;
    o.unordered_lists = {"/icons/icon"};
    auto r = diff("<icons><icon name='ship_*'/><icon name='b'/></icons>",
                  "<icons><icon name='n1'/><icon name='n2'/><icon name='ship_*'/><icon name='m'/><icon name='b'/></icons>", o);
    CHECK_EQ(ops(r), std::string("add /icons pos=prepend\nadd /icons\n"));
    o.front_first = false;
    CHECK_EQ(ops(diff("<icons><icon name='a'/></icons>", "<icons><icon name='n'/><icon name='a'/></icons>", o)), std::string("add /icons\n"));
}
