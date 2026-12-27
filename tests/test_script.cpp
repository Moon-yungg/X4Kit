// scripts: the names in a text however broken, its elements, one change of them, the index of who names what, new scripts
#include <fstream>

#include "check.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/script.h"
#include "x4/xml_diff.h"

namespace {

const char* kStory = R"~(<mdscript name="Story_Test"><cues>
  <cue name="Start">
    <conditions><event_cue_signalled cue="md.Setup.Start"/></conditions>
    <actions>
      <set_value name="$Ware" exact="ware.energy"/>
      <do_if value="$Ware == ware.energy"><signal_cue cue="Next"/></do_if>
      <do_elseif value="$B"><debug_text text="{100,1}"/></do_elseif>
      <debug_text text="'faction.argon ' + faction.argon.name + Start.$Ware + md.Story_Test.Start.state" comment="ware.energy"/>
    </actions>
    <cues>
      <cue name="Next"><conditions><event_cue_signalled/></conditions><actions><signal_cue cue="Start"/></actions></cue>
    </cues>
  </cue>
  <library name="Lib"/>
</cues></mdscript>)~";

const char* kSchema = R"~(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
<xs:simpleType name="flag"><xs:restriction base="xs:string"><xs:enumeration value="true"/><xs:enumeration value="false"/></xs:restriction></xs:simpleType>
<xs:simpleType name="expression"><xs:restriction base="xs:string"/></xs:simpleType>
<xs:simpleType name="part"><xs:restriction base="xs:string"><xs:enumeration value="ammo"/><xs:enumeration value="units"/></xs:restriction></xs:simpleType>
<xs:simpleType name="parts"><xs:list itemType="part"/></xs:simpleType>
<xs:simpleType name="faction"><xs:annotation><xs:documentation>  A
  faction </xs:documentation></xs:annotation><xs:union memberTypes="expression"><xs:simpleType><xs:restriction base="xs:string"><xs:enumeration value="faction.argon"><xs:annotation><xs:documentation>Argon</xs:documentation></xs:annotation></xs:enumeration></xs:restriction></xs:simpleType></xs:union></xs:simpleType>
<xs:group name="actions"><xs:choice>
  <xs:element name="set_value"><xs:complexType><xs:attribute name="name" use="required"/><xs:attribute name="exact" type="faction"/><xs:attribute name="operation"/><xs:attribute name="comment"/></xs:complexType></xs:element>
  <xs:element name="debug_text"><xs:annotation><xs:documentation>Writes a line</xs:documentation></xs:annotation><xs:complexType><xs:attribute name="text" use="required"/><xs:attribute name="filter"/><xs:attribute name="comment"/></xs:complexType></xs:element>
  <xs:element name="signal_cue"><xs:complexType><xs:attribute name="cue" use="required"/></xs:complexType></xs:element>
  <xs:sequence><xs:element name="do_if" type="block"/><xs:element name="do_elseif" type="block" minOccurs="0" maxOccurs="unbounded"/><xs:element name="do_else" type="block" minOccurs="0"/></xs:sequence>
</xs:choice></xs:group>
<xs:complexType name="block"><xs:choice minOccurs="0" maxOccurs="unbounded"><xs:group ref="actions"/></xs:choice><xs:attribute name="value"/></xs:complexType>
<xs:complexType name="cue"><xs:sequence>
  <xs:element name="conditions" minOccurs="0"><xs:complexType><xs:choice maxOccurs="unbounded"><xs:element name="event_cue_signalled"><xs:complexType><xs:attribute name="cue"/></xs:complexType></xs:element>
    <xs:element name="event_game_loaded"/><xs:element name="check_value"><xs:complexType><xs:attribute name="value"/></xs:complexType></xs:element></xs:choice></xs:complexType></xs:element>
  <xs:element name="actions" minOccurs="0"><xs:complexType><xs:choice maxOccurs="unbounded"><xs:group ref="actions"/></xs:choice></xs:complexType></xs:element>
  <xs:element name="cues" type="cues" minOccurs="0"/></xs:sequence>
  <xs:attribute name="name" use="required"/><xs:attribute name="instantiate" type="flag"/><xs:attribute name="checkinterval"/><xs:attribute name="parts" type="parts"/></xs:complexType>
<xs:complexType name="cues"><xs:choice maxOccurs="unbounded"><xs:element name="cue" type="cue"/><xs:element name="library" type="cue"/></xs:choice></xs:complexType>
<xs:element name="mdscript"><xs:complexType><xs:sequence><xs:element name="cues" type="cues"/></xs:sequence><xs:attribute name="name"/></xs:complexType></xs:element>
</xs:schema>)~";

