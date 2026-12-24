#include <string>

#include "check.h"
#include "x4/text.h"
#include "x4/xml.h"

namespace {

// samples shaped like t/0001-l044.xml (game 8.00): references with and without page, comments, escapes, markup
x4::TextDb sample_db() {
    auto doc = x4::parse_xml(std::string_view(R"~(<?xml version="1.0" encoding="utf-8"?>
<language id="44">
  <page id="1001" title="Interface">
    <t id="9">(Storage)None</t>
    <t id="509">$KEY$ \(Left\)(for left Shift or Ctrl key)</t>
    <t id="512">($INPUTAXIS$) \(\053\)(default)</t>
    <t id="5802">Planned Amount of {20201, 1501}</t>
    <t id="12722">marked with a \033[menu_recommended] symbol</t>
    <t id="4501">Your Ship\n\(%d($PLANNED$) of %d($CAP$)\)</t>
    <t id="97">(custom action)Improve to: $RELATION$(i.e.: Neutral (-9))</t>
    <t id="11705">Ejection \'si possible\)</t>
    <t id="40000">(open comment）text</t>
  </page>
  <page id="20201" voice="yes">
    <t id="1501">Hull Parts</t>
    <t id="1502">{,1501} and {20101,10101}</t>
  </page>
  <page id="20101" voice="yes">
    <t id="10101">(Argon Fighter)Elite {20101,10102}</t>
    <t id="10102">Vanguard</t>
    <t id="2001">{,3001} {1}{2} {8}</t>
    <t id="3001">Pay</t>
  </page>
  <page id="1"><t id="1">loop {1,2}</t><t id="2">back {1,1}</t></page>
  <page id="2"><t id="1">see {,2}</t><t id="2">not me</t></page>
</language>
)~"), "sample");
    x4::TextDb db;
    db.add(*doc);
    return db;
}

}  // namespace

TEST(text_load_and_lookup) {
    auto db = sample_db();
    CHECK_EQ(db.language(), 44);
    CHECK_EQ(db.size(), std::size_t(19));
    CHECK(db.raw({1001, 9}) != nullptr);
    CHECK_EQ(*db.raw({1001, 9}), std::string("(Storage)None"));
    CHECK(db.raw({1001, 10}) == nullptr);
    CHECK_EQ(x4::TextDb::path_for(49), std::string("t/0001-l049.xml"));
    CHECK_EQ(x4::TextDb::path_for(7), std::string("t/0001-l007.xml"));
    CHECK_THROWS(x4::TextDb::path_for(1000));
}

TEST(text_resolve_references_comments_escapes) {
    auto db = sample_db();
    CHECK_EQ(x4::text(db, {1001, 9}), std::string("None"));
    CHECK_EQ(x4::text(db, {1001, 509}), std::string("$KEY$ (Left)"));
    CHECK_EQ(x4::text(db, {1001, 512}), std::string(" (+)"));
    CHECK_EQ(x4::text(db, {1001, 5802}), std::string("Planned Amount of Hull Parts"));  // space after the comma
    CHECK_EQ(x4::text(db, {1001, 12722}), std::string("marked with a \x1b[menu_recommended] symbol"));
    CHECK_EQ(x4::text(db, {1001, 4501}), std::string("Your Ship\n(%d of %d)"));
    CHECK_EQ(x4::text(db, {1001, 97}), std::string("Improve to: $RELATION$"));  // nested comment parens
    CHECK_EQ(x4::text(db, {1001, 11705}), std::string("Ejection 'si possible)"));
    // an unmatched '(' (closed by a full-width paren in the Chinese file) takes the rest of the text with it, as in the game
    CHECK_EQ(x4::text(db, {1001, 40000}), std::string());
    // {,id} takes the page of the text it is in, also inside a referenced text
    CHECK_EQ(x4::text(db, {20201, 1502}), std::string("Hull Parts and Elite Vanguard"));
    // only in spoken lines: elsewhere the game leaves it as written and warns in its log
    CHECK_EQ(x4::text(db, {2, 1}), std::string("see {,2}"));
    // {1} {8}: placeholders, not references
    CHECK_EQ(x4::text(db, {20101, 2001}), std::string("Pay {1}{2} {8}"));
    // a value from game data (wares.xml name="{20101,10101}") has no page context
    CHECK_EQ(x4::resolve_text(db, "{20101,10101}"), std::string("Elite Vanguard"));
    CHECK_EQ(x4::resolve_text(db, "{,10101}"), std::string("{,10101}"));
}

TEST(text_missing_and_fallback) {
    auto db = sample_db();
    CHECK_EQ(x4::text(db, {5, 6}), std::string("=ReadText5-6="));
    CHECK_EQ(x4::resolve_text(db, "a {5,6} b"), std::string("a =ReadText5-6= b"));
    auto de_doc = x4::parse_xml(std::string_view(
        R"(<language id="49"><page id="20101"><t id="10102">Vorhut</t></page></language>)"), "de");
    x4::TextDb de;
    de.add(*de_doc);
    x4::ResolveOptions opt;
    opt.fallback = &db;
    // the English text is taken, but its references still prefer German
    CHECK_EQ(x4::text(de, {20101, 10101}, opt), std::string("Elite Vorhut"));
    CHECK_EQ(x4::text(de, {20101, 10101}), std::string("=ReadText20101-10101="));
}

TEST(text_parse_ref) {
    auto r = x4::parse_text_ref("{20101,10101}");
    CHECK(r && r->page == 20101 && r->id == 10101);
    CHECK(x4::parse_text_ref("{1001, 9092}").has_value());
    CHECK(!x4::parse_text_ref("{,5}"));
    CHECK(!x4::parse_text_ref("{1}"));
    CHECK(!x4::parse_text_ref("{1,2} x"));
    CHECK(!x4::parse_text_ref("{99999999999,1}"));
    CHECK(!x4::parse_text_ref("{-1,2}"));
}

TEST(text_hostile_input) {
    auto db = sample_db();
    // a cycle stops at the depth limit and leaves the reference as written
    auto s = x4::text(db, {1, 1});
    CHECK(s.starts_with("loop back loop back"));
    CHECK(s.ends_with("{1,2}") || s.ends_with("{1,1}"));
    // a reference bomb: each level doubles; the length limit holds
    std::string bomb = R"(<language id="1"><page id="7">)";
    for (int i = 0; i < 40; ++i)
        bomb += "<t id=\"" + std::to_string(i) + "\">{7," + std::to_string(i + 1) + "}{7," + std::to_string(i + 1) +
                "}xxxxxxxx</t>";
    bomb += "</page></language>";
    x4::TextDb b;
    b.add(*x4::parse_xml(std::string_view(bomb), "bomb"));
    x4::ResolveOptions opt;
    opt.max_depth = 40;
    opt.max_length = 4096;
    CHECK(x4::text(b, {7, 0}, opt).size() <= 4096);
    // the cut never splits a UTF-8 sequence
    opt.max_length = 2;
    CHECK_EQ(x4::resolve_text(db, "aä", 0, opt), std::string("a"));
    // dangling escapes, braces and parens
    CHECK_EQ(x4::resolve_text(db, "x\\"), std::string("x\\"));
    CHECK_EQ(x4::resolve_text(db, "{"), std::string("{"));
    CHECK_EQ(x4::resolve_text(db, "{1,"), std::string("{1,"));
    CHECK_EQ(x4::resolve_text(db, "a)b("), std::string("ab"));
    CHECK_EQ(x4::resolve_text(db, "a(b\\)c"), std::string("a"));
    CHECK_EQ(x4::resolve_text(db, "\\000z"), std::string("z"));
    // octal takes every octal digit and keeps the low byte; a line break of the file is a space
    CHECK_EQ(x4::resolve_text(db, "\\53\\0061\\1101"), std::string("+1A"));
    CHECK_EQ(x4::resolve_text(db, "a\nb\\nc\\td"), std::string("a b\nc\td"));
    // bad ids are skipped, not trusted; a wrong root is an error
    x4::TextDb bad;
    bad.add(*x4::parse_xml(std::string_view(
        R"(<language><page id="x"><t id="1">a</t></page><page id="2"><t id="99999999999">b</t><t>c</t></page></language>)"),
        "bad"));
    CHECK_EQ(bad.size(), std::size_t(0));
    CHECK_EQ(bad.skipped(), std::size_t(3));
    x4::TextDb wrong;
    CHECK_THROWS(wrong.add(*x4::parse_xml(std::string_view("<wares/>"), "w")));
}

TEST(text_later_page_wins) {
    // pages appended by an extension (a whole t file at the base path) come after the base's
    auto doc = x4::parse_xml(std::string_view(
        R"(<language id="44"><page id="3"><t id="1">old</t><t id="2">keep</t></page><page id="3"><t id="1">new</t></page></language>)"),
        "dup");
    x4::TextDb db;
    db.add(*doc);
    CHECK_EQ(*db.raw({3, 1}), std::string("new"));
    CHECK_EQ(*db.raw({3, 2}), std::string("keep"));
}

TEST(text_gender_forms) {
    x4::TextDb db;
    auto say = [&](const char* raw, bool female = false, bool forms = true) {
        x4::ResolveOptions opt;
        opt.female = female;
        opt.gender_forms = forms;
        return x4::resolve_text(db, raw, 0, opt);
    };
    CHECK_EQ(say("[mp:Herold|fp:Heroldin] der K."), std::string("Herold der K."));
    CHECK_EQ(say("[mp:Herold|fp:Heroldin] der K.", true), std::string("Heroldin der K."));
    CHECK_EQ(say("[fp:assistante|mp:assistant]"), std::string("assistant"));  // French writes either order
    CHECK_EQ(say("[mp:ms:tous|mp:fs:tous|fp:ms:tous|fp:fs:toutes]", true), std::string("toutes"));
    CHECK_EQ(say("[mt:Flotten\\-chef|ft:x\\]y]", true), std::string("x]y"));
    CHECK_EQ(say("[mp:a|fp:b]", false, false), std::string("[mp:a|fp:b]"));
    // other brackets are text
    for (auto* plain : {"[WIP] x", "[mp:a", "[mp:a|b]", "[]", "[", "[m", "[mp:", "[NT-65421]"}) {
        CHECK_EQ(say(plain), std::string(plain));
        CHECK(!x4::has_gender_forms(plain));
    }
    CHECK(x4::has_gender_forms("[x] [ms:a|fs:b]"));
}

TEST(text_without_markup) {
    CHECK_EQ(x4::plain_text("\x1b#989db6ec#IX-4 Cannon\x1bX \x1b#FFFF0000#R\x1bX"), std::string("IX-4 Cannon R"));
    CHECK_EQ(x4::plain_text("\x1bU[XXL]\x1bX a \x1b[menu_recommended]b"), std::string("[XXL] a b"));
    for (std::string s : {"#ff0000# [x]", ""}) CHECK_EQ(x4::plain_text(s), s);  // no ESC: text
    CHECK_EQ(x4::plain_text("\x1b[open"), std::string("[open"));
    CHECK_EQ(x4::plain_text("\x1b#zz#a\x1b"), std::string("#zz#a"));
}

TEST(text_folded) {
    CHECK_EQ(x4::folded("Station ARG_07"), std::string("station arg_07"));
    CHECK_EQ(x4::folded("\u00dcBER\u00c9 \u00d7 \u00df"), std::string("\u00fcber\u00e9 \u00d7 \u00df"));
    CHECK_EQ(x4::folded("\u041a\u041e\u0420\u0410\u0411\u041b\u042c \u0401 \u0407 \u0490"), std::string("\u043a\u043e\u0440\u0430\u0431\u043b\u044c \u0451 \u0457 \u0491"));
    CHECK_EQ(x4::folded("\u0130stasyon Y\u0131\u011e\u0131n"), x4::folded("istasyon yi\u011fin"));
    CHECK_EQ(x4::folded("\u0141\u00d3D\u0179 \u017bUK \u010cE\u0160TINA"), std::string("\u0142\u00f3d\u017a \u017cuk \u010de\u0161tina"));
    CHECK_EQ(x4::folded("Kamera\u00adansicht"), std::string("kameraansicht"));
    for (std::string s : {"\u8239\u5929", "\xc3", "\xd0", "\xc3(", "\xff\xfe", "\xe2\x82"}) CHECK_EQ(x4::folded(s), s);  // others and broken bytes stay
}