const char* kAiSchema = R"~(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
<xs:group name="actions"><xs:sequence><xs:choice minOccurs="0" maxOccurs="unbounded">
  <xs:element name="set_value"><xs:complexType><xs:attribute name="name" use="required"/></xs:complexType></xs:element>
  <xs:element name="debug_text"><xs:complexType><xs:attribute name="text"/><xs:attribute name="chance"/></xs:complexType></xs:element>
  <xs:element name="wait"><xs:complexType><xs:attribute name="exact"/><xs:attribute name="sinceversion"/></xs:complexType></xs:element>
  <xs:element name="run_script"><xs:complexType><xs:attribute name="name" use="required"/><xs:attribute name="sinceversion"/></xs:complexType></xs:element>
  <xs:element name="label"><xs:complexType><xs:attribute name="name" use="required"/></xs:complexType></xs:element>
  <xs:element name="resume"><xs:complexType><xs:attribute name="label"/></xs:complexType></xs:element>
  <xs:element name="do_if"><xs:complexType><xs:group ref="actions"/><xs:attribute name="value"/></xs:complexType></xs:element>
</xs:choice></xs:sequence></xs:group>
<xs:complexType name="part"><xs:group ref="actions"/><xs:attribute name="name"/><xs:attribute name="ref"/></xs:complexType>
<xs:complexType name="handler"><xs:sequence><xs:element name="conditions" minOccurs="0"><xs:complexType><xs:choice maxOccurs="unbounded"><xs:element name="event_object_attacked"><xs:complexType><xs:attribute name="object" use="required"/></xs:complexType></xs:element></xs:choice></xs:complexType></xs:element>
  <xs:element name="actions" type="part" minOccurs="0"/></xs:sequence><xs:attribute name="ref"/><xs:attribute name="name"/><xs:attribute name="consume"/></xs:complexType>
<xs:complexType name="params"><xs:sequence><xs:element name="param" minOccurs="0" maxOccurs="unbounded"><xs:complexType><xs:sequence><xs:element name="patch" minOccurs="0"><xs:complexType><xs:attribute name="value"/><xs:attribute name="sinceversion"/></xs:complexType></xs:element></xs:sequence>
  <xs:attribute name="name" use="required"/><xs:attribute name="default"/><xs:attribute name="comment"/></xs:complexType></xs:element></xs:sequence></xs:complexType>
<xs:element name="aiscript"><xs:complexType><xs:sequence>
  <xs:choice minOccurs="0"><xs:element name="order"><xs:complexType><xs:sequence><xs:element name="params" type="params" minOccurs="0"/></xs:sequence><xs:attribute name="id" use="required"/></xs:complexType></xs:element><xs:element name="params" type="params"/></xs:choice>
  <xs:element name="interrupts" minOccurs="0"><xs:complexType><xs:sequence><xs:element name="library" minOccurs="0"><xs:complexType><xs:choice minOccurs="0" maxOccurs="unbounded"><xs:element name="handler" type="handler"/><xs:element name="actions" type="part"/></xs:choice></xs:complexType></xs:element>
    <xs:element name="handler" type="handler" minOccurs="0" maxOccurs="unbounded"/></xs:sequence></xs:complexType></xs:element>
  <xs:element name="init" type="part" minOccurs="0"/>
  <xs:element name="attention" minOccurs="0" maxOccurs="unbounded"><xs:complexType><xs:sequence><xs:element name="actions" type="part"/></xs:sequence><xs:attribute name="min" use="required"/></xs:complexType></xs:element>
</xs:sequence><xs:attribute name="name" use="required"/><xs:attribute name="version"/></xs:complexType></xs:element>
</xs:schema>)~";
const char* kFly = "aiscripts/order.fly.xml";
const char* kFlyText = R"~(<aiscript name="order.fly" version="4">
  <order id="Fly"><params><param name="to" default="null"/></params></order>
  <interrupts><library><handler name="Shared"><conditions><event_object_attacked object="this"/></conditions></handler></library><handler ref="Shared"/></interrupts>
  <attention min="unknown"><actions><label name="start"/><wait exact="1s"/><do_if value="$to"><run_script name="'order.get'"/></do_if><resume label="start"/></actions></attention>
</aiscript>)~";

struct World {
    std::filesystem::path root;
    std::shared_ptr<const x4::GameFs> game, base;
    World() {
        root = std::filesystem::temp_directory_path() / ("x4kit-script-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        put("version.dat", "800");
        std::vector<x4::CatalogInput> in;
        auto add = [&](const char* path, const char* text) {
            auto src = "src/" + std::to_string(in.size());
            put(src, text);
            in.push_back({path, root / src});
        };
        add("md/story_test.xml", kStory);
        add("md/setup.xml", "<mdscript name='Setup'><cues><cue name='Start'><actions><loadout ref='big_guns'/><people ref='crew'/><drop ref='loot'/><person role='pilot'/><other ref='no_guns'/></actions></cue></cues></mdscript>");
        add("aiscripts/order.get.xml", "<aiscript name='order.get'><attention><actions><find ware='ware.energy' job=\"'argon_job'\"/></actions></attention></aiscript>");
        add("t/0001-l044.xml", "<language id='44'><page id='100'><t id='1'>Hello</t></page></language>");
        add("libraries/wares.xml", "<wares><ware id='energy' name='Energy' transport='container'/><ware id='sat' name='Satellite' transport='equipment' tags='equipment satellite'><component ref='sat_macro'/></ware></wares>");
        add("libraries/factions.xml", "<factions><faction id='argon' name='Argon'/></factions>");
        add("libraries/jobs.xml", "<jobs><job id='argon_job' name='Argon job'/></jobs>");
        add("libraries/md.xsd", kSchema);
        add("libraries/aiscripts.xsd", kAiSchema);
        add(kFly, kFlyText);
        x4::write_catalog(root / "01.cat", in);
        put("mod/content.xml", "<content id='mod'/>");
        open();
    }
    ~World() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void put(const std::string& path, const std::string& text) const {
        auto file = root / path;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary) << text;
    }
    std::string file(const std::string& path) const {
        std::ifstream in(root / path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    void open() {
        x4::GameFsOptions o;
        o.game = root;
        base = x4::GameFs::open(o);
        o.extension_folders = {root / "mod"};
        game = x4::GameFs::open(o);
    }
    x4::ScriptStore store() const {
        auto texts = [fs = game](int lang) { return std::make_shared<x4::TextDb>(x4::TextDb::load(*fs, lang)); };
        auto missions = std::make_shared<const x4::MissionStore>(game, base, "mod", texts);
        return {missions, game, base, "mod", texts, [](const std::string& macro) { return macro == "sat_macro" ? std::string("satellite") : std::string(); }};
    }
    void save(const x4::EditedFiles& files) {
        x4::write_project_files(*base, root / "mod", files);
        open();
    }
};

const char* const kStoryId = "md/story_test.xml";

std::string error_of(const std::function<void()>& f) {
    try {
        f();
    } catch (const x4::Error& e) {
        return e.what();
    }
    return "";
}

x4::ScriptOp op(std::string kind, std::string at) {
    x4::ScriptOp o;
    o.kind = std::move(kind);
    o.at = std::move(at);
    return o;
}

std::string keys(const std::vector<x4::ScriptLiteral>& list) {
    std::string out;
    for (auto& l : list) out += (out.empty() ? "" : " ") + l.key + (l.cue.empty() ? "" : ":" + l.cue);
    return out;
}

}  // namespace

TEST(script_tags_of_a_broken_text) {
    std::string seen;
    auto scan = [&](std::string_view text) {
        seen.clear();
        x4::scan_tags(text, [&](const x4::ScriptTag& t) {
            seen += std::string(t.closing ? "/" : "") + std::string(t.name) + (t.empty ? "." : "");
            for (auto& a : t.attributes) seen += "[" + std::string(a.name) + "=" + std::string(a.value) + "]";
            seen += " ";
        });
        return seen;
    };
    CHECK_EQ(scan("<a b='1' c=\"x>y\"><!-- <no/> --><d/></a>"), std::string("a[b=1][c=x>y] d. /a "));
    CHECK_EQ(scan("<a b=\"1 <c d='2'/> <"), std::string("a c.[d=2] "));  // a quote nobody closed yet
    CHECK_EQ(scan("<a b=1 c <?x <e/> ?><![CDATA[<f>]]><g"), std::string("a g "));
    CHECK_EQ(scan("<!-- open <a/>"), std::string(""));
    CHECK_EQ(scan(""), std::string(""));
}

TEST(script_names_in_an_expression) {
    CHECK_EQ(keys(x4::script_literals("[ware.energy, faction.{$x}, faction.argon.name, macro.Ship_A_Macro, class.satellite, race.teladi]")),
             std::string("ware.energy faction.argon macro.ship_a_macro class.satellite race.teladi"));
    CHECK_EQ(keys(x4::script_literals("md.Setup.Start.$x + md.$Table + md.Lib + 'ware.no' + $ware.no")), std::string("md.Setup:Start md.Lib"));
    CHECK_EQ(keys(x4::script_literals("{1001, 2} + readtext.{20}.{3}")), std::string("{1001,2} {20,3}"));
    auto l = x4::script_literals("x == md.Setup.Start");
    CHECK(l.size() == 1 && l[0].pos == 5 && l[0].len == 14);
}

// plain ids, only where their element says what they are
TEST(script_names_by_id) {
    World w;
    auto s = w.store();
    const std::pair<const char*, const char*> named[] = {{"loadout", "big_guns"}, {"people", "crew"}, {"droplist", "loot"}, {"role", "pilot"}};
    for (auto& [kind, id] : named) CHECK_EQ(s.uses(kind, id, x4::kEnglish)->scripts.size(), std::size_t(1));
    CHECK(s.uses("loadout", "no_guns", x4::kEnglish)->scripts.empty());
}

TEST(script_analysis) {
    World w;
    auto s = w.store();
    auto text = s.source(kStoryId).text;
    auto a = s.analyze(kStoryId, text, x4::kEnglish);
    CHECK(a.readable && a.problems.empty());
    CHECK_EQ(a.things.at("ware.energy").kind, std::string("ware"));
    CHECK_EQ(a.things.at("ware.energy").name, std::string("Energy"));
    CHECK_EQ(a.things.at("{100,1}").name, std::string("Hello"));
    CHECK_EQ(a.things.at("md.Setup.Start").id, std::string("md/setup.xml:Start"));
    CHECK_EQ(a.things.at("cue.Next").kind, std::string("cue"));
    // the comment's "ware.energy" and the quoted faction are no names
    std::size_t wares = 0, factions = 0;
    for (auto& m : a.marks) wares += m.key == "ware.energy", factions += m.key == "faction.argon";
    CHECK(wares == 2 && factions == 1);
    CHECK_EQ(a.marks[0].cue, std::string("Start"));
    // columns count as an editor does, whatever stands before
    auto b = s.analyze(kStoryId, "<mdscript name='\xF0\x9F\x9A\x80\xC3\xA4'><cues><cue name='A' x='ware.energy'/>", x4::kEnglish);
    CHECK(!b.readable && b.problems.size() == 1 && b.marks.size() == 1);
    CHECK_EQ(b.marks[0].at.column, 45u);
    // new problems are told from the script's own
    auto bad = text;
    bad.replace(bad.find("cue=\"Next\""), 10, "cue=\"Gone\"");
    a = s.analyze(kStoryId, bad, x4::kEnglish);
    CHECK(a.problems.size() == 1 && !a.problems[0].known && a.problems[0].args == std::vector<std::string>{"Gone"});
    for (const char* broken : {"", "<", "<mdscript>", "<a><b></a>", "\xFF\xFE<", "<mdscript name=\"", "<!--"}) {
        CHECK(!s.analyze(kStoryId, broken, x4::kEnglish).readable);
        CHECK(!error_of([&] { s.outline(broken, x4::kEnglish); }).empty());
        CHECK(!error_of([&] { s.apply(broken, op("remove", "0")); }).empty());
    }
    std::string deep;
    for (int i = 0; i < 100000; ++i) deep += "<a>";
    for (int i = 0; i < 100000; ++i) deep += "</a>";
    CHECK(!s.analyze(kStoryId, deep, x4::kEnglish).readable);
}

TEST(script_change_keeps_what_stands_beside_the_root) {
    World w;
    auto s = w.store();
    auto text = s.source(kStoryId).text;
    text.insert(text.find("<mdscript"), "<?xml-stylesheet href=\"a.xsl\"?>\n");  // md/npc_state_machines.xml has one
    auto o = op("set", "0/0/1/0");
    o.values["name"] = "$Ware";
    CHECK_EQ(s.apply(text, o).text, text);
}

TEST(script_outline_and_changes) {
    World w;
    auto s = w.store();
    const auto text = s.source(kStoryId).text;
    auto nodes = s.outline(text, x4::kEnglish);
    CHECK(nodes[0].at.empty() && nodes[0].name == "mdscript");
    CHECK_EQ(nodes[2].at, std::string("0/0"));
    // moving the if takes its else along, and it steps over the line before it
    auto o = op("move", "0/0/1/1");
    o.by = -1;
    auto r = s.apply(text, o);
    CHECK(!r.refused && r.at == "0/0/1/0");
    CHECK(r.text.find("<do_elseif") < r.text.find("<set_value"));
    // and a line moves into the block next to it, through the branches and out again
    o = op("move", "0/0/1/0");
    o.by = 1;
    std::string places, moved = text;
    for (int i = 0; i < 5; ++i) {
        r = s.apply(moved, o);
        places += r.at + " ";
        moved = r.text;
        o.at = r.at;
    }
    CHECK_EQ(places, std::string("0/0/1/0/0 0/0/1/0/1 0/0/1/1/0 0/0/1/1/1 0/0/1/2 "));
    // parts of a step are made where they belong and go when they are empty
    o = op("insert", "0/1");
    o.into = "actions";
    o.name = "debug_text";
    o.values["text"] = "'x'";
    r = s.apply(text, o);
    CHECK(!r.refused && r.at == "0/1/0/0");
    o = op("insert", "0/1");
    o.into = "conditions";
    o.name = "event_game_loaded";
    auto r2 = s.apply(r.text, o);
    CHECK(!r2.refused && r2.at == "0/1/0/0");
    CHECK_EQ(s.apply(s.apply(r2.text, op("remove", "0/1/0/0")).text, op("remove", "0/1/0/0")).text, text);
    // what the schema does not have is refused
    o.name = "event_quatsch";
    CHECK(s.apply(text, o).refused.has_value());
    o = op("insert", "0/0/1");
    o.name = "debug_text";
    CHECK(s.apply(text, o).refused.has_value());  // lacks its text
    CHECK(!error_of([&] { s.apply(text, op("remove", "")); }).empty());
    CHECK(!error_of([&] { s.apply(text, op("remove", "0/9/9")); }).empty());
    CHECK(!error_of([&] { s.apply(text, op("remove", "x")); }).empty());
    // a copy gets names of its own, inside as well
    r = s.apply(text, op("duplicate", "0/0"));
    CHECK(!r.refused && r.at == "0/1");
    CHECK(r.text.find("<cue name=\"Start2\">") != std::string::npos && r.text.find("<cue name=\"Next2\">") != std::string::npos);
    CHECK(r.text.find("cue=\"Start2\"") != std::string::npos && r.text.find("md.Setup.Start2") == std::string::npos);
    CHECK_EQ(s.apply(r.text, op("remove", "0/1")).text, text);
    // two lists of actions in a row, or two waits: the game would read only the first
    const std::string waits = "<mdscript name=\"W\"><cues><cue name=\"A\"><actions><debug_text text=\"'a'\"/></actions><delay exact=\"1s\"/>"
                              "<actions><debug_text text=\"'b'\"/></actions><delay exact=\"2s\"/><actions><debug_text text=\"'c'\"/></actions></cue></cues></mdscript>";
    r = s.apply(waits, op("remove", "0/0/1"));
    CHECK(r.text.find("'a'") < r.text.find("'b'") && r.text.find("'b'") < r.text.find("2s"));
    CHECK_EQ(r.text.find("<actions>", r.text.find("<actions>") + 1) > r.text.find("2s"), true);
    r = s.apply(waits, op("remove", "0/0/2"));
    CHECK(r.text.find("1s") != std::string::npos && r.text.find("2s") == std::string::npos && r.text.find("'c'") != std::string::npos);
    CHECK(!error_of([&] { s.apply(waits, op("duplicate", "0/0/1")); }).empty());
    r = s.apply(waits, op("duplicate", "0/0/0"));
    CHECK(r.at == "0/0/0" && r.text.find("'a'", r.text.find("'a'") + 1) < r.text.find("1s"));
    // a new name goes wherever the step is meant
    o = op("rename", "0/0");
    o.name = "Begin";
    r = s.apply(text, o);
    CHECK(!r.refused);
    CHECK(r.text.find("cue=\"Begin\"") != std::string::npos && r.text.find("Begin.$Ware") != std::string::npos && r.text.find("md.Story_Test.Begin.state") != std::string::npos);
    CHECK(r.text.find("md.Setup.Start\"") != std::string::npos);
    o.name = "Next";
    CHECK(!error_of([&] { s.apply(text, o); }).empty());
}

TEST(script_saved_as_a_patch) {
    World w;
    auto source = w.store().source(kStoryId);
    auto text = source.text;
    text.replace(text.find("ware.energy"), 11, "ware.sat");
    CHECK(!error_of([&] { w.store().edit(kStoryId, text, "other", false); }).empty());
    w.save(w.store().edit(kStoryId, text, source.version, false));
    auto patch = w.file("mod/md/story_test.xml");
    CHECK(patch.find("<diff>") != std::string::npos && patch.find("ware.sat") != std::string::npos && patch.find("Next") == std::string::npos);
    CHECK_EQ(w.store().source(kStoryId).text, text);
    CHECK(w.store().find(kStoryId, x4::kEnglish)->modified);
    // refused with new problems unless forced; broken text and another root never pass
    source = w.store().source(kStoryId);
    auto bad = source.text;
    bad.replace(bad.find("<signal_cue"), 11, "<signal_cux");
    CHECK(!error_of([&] { w.store().edit(kStoryId, bad, source.version, false); }).empty());
    CHECK(!w.store().edit(kStoryId, bad, source.version, true).empty());
    CHECK(!error_of([&] { w.store().edit(kStoryId, "<a>", source.version, true); }).empty());
    CHECK(!error_of([&] { w.store().edit(kStoryId, "<a/>", source.version, true); }).empty());
    CHECK(!error_of([&] { w.store().edit("aiscripts/order.get.xml", "<aiscript/>", "", true); }).empty());
    w.save(w.store().revert(kStoryId));
    CHECK(!w.store().find(kStoryId, x4::kEnglish)->modified);
}

TEST(script_ai) {
    World w;
    auto source = w.store().source(kFly);
    auto analyze = [&](const std::string& text) { return w.store().analyze(kFly, text, x4::kEnglish).problems; };
    auto place = [&](const std::string& text, std::string_view name) {
        for (auto& n : w.store().outline(text, x4::kEnglish))
            if (n.name == name) return n.at;
        return std::string();
    };
    CHECK(analyze(source.text).empty());
    // what it calls by name leads to the script that has it
    const auto a = w.store().analyze(kFly, source.text, x4::kEnglish);
    CHECK(a.things.contains("aiscript.order.get") && a.things.at("aiscript.order.get").id == "aiscripts/order.get.xml" && a.things.contains("aihandler.Shared"));
    CHECK_EQ(w.store().uses("script", "aiscripts/order.get.xml", x4::kEnglish)->scripts.size(), std::size_t(1));
    CHECK(!w.store().describe({"aiscript", "interrupts", "handler"}, true)->attributes[0].choices.empty());
    auto with = [&](std::string_view from, std::string_view to) {
        auto t = source.text;
        t.replace(t.find(from), from.size(), to);
        return t;
    };
    // names nobody has, places that are not there
    for (auto& bad : {with("ref=\"Shared\"", "ref=\"Gone\""), with("'order.get'", "'order.none'"), with("resume label=\"start\"", "resume label=\"end\"")}) {
        const auto p = analyze(bad);
        CHECK(p.size() == 1 && !p[0].known && !p[0].warning);
    }
    // an action that takes time: as typed it upsets saved games, put in by X4Kit it says since when it is there
    const auto typed = analyze(with("<wait exact=\"1s\"", "<wait exact=\"2s\"/><wait exact=\"1s\""));
    CHECK(typed.size() == 1 && typed[0].warning && typed[0].args == std::vector<std::string>{"5"});
    CHECK(analyze(with("exact=\"1s\"", "exact=\"2s\"")).empty());
    CHECK(analyze(with("<resume", "<debug_text text=\"'x'\"/><resume")).empty());
    const auto gone = w.store().apply(source.text, op("remove", place(source.text, "wait")), kFly);
    CHECK(!gone.refused && analyze(gone.text).size() == 1 && analyze(gone.text)[0].warning);
    auto o = op("insert", "2");
    o.into = "actions";
    o.name = "wait";
    o.values["exact"] = "3s";
    auto r = w.store().apply(source.text, o, kFly);
    CHECK(!r.refused && r.text.find("sinceversion=\"5\"") != std::string::npos && r.text.find("version=\"5\"") != std::string::npos && analyze(r.text).empty());
    r = w.store().apply(r.text, op("duplicate", place(r.text, "do_if")), kFly);  // still the same version
    CHECK(!r.refused && r.text.find("\"6\"") == std::string::npos && analyze(r.text).empty());
    // a parameter of the order, for orders given before
    o = op("insert", "0");
    o.into = "params";
    o.name = "param";
    o.values = {{"name", "slow"}, {"default", "false"}};
    r = w.store().apply(r.text, o, kFly);
    CHECK(!r.refused && r.text.find("<patch value=\"false\" sinceversion=\"5\"") != std::string::npos);
    // a reaction by its event, behind the others
    o = op("insert", "");
    o.into = "interrupts";
    o.name = "event_object_attacked";
    o.values = {{"object", "this"}};
    r = w.store().apply(r.text, o, kFly);
    CHECK(!r.refused && r.at == "1/2" && r.text.find("<handler consume=\"false\">") != std::string::npos);
    // (its <library> is no step: a name in it is not made up or renamed)
    w.save(w.store().edit(kFly, r.text, source.version, false));
    const auto patch = w.file("mod/aiscripts/order.fly.xml");
    CHECK(patch.find("<diff>") != std::string::npos && patch.find("order.get") != std::string::npos && patch.find("Shared") == std::string::npos);
    CHECK_EQ(w.store().source(kFly).text, r.text);
    CHECK(!error_of([&] { w.store().edit(kFly, "<mdscript name='order.fly'/>", w.store().source(kFly).version, true); }).empty());
    w.save(w.store().revert(kFly));
    CHECK(!w.store().find(kFly, x4::kEnglish)->modified);
    // a new one, its name the project's
    const auto made = w.store().create({"Home", "aiscript", {}, {}});
    CHECK_EQ(made.id, std::string("extensions/mod/aiscripts/x4k.mod.home.xml"));
    w.save(made.files);
    CHECK(w.store().find(made.id, x4::kEnglish)->own);
    CHECK(!error_of([&] { w.store().create({"Home", "aiscript", {}, {}}); }).empty());
    w.save(w.store().remove(made.id));
}

TEST(script_uses) {
    World w;
    auto s = w.store();
    auto uses = *s.uses("ware", "energy", x4::kEnglish);
    CHECK_EQ(uses.scripts.size(), std::size_t(2));
    CHECK_EQ(uses.scripts[0].script.id, std::string(kStoryId));
    CHECK(uses.scripts[0].count == 2 && uses.scripts[0].cues[0].first == "Start");
    CHECK(uses.scripts[1].script.ai);
    CHECK_EQ(s.uses("job", "argon_job", x4::kEnglish)->scripts.size(), std::size_t(1));
    CHECK_EQ(s.uses("text", "{100,1}", x4::kEnglish)->scripts.size(), std::size_t(1));
    CHECK(s.uses("ware", "none", x4::kEnglish)->scripts.empty());
    CHECK(s.uses("no such kind", "x", x4::kEnglish)->scripts.empty());
}

TEST(script_new) {
    World w;
    for (const char* start : {"empty", "start", "repeat", "count"}) w.save(w.store().create({std::string("My_") + start, start, {}, {{"interval", "2.5"}}}).files);
    w.save(w.store().create({"on", "event", "event_cue_signalled", {{"cue", "md.Setup.Start"}}}).files);
    auto s = w.store();
    CHECK(w.file("mod/md/my_repeat.xml").find("checkinterval=\"2.5s\"") != std::string::npos);
    std::size_t own = 0;
    for (auto& x : s.list(x4::kEnglish)) own += x.own;
    CHECK_EQ(own, std::size_t(5));
    CHECK(!error_of([&] { s.create({"my_empty", "empty", {}, {}}); }).empty());    // there already
    CHECK(!error_of([&] { s.create({"story_test", "empty", {}, {}}); }).empty());  // the game's
    CHECK(!error_of([&] { s.create({"../x", "empty", {}, {}}); }).empty());
    CHECK(!error_of([&] { s.create({"y", "repeat", {}, {{"interval", "often"}}}); }).empty());
    CHECK(!error_of([&] { s.create({"y", "event", "event_nothing", {}}); }).empty());
    w.save(s.remove("extensions/mod/md/my_empty.xml"));
    CHECK(!std::filesystem::exists(w.root / "mod/md/my_empty.xml"));
    CHECK(!error_of([&] { w.store().remove(kStoryId); }).empty());
}

TEST(script_texts) {
    World w;
    CHECK(w.store().texts().empty());
    auto [key, files] = w.store().add_text("One (1)", x4::kEnglish);
    w.save(files);
    auto list = w.store().texts();
    CHECK(list.size() == 1 && list[0].key == key && list[0].wording.at(x4::kEnglish) == "One (1)" && !list[0].used);
    w.save(w.store().set_text(key, "Two", x4::kEnglish));
    CHECK_EQ(w.store().texts()[0].wording.at(x4::kEnglish), std::string("Two"));
    CHECK(!error_of([&] { w.store().set_text({100, 1}, "x", x4::kEnglish); }).empty());  // the game's
    // named in a script, it stays
    auto made = w.store().create({"say", "event", "event_cue_signalled", {{"cue", "md.Setup.Start"}}});
    w.save(made.files);
    x4::ScriptOp o = op("insert", "0/0");
    o.into = "actions";
    o.name = "debug_text";
    o.values["text"] = "{" + std::to_string(key.page) + "," + std::to_string(key.id) + "}";
    auto source = w.store().source(made.id);
    w.save(w.store().edit(made.id, w.store().apply(source.text, o).text, source.version, false));
    CHECK_EQ(w.store().texts()[0].used, 1u);
    CHECK(!error_of([&] { w.store().remove_text(key); }).empty());
    w.save(w.store().remove(made.id));
    w.save(w.store().remove_text(key));
    CHECK(w.store().texts().empty());
}

TEST(script_schema_description) {
    World w;
    auto s = w.store();
    auto e = s.describe({"mdscript", "cues", "cue", "actions"});
    CHECK(e && e->children.size() == 6 && e->children[1].name == "debug_text" && e->children[1].help == "Writes a line");
    e = s.describe({"mdscript", "cues", "cue", "actions", "do_if", "set_value"});
    CHECK(e && e->attributes[0].required && e->attributes[1].expression && e->attributes[1].help == "A faction");
    CHECK(e->attributes[1].choices.size() == 1 && e->attributes[1].choices[0].help == "Argon");
    e = s.describe({"mdscript", "cues", "cue"});
    CHECK(e && !e->attributes[1].expression && !e->attributes[1].several && e->attributes[1].choices.size() == 2);
    // a strange word a script has already stays while others change; a new one is refused, and named alone
    const std::string strange = "<mdscript name='S'><cues><cue name='A' parts='ammo mine'/></cues></mdscript>";
    auto o = op("set", "0/0");
    o.values["parts"] = "ammo mine units";
    auto r = s.apply(strange, o);
    CHECK(!r.refused && r.text.find("\"ammo mine units\"") != std::string::npos);
    o.values["parts"] = "ammo mine units other";
    r = s.apply(strange, o);
    CHECK(r.refused && r.refused->args == std::vector<std::string>({"parts", "mine other"}));
    // a list gives the words it is made of
    CHECK(e->attributes[3].several && !e->attributes[3].expression && e->attributes[3].choices.size() == 2 && e->attributes[3].choices[1].value == "units");
    CHECK(!s.describe({"mdscript", "nothing"}) && !s.describe({}) && !s.describe({"x"}));
}

TEST(script_texts_named_elsewhere_and_beside_another_page) {
    World w;
    auto [key, files] = w.store().add_text("One", x4::kEnglish);
    w.save(files);
    const auto ref = "{" + std::to_string(key.page) + "," + std::to_string(key.id) + "}";
    w.put("mod/.x4kit/menus/shop.json", "{\"title\": \"" + ref + "\"}");
    w.put("mod/ui/mine.lua", "x = { " + std::to_string(key.page) + ", " + std::to_string(key.id) + " }");
    w.open();
    CHECK_EQ(w.store().texts().at(0).used, 2u);
    CHECK(!error_of([&] { w.store().remove_text(key); }).empty());
    std::filesystem::remove(w.root / "mod/ui/mine.lua");
    w.open();
    CHECK(!error_of([&] { w.store().remove_text(key); }).empty());
    // a page the author adds by hand hides nothing; a number another language has is not free
    w.put("mod/t/0001-l044.xml", "<diff><add sel='/language'><page id='5000' title='mine'><t id='1'>Hand</t></page><page id='" + std::to_string(key.page) +
                                     "' title='mod'><t id='1'>One</t></page></add></diff>");
    w.put("mod/t/0001-l049.xml", "<language id='49'><page id='" + std::to_string(key.page) + "'><t id='7'>Sieben</t></page></language>");
    w.open();
    CHECK_EQ(w.store().texts().at(0).key.page, key.page);
    CHECK_EQ(w.store().add_text("Two", x4::kEnglish).first.id, 8u);
    CHECK_EQ(w.store().add_text("Two", x4::kEnglish).first.page, key.page);
}

TEST(script_saved_unchanged_writes_nothing) {
    World w;
    w.put("mod/md/mine.xml", "<mdscript name='Mine'>\n   <cues>\n\n <cue name='A'/></cues></mdscript>");
    w.open();
    const std::string id = "extensions/mod/md/mine.xml";
    const auto source = w.store().source(id);
    CHECK(w.store().edit(id, source.text, source.version, false).empty());
}
