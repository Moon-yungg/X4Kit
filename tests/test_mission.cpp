// missions: a Mission Director script as a course of steps, edits back into it, the patch they make
#include <algorithm>
#include <fstream>

#include "check.h"
#include "x4/catalog.h"
#include "x4/error.h"
#include "x4/mission.h"
#include "x4/xml_diff.h"

namespace {

const char* kStory = R"~(<mdscript name="Story_Test"><cues>
<cue name="Start"><actions>
  <set_value name="$RewardCr" exact="50000Cr"/>
  <set_value name="$Name" exact="{100,1}"/>
  <set_value name="$Counter" exact="0"/>
  <set_value name="$Twice" exact="10s"/><set_value name="$Twice" exact="20s"/>
</actions><cues>
  <cue name="Offer"><conditions><event_cue_signalled cue="Start"/></conditions>
    <delay exact="30s"/>
    <actions>
      <do_if value="$A"><show_notification text="{100,3}"/></do_if>
      <do_if value="$B"><show_notification text="{100,4}"/><debug_text text="{100,9}"/></do_if>
      <do_if value="$C"><show_notification text="{100,5}"/></do_if>
      <create_offer cue="Start" name="$Name" description="{100,2} + '\n\n' + readtext.{100}.{3} + $Extra" difficulty="level.easy"
                    reward="$RewardCr" comment="{100,9}">
        <briefing><objective step="1" action="objective.flyto" text="{100,3}"/></briefing>
      </create_offer>
    </actions>
    <patch sinceversion="2"><show_notification text="{100,9}"/></patch>
  </cue>
  <cue name="Accepted"><conditions><event_mission_aborted cue="Start"/></conditions>
    <actions>
      <create_mission cue="Start" name="'It\'s plain'" description="$Computed.{1} + 5" abortable="false"/>
      <reward_player money="$RewardCr"/>
      <reward_player money="$RewardCr * 2"/>
      <do_all exact="3"><create_ship name="$S" macro="macro.ship_a_macro"/></do_all>
      <remove_mission cue="Start" type="completed"/>
    </actions>
    <delay min="$Twice" max="-1"/>
  </cue>
</cues></cue></cues></mdscript>)~";

const char* kGeneric = R"~(<mdscript name="GM_RepairObject"><cues>
<cue name="Texts"><actions><set_value name="$Cue.$TextOffsets.{200}" exact="table[ {1000} = table[$n = 0], {1100} = table[$n = 0]]"/></actions></cue>
<library name="Make"><actions>
  <set_value name="$TextTable.$missionname" exact="readtext.{$Page}.{$TextOffset + 1}"/>
  <set_value name="$TextTable.$description" exact="readtext.{$Page}.{$TextOffset + 2}"/>
  <create_offer cue="$C" name="$TextTable.$missionname" description="$TextTable.$description"/>
</actions></library></cues></mdscript>)~";

const char* kRewards = R"~(<mdscript name="LIB_Reward_Balancing"><cues>
<library name="GetValue_Credits"><actions><set_value name="$MissionLevelIncrement" exact="0.1f"/>
  <do_if value="event.param.{2} == level.easy"><set_value name="$Difficulty" exact="1.4f"/></do_if>
  <do_elseif value="event.param.{2} == level.hard"><set_value name="$Difficulty" exact="40.0f"/></do_elseif></actions></library>
<cue name="Reward_Money"><actions><set_value name="$Value" min="$Value * 24000" max="$Value * 26000"/><set_value name="$Value" min="$Value * $RelationBoost" max="$Value * 1.3"/></actions></cue>
</cues></mdscript>)~";

// as much of md.xsd as these scripts need; the whole is checked against the game's own scripts (mission --schema)
const char* kSchema = R"~(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
<xs:complexType name="any"><xs:choice minOccurs="0" maxOccurs="unbounded">
  <xs:element name="set_value" type="any"/><xs:element name="show_notification" type="any"/><xs:element name="debug_text" type="any"/><xs:element name="create_offer" type="any"/>
  <xs:element name="briefing" type="any"/><xs:element name="objective" type="any"/><xs:element name="create_mission" type="any"/><xs:element name="reward_player"><xs:complexType><xs:attribute name="money"/></xs:complexType></xs:element>
  <xs:element name="do_all" type="any"/><xs:element name="create_ship" type="any"/><xs:element name="remove_mission" type="any"/><xs:element name="set_objective" type="any"/>
  <xs:sequence><xs:element name="do_if" type="any"/><xs:element name="do_else" type="any" minOccurs="0"/></xs:sequence>
  <xs:element name="signal_cue" type="any"/><xs:element name="signal_cue_instantly" type="any"/><xs:element name="find_sector" type="any"/><xs:element name="find_station" type="any"/>
  <xs:element name="match_relation_to" type="any"/><xs:element name="create_cue_actor" type="any"/><xs:element name="select" type="any"/><xs:element name="owner" type="any"/>
  <xs:element name="reset_cue" type="any"/><xs:element name="cancel_cue" type="any"/><xs:element name="remove_offer" type="any"/><xs:element name="destroy_object" type="any"/>
  <xs:element name="create_list" type="any"/><xs:element name="append_to_list" type="any"/><xs:element name="create_trade_offer" type="any"/><xs:element name="remove_trade_offer" type="any"/>
  <xs:element name="add_faction_relation" type="any"/></xs:choice>
  <xs:attribute name="name"/><xs:attribute name="exact"/><xs:attribute name="text"/><xs:attribute name="value"/><xs:attribute name="cue"/><xs:attribute name="comment"/><xs:attribute name="description"/>
  <xs:attribute name="difficulty"/><xs:attribute name="reward"/><xs:attribute name="step"/><xs:attribute name="action"/><xs:attribute name="customaction"/><xs:attribute name="abortable"/>
  <xs:attribute name="macro"/><xs:attribute name="type"/><xs:attribute name="sound"/><xs:attribute name="owner"/><xs:attribute name="space"/><xs:attribute name="object"/><xs:attribute name="comparison"/>
  <xs:attribute name="relation"/><xs:attribute name="faction"/><xs:attribute name="tags"/><xs:attribute name="actor"/><xs:attribute name="location"/><xs:attribute name="offercue"/><xs:attribute name="param"/>
  <xs:attribute name="buyer"/><xs:attribute name="ware"/><xs:attribute name="amount"/><xs:attribute name="missioncue"/><xs:attribute name="playeronly"/><xs:attribute name="price"/><xs:attribute name="tradeoffer"/>
  <xs:attribute name="otherfaction"/><xs:attribute name="reason"/><xs:attribute name="min"/><xs:attribute name="max"/></xs:complexType>
<xs:complexType name="delay"><xs:attribute name="exact"/><xs:attribute name="min"/><xs:attribute name="max"/></xs:complexType>
<xs:complexType name="conditions"><xs:choice minOccurs="0" maxOccurs="unbounded"><xs:element name="event_cue_signalled" type="any"/><xs:element name="event_mission_aborted" type="any"/>
  <xs:element name="event_object_signalled" type="any"/><xs:element name="event_object_destroyed" type="any"/><xs:element name="check_value" type="any"/></xs:choice></xs:complexType>
<xs:complexType name="cue"><xs:choice>
  <xs:sequence minOccurs="0" maxOccurs="unbounded"><xs:element name="param" type="any"/></xs:sequence>
  <xs:sequence><xs:element name="conditions" type="conditions" minOccurs="0"/><xs:element name="delay" type="delay" minOccurs="0"/>
    <xs:sequence minOccurs="0"><xs:element name="actions" type="any"/><xs:sequence minOccurs="0" maxOccurs="unbounded"><xs:element name="delay" type="delay"/><xs:element name="actions" type="any"/></xs:sequence></xs:sequence>
    <xs:element name="patch" minOccurs="0"><xs:complexType><xs:choice><xs:element name="show_notification" type="any"/></xs:choice><xs:attribute name="sinceversion"/></xs:complexType></xs:element>
    <xs:element name="cues" type="cues" minOccurs="0"/></xs:sequence></xs:choice>
  <xs:attribute name="name" use="required"/><xs:attribute name="namespace"/><xs:attribute name="version"/><xs:attribute name="comment"/><xs:attribute name="checkinterval"/><xs:attribute name="ref"/><xs:attribute name="instantiate"/></xs:complexType>
<xs:complexType name="cues"><xs:choice minOccurs="0" maxOccurs="unbounded"><xs:element name="cue" type="cue"/><xs:element name="library" type="cue"/></xs:choice></xs:complexType>
<xs:element name="mdscript"><xs:complexType><xs:sequence><xs:element name="cues" type="cues"/></xs:sequence><xs:attribute name="name"/></xs:complexType></xs:element>
</xs:schema>)~";

struct World {
    std::filesystem::path root;
    std::shared_ptr<const x4::GameFs> game, base;
    World() {
        root = std::filesystem::temp_directory_path() / ("x4kit-mission-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        put("version.dat", "800");
        std::vector<x4::CatalogInput> in;
        auto add = [&](const char* path, const char* text) {
            auto src = "src/" + std::to_string(in.size());
            put(src, text);
            in.push_back({path, root / src});
        };
        add("md/story_test.xml", kStory);
        add("md/gm_repairobject.xml", kGeneric);
        add("md/setup_things.xml", "<mdscript name='Setup'><cues><cue name='A'><actions><signal_cue cue='B'/></actions></cue></cues></mdscript>");
        add("t/0001-l044.xml",
            "<language id='44'><page id='100'><t id='1'>Escort</t><t id='2'>Fly (note)there \\(soon\\)</t><t id='3'>Hello</t><t id='4'>Four</t>"
            "<t id='5'>Five</t><t id='9'>Never shown</t></page>"
            "<page id='200'><t id='1001'>Fix it</t><t id='1002'>Broken (a note)thing</t><t id='1101'>Mend it</t><t id='1102'>Torn</t></page>"
            "<page id='1001'><t id='4003'>Easy</t></page><page id='300'><t id='1'>Argon</t><t id='2'>Xenon</t><t id='3'>Cells</t><t id='4'>Ice</t><t id='5'>Argon Prime</t></page><page id='1004'><t id='6'>Fly to</t></page></language>");
        add("t/0001-l049.xml", "<language id='49'><page id='100'><t id='1'>Eskorte</t></page><page id='200'><t id='1001'>Reparieren</t></page></language>");
        add("libraries/md.xsd", kSchema);
        add("libraries/factions.xml", "<factions><faction id='argon' name='{300,1}'/><faction id='xenon' name='{300,2}'/></factions>");
        add("libraries/wares.xml", "<wares><ware id='cells' name='{300,3}' tags='economy' transport='container'/><ware id='ice' name='{300,4}' tags='economy' transport='container'/></wares>");
        add("libraries/mapdefaults.xml", "<defaults><dataset macro='Cluster_01_Sector001_macro'><properties><identification name='{300,5}'/></properties></dataset></defaults>");
        add("md/lib_reward_balancing.xml", kRewards);
        x4::write_catalog(root / "01.cat", in);
        put("mod/content.xml", "<content id='my_mod'/>");
        reload();
    }
    ~World() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
    void put(const std::filesystem::path& rel, std::string_view text) {
        std::filesystem::create_directories((root / rel).parent_path());
        std::ofstream(root / rel, std::ios::binary) << text;
    }
    std::string file(const std::filesystem::path& rel) const {
        std::ifstream f(root / rel, std::ios::binary);
        return {std::istreambuf_iterator<char>(f), {}};
    }
    void reload() {
        x4::GameFsOptions o;
        o.game = root;
        base = x4::GameFs::open(o);
        o.extension_folders = {root / "mod"};
        game = x4::GameFs::open(o);
    }
    x4::MissionStore store() const {
        return x4::MissionStore(game, base, "my_mod", [g = game](int l) { return std::make_shared<const x4::TextDb>(x4::TextDb::load(*g, l)); });
    }
    // as the editor saves; the operations written for the script
    std::size_t save(const char* id, const std::vector<x4::MissionChange>& changes, int lang = 44) {
        auto files = store().edit(id, changes, lang);
        std::size_t ops = 0;
        for (auto& w : x4::write_project_files(*base, root / "mod", files))
            if (w.path == id) ops = w.ops;
        reload();
        return ops;
    }
};

const x4::MissionValue* find(const x4::MissionData& d, std::string_view key) {
    for (auto& v : d.variants)
        for (auto& t : v.values)
            if (t.key == key) return &t;
    for (auto& c : d.cues)
        for (auto& s : c.steps)
            for (auto& v : s.values)
                if (v.key == key) return &v;
    return nullptr;
}
std::vector<const x4::MissionStep*> steps(const x4::MissionData& d, std::string_view kind) {
    std::vector<const x4::MissionStep*> out;
    for (auto& c : d.cues)
        for (auto& s : c.steps)
            if (s.kind == kind) out.push_back(&s);
    return out;
}
bool throws(const std::function<void()>& f) {
    try {
        f();
        return false;
    } catch (const x4::Error&) {
        return true;
    }
}

constexpr const char* kId = "md/story_test.xml";

}  // namespace

TEST(mission_list_holds_scripts_with_missions_by_readable_names) {
    World w;
    auto list = w.store().list(49);
    CHECK_EQ(list.size(), std::size_t(2));  // the setup script has none
    CHECK_EQ(list[0].id, std::string("md/gm_repairobject.xml"));
    CHECK_EQ(list[0].name, std::string("Repair objects"));  // two variants: what the script is about
    CHECK(list[0].name_key);
    CHECK_EQ(list[0].missions.at(0), std::string("Reparieren"));
    CHECK_EQ(list[1].name, std::string("Eskorte"));  // through $Name; the plain quoted one is no player's text
    CHECK_EQ(list[1].missions.size(), std::size_t(1));
}

// a mod's script names a text it does not bring: called by its script, not "=ReadText100-777="
TEST(mission_without_its_name_text) {
    World w;
    w.put("mod/md/lost_convoy.xml", "<mdscript name='Lost_Convoy'><cues><cue name='A'><actions><create_offer cue='A' name='{100,777}' description='{100,2}'/></actions></cue></cues></mdscript>");
    w.reload();
    std::size_t found = 0;
    for (auto& m : w.store().list(49)) {
        CHECK(m.name.find("ReadText") == std::string::npos);
        found += m.script == "Lost_Convoy" && m.missions.empty();
    }
    CHECK_EQ(found, std::size_t(1));
}

TEST(mission_course_shows_literals_and_leaves_expressions_as_they_are) {
    World w;
    auto d = *w.store().read(kId, 44);
    CHECK_EQ(d.cues.size(), std::size_t(3));
    CHECK_EQ(d.cues[1].depth, 1);
    CHECK_EQ(std::string(d.cues[1].triggers.at(0).label), std::string("another step starts it"));

    auto wait = find(d, "Offer:delay[1]@exact");
    CHECK(wait && wait->type == x4::MissionValueType::Number && wait->text == "30" && wait->unit == "s");
    auto offer = steps(d, "offer").at(0);
    CHECK_EQ(offer->values[0].display, std::string("Escort"));
    CHECK_EQ(offer->values[0].via, std::string("Start"));  // the variable's own place
    CHECK_EQ(offer->values[0].key, std::string("Start:actions[1]/set_value[2]@exact#0"));
    // two texts of one expression, the translator's note gone, the escaped brackets kept
    CHECK_EQ(offer->values[1].display, std::string("Fly there (soon)"));
    CHECK_EQ(offer->values[2].text, std::string("readtext.{100}.{3}"));
    CHECK_EQ(steps(d, "briefing").at(0)->caption, std::string("1 \xC2\xB7 Fly to"));

    auto rewards = steps(d, "reward");
    CHECK_EQ(rewards.at(0)->values.at(0).text, std::string("50000"));
    CHECK_EQ(rewards.at(0)->values.at(0).unit, std::string("Cr"));
    CHECK(rewards.at(1)->values.at(0).type == x4::MissionValueType::Expression);
    CHECK_EQ(rewards.at(1)->values.at(0).text, std::string("$RewardCr * 2"));
    // set twice: not one place that decides it, so it stays what the script says
    auto twice = find(d, "Accepted:delay[1]@min");
    CHECK(twice && twice->type == x4::MissionValueType::Expression && twice->text == "$Twice");
    auto mission = steps(d, "mission").at(0);
    CHECK_EQ(mission->values[0].text, std::string("It's plain"));
    CHECK(mission->values[1].type == x4::MissionValueType::Expression);
    CHECK_EQ(steps(d, "amount").at(0)->values.at(0).text, std::string("3"));
    CHECK_EQ(steps(d, "end").size(), std::size_t(1));
    // comments, debug output and update blocks for saved games are not part of it; a counter's zero is no setting
    for (auto& c : d.cues)
        for (auto& s : c.steps)
            for (auto& v : s.values) CHECK(v.display != "Never shown" && v.label != "Counter");
}

TEST(mission_unchanged_values_write_nothing) {
    World w;
    auto s = w.store();
    auto d = *s.read(kId, 44);
    std::vector<x4::MissionChange> same;
    for (auto& c : d.cues)
        for (auto& st : c.steps)
            for (auto& v : st.values) same.push_back({v.key, v.text, v.text});
    CHECK(same.size() > 15);
    for (auto& [path, doc] : s.edit(kId, same, 44)) CHECK_EQ(x4::make_diff(*s.document(path), *doc).ops, std::size_t(0));
    CHECK_EQ(w.save(kId, same), std::size_t(0));
    CHECK(!std::filesystem::exists(w.root / "mod/md/story_test.xml"));
}

TEST(mission_changes_are_one_small_op_each_and_go_back) {
    World w;
    CHECK_EQ(w.save(kId, {{"Offer:delay[1]@exact", "45", {}}}), std::size_t(1));
    CHECK(w.file("mod/md/story_test.xml").find("cue[@name='Offer']/delay/@exact\">45s</replace>") != std::string::npos);
    CHECK_EQ(w.save(kId, {{"Start:actions[1]/set_value[1]@exact", "75000", {}}}), std::size_t(2));
    // one text inside the second of three conditions: that attribute, not the block around it
    CHECK_EQ(w.save(kId, {{"Offer:actions[1]/do_if[2]/show_notification[1]@text#0", "Neu (hier)", {}}}, 49), std::size_t(3));
    CHECK(w.file("mod/t/0001-l049.xml").find("Neu \\(hier\\)") != std::string::npos);

    auto s = w.store();
    auto changes = s.project_changes(49);
    CHECK_EQ(changes.size(), std::size_t(3));
    CHECK_EQ(changes[0].before + " -> " + changes[0].after, std::string("50000 Cr -> 75000 Cr"));
    CHECK_EQ(changes[1].after, std::string("45 s"));
    CHECK_EQ(changes[1].where, std::string("Offer"));
    CHECK_EQ(changes[2].after, std::string("Neu (hier)"));
    CHECK(s.list(49)[1].modified);

    // back to the game's own values one by one: the patch goes with the last of them
    auto d = *s.read(kId, 49);
    std::vector<x4::MissionChange> back;
    for (auto& c : changes) back.push_back({c.key, find(d, c.key)->game_text, {}});
    CHECK_EQ(w.save(kId, back, 49), std::size_t(0));
    CHECK(!std::filesystem::exists(w.root / "mod/md/story_test.xml"));
    CHECK(w.store().project_changes(49).empty());
}

TEST(mission_texts_of_the_mod_do_not_change_each_other) {
    World w;
    // both places get one text; changing one of them later leaves the other
    const char* a = "Offer:actions[1]/do_if[1]/show_notification[1]@text#0";
    const char* b = "Offer:actions[1]/do_if[2]/show_notification[1]@text#0";
    w.save(kId, {{a, "Same", {}}, {b, "Same", {}}});
    auto d = *w.store().read(kId, 44);
    CHECK_EQ(find(d, a)->text, find(d, b)->text);
    w.save(kId, {{a, "Other", {}}});
    d = *w.store().read(kId, 44);
    CHECK_EQ(find(d, a)->display, std::string("Other"));
    CHECK_EQ(find(d, b)->display, std::string("Same"));
    // written in English only so far: a new German text must not take one of its numbers
    w.save(kId, {{"Offer:actions[1]/do_if[3]/show_notification[1]@text#0", "Drei", {}}}, 49);
    d = *w.store().read(kId, 49);
    CHECK_EQ(find(d, a)->display, std::string("Other"));
    CHECK_EQ(find(d, "Offer:actions[1]/do_if[3]/show_notification[1]@text#0")->display, std::string("Drei"));
    // changed again: its own text is rewritten, no third one
    const auto ref = find(d, a)->text;
    w.save(kId, {{a, "Line one\nIt's \\two", {}}});
    d = *w.store().read(kId, 44);
    CHECK_EQ(find(d, a)->text, ref);
    CHECK_EQ(find(d, a)->display, std::string("Line one\nIt's \\two"));
    // a text of two in one expression keeps the rest of it, and the way it is written
    w.save(kId, {{"Offer:actions[1]/create_offer[1]@description#1", "Bye", {}}});
    CHECK(w.file("mod/md/story_test.xml").find("{100,2} + '\\n\\n' + {9") != std::string::npos);
    CHECK(w.file("mod/md/story_test.xml").find(" + $Extra") != std::string::npos);
}

TEST(mission_generic_texts_change_in_place_in_one_language) {
    World w;
    const char* id = "md/gm_repairobject.xml";
    auto d = *w.store().read(id, 44);
    CHECK_EQ(d.variants.size(), std::size_t(2));
    CHECK_EQ(d.variants[1].name, std::string("Mend it"));
    CHECK_EQ(find(d, "text:200,1002")->text, std::string("Broken thing"));
    w.save(id, {{"text:200,1002", "Kaputt", {}}});
    CHECK(!std::filesystem::exists(w.root / "mod/md/gm_repairobject.xml"));
    CHECK_EQ(find(*w.store().read(id, 44), "text:200,1002")->text, std::string("Kaputt"));
    CHECK_EQ(find(*w.store().read(id, 44), "text:200,1002")->game_text, std::string("Broken thing"));
    CHECK_EQ(w.store().project_changes(44).at(0).after, std::string("Kaputt"));
    CHECK(w.store().list(44)[0].modified);
    // back by typing the old wording: the game's text with its note, so no patch is left
    w.save(id, {{"text:200,1002", "Broken thing", {}}});
    CHECK(!std::filesystem::exists(w.root / "mod/t/0001-l044.xml"));
    CHECK(throws([&] { w.save(id, {{"text:100,1", "Not this script's", {}}}); }));
}

TEST(mission_refuses_what_would_break_a_script) {
    World w;
    auto s = w.store();
    auto refused = [&](const char* key, const char* text, std::optional<std::string> was = {}) {
        return throws([&] { s.edit(kId, {{key, text, was}}, 44); });
    };
    CHECK(refused("Offer:delay[1]@exact", "soon"));
    CHECK(refused("Offer:delay[1]@exact", "5min"));  // the unit is not part of the value
    CHECK(refused("Offer:delay[1]@exact", "-5"));
    CHECK(refused("Offer:delay[1]@exact", "45", "31"));  // somebody else changed it
    CHECK(refused("Offer:delay[2]@exact", "45"));
    CHECK(refused("Nowhere:delay[1]@exact", "45"));
    CHECK(refused("Start:actions[1]/set_value[1]@exact", "10.5"));  // money counts whole credits
    CHECK(refused("Accepted:actions[1]/reward_player[2]@money", "($RewardCr * 2"));
    CHECK(refused("Accepted:actions[1]/reward_player[2]@money", "'open"));
    CHECK(refused("Offer:actions[1]/create_offer[1]@difficulty", "level.nightmare"));
    CHECK(refused("Accepted:actions[1]/create_mission[1]@abortable", "maybe"));
    CHECK(!refused("Accepted:actions[1]/reward_player[2]@money", "$RewardCr * 3"));
    // a quote in a plain text is escaped, so it cannot end the expression
    auto files = s.edit(kId, {{"Accepted:actions[1]/create_mission[1]@name", "Don't\nstop", {}}}, 44);
    auto node = files.at(kId)->select_node("//create_mission").node();
    CHECK_EQ(std::string(node.attribute("name").value()), std::string("'Don\\'t\\nstop'"));
}

TEST(mission_script_of_the_mod_is_written_whole) {
    World w;
    w.put("mod/md/mine.xml", "<mdscript name='Mine'><cues><cue name='A'><delay exact='5s'/><actions><create_mission cue='A' name=\"'Mine'\"/></actions></cue></cues></mdscript>");
    w.reload();
    auto s = w.store();
    auto d = s.read("extensions/my_mod/md/mine.xml", 44);
    CHECK(d && d->summary.own);
    CHECK_EQ(w.save("extensions/my_mod/md/mine.xml", {{"A:delay[1]@exact", "6", {}}}), std::size_t(1));
    CHECK(w.file("mod/md/mine.xml").find("<delay exact=\"6s\"") != std::string::npos);
    CHECK(w.file("mod/md/mine.xml").find("<diff") == std::string::npos);
    CHECK(!std::filesystem::exists(w.root / "mod/extensions"));
}

TEST(diff_pair_in_place_patches_one_value_of_keyless_siblings) {
    auto a = x4::parse_xml(std::string_view("<r><do v='1'><x n='1s'/></do><do v='2'><x n='2s'/><y/></do><do v='1'><x n='3s'/></do><do v='1'><x n='4s'/></do></r>"), "a");
    auto b = x4::parse_xml(std::string_view("<r><do v='1'><x n='1s'/></do><do v='2'><x n='2s'/><y/></do><do v='1'><x n='4s'/></do><do v='1'><x n='4s'/></do></r>"), "b");
    x4::DiffOptions o;
    o.pair_in_place = true;
    auto d = x4::make_diff(*a, *b, o);  // (checks itself: the patch gives b)
    CHECK_EQ(d.ops, std::size_t(1));
    CHECK_EQ(std::string(d.diff->select_node("/diff/*").node().name()), std::string("replace"));
    // an added element is still an addition
    auto c = x4::parse_xml(std::string_view("<r><do v='1'><x n='1s'/></do><new/><do v='2'><x n='2s'/><y/></do><do v='1'><x n='3s'/></do><do v='1'><x n='5s'/></do></r>"), "c");
    CHECK_EQ(x4::make_diff(*a, *c, o).ops, std::size_t(2));
}

TEST(mission_steps_come_and_go_and_leave_no_trace) {
    World w;
    auto op = [](const char* kind, const char* at, const char* block = "", std::map<std::string, std::string> values = {}, int by = 0) {
        return x4::MissionOp{kind, {}, at, block, std::move(values), by};
    };
    auto save = [&](const std::vector<x4::MissionOp>& ops) {
        std::size_t n = 0;
        for (auto& p : x4::write_project_files(*w.base, w.root / "mod", w.store().edit(kId, ops, 44)))
            if (p.path == kId) n = p.ops;
        w.reload();
        return n;
    };
    // a reward at the end of a step with a second list of actions is one added element
    CHECK_EQ(save({op("insert", "Offer:", "money", {{"money", "700"}})}), std::size_t(1));
    CHECK(w.file("mod/md/story_test.xml").find("<reward_player money=\"700Cr\"") != std::string::npos);
    auto d = *w.store().read(kId, 44);
    auto added = steps(d, "reward").at(0);
    CHECK(std::find(added->can.begin(), added->can.end(), "remove") != added->can.end());
    CHECK_EQ(save({op("remove", added->place.c_str())}), std::size_t(0));
    CHECK(!std::filesystem::exists(w.root / "mod/md/story_test.xml"));

    // values changed before and after an operation count at the places as they were then
    auto s = w.store();
    x4::MissionOp first{"values", {{"Accepted:actions[1]/reward_player[1]@money", "$A", {}}}, {}, {}, {}, 0};
    x4::MissionOp then{"values", {{"Accepted:actions[1]/reward_player[1]@money", "$B", {}}}, {}, {}, {}, 0};
    auto files = s.edit(kId, {first, op("move", "Accepted:actions[1]/reward_player[1]", "", {}, 1), then}, 44);
    auto all = files.at(kId)->select_nodes("//cue[@name='Accepted']/actions/reward_player");
    CHECK_EQ(std::string(all[0].node().attribute("money").value()) + std::string(all[1].node().attribute("money").value()), std::string("$B$A"));

    // time in the middle of a list splits it; taking it away joins it again
    files = s.edit(kId, {op("insert", "Accepted:actions[1]/reward_player[1]", "wait", {{"time", "5"}})}, 44);
    auto cue = files.at(kId)->select_node("//cue[@name='Accepted']").node();
    CHECK_EQ(std::string(cue.child("actions").last_child().name()) + "/" + cue.child("delay").attribute("exact").value(), std::string("reward_player/5s"));
    files = s.edit(kId, {op("insert", "Accepted:actions[1]/reward_player[1]", "wait", {{"time", "5"}}), op("remove", "Accepted:delay[1]")}, 44);
    CHECK_EQ(x4::make_diff(*s.document(kId), *files.at(kId)).ops, std::size_t(0));

    // a preview shows texts that are not saved yet
    auto pending = *s.read(kId, 44, {op("insert", "Accepted:", "notify", {{"text", "Look"}})});
    CHECK_EQ(steps(pending, "message").back()->values.at(0).display, std::string("Look"));

    auto refused = [&](x4::MissionOp o) { return throws([&] { s.edit(kId, std::vector<x4::MissionOp>{o}, 44); }); };
    CHECK(refused(op("remove", "Start:actions[1]/set_value[1]")));       // others read it
    CHECK(refused(op("remove", "Offer:actions[1]/create_offer[1]")));
    CHECK(refused(op("insert", "Offer:actions[1]/do_if[1]/show_notification[1]", "wait", {{"time", "5"}})));  // inside a condition
    CHECK(refused(op("insert", "Offer:", "money", {{"money", "0"}})));
    CHECK(refused(op("insert", "Offer:", "money", {{"cash", "5"}})));
    CHECK(refused(op("insert", "Offer:", "item", {{"ware", "nonsense"}, {"amount", "1"}})));
    CHECK(refused(op("insert", "Offer:", "logbook", {{"title", "a"}, {"text", "b"}})));  // (this schema has no such action)
    CHECK(refused(op("insert", "Offer:", "visit", {{"text", "a"}, {"sector", "Cluster_01_Sector001_macro"}})));  // a step of own missions
    CHECK(refused(op("remove", "Accepted:")));

    // what nobody reads may go from the game's scripts, what drives the course may not
    auto can = [](const std::vector<std::string>& list) { return std::find(list.begin(), list.end(), "remove") != list.end(); };
    CHECK(!refused(op("remove", "Accepted:actions[1]/do_all[1]")));
    CHECK(!refused(op("remove", "Offer:actions[1]/do_if[1]")));
    CHECK(refused(op("remove", "Accepted:actions[1]/remove_mission[1]")));
    for (auto& c : s.read(kId, 44)->cues) CHECK(!can(c.can));
}

TEST(mission_of_ones_own_is_a_chain_of_steps) {
    World w;
    x4::MissionStore::NewMission m;
    m.file = "Hilfe";
    m.values = {{"name", "Help"}, {"description", "Please"}, {"difficulty", "level.easy"}, {"faction", "argon"}, {"relation", "noenemy"},
                {"minimum", "0"}, {"money", "5000"}, {"reputation", "0.01"}};
    m.steps = {{"visit", {{"text", "Go there"}, {"sector", "Cluster_01_Sector001_macro"}}},
               {"deliver", {{"text", "Bring it"}, {"ware", "cells"}, {"amount", "50"}, {"faction", "argon"}}}};
    x4::write_project_files(*w.base, w.root / "mod", w.store().create(m, 44));
    w.reload();
    const char* id = "extensions/my_mod/md/hilfe.xml";
    auto order = [&] {
        std::string out;
        auto s = w.store();
        auto doc = s.document(id);
        for (auto c = doc->select_node("//cue[@name='Accepted']/actions/signal_cue/@cue").attribute().value(); std::string_view(c) != "Completed";) {
            out += std::string(c) + " ";
            c = doc->select_node(("//cue[@name='" + std::string(c) + "']//signal_cue[@comment='x4kit:next']/@cue").c_str()).attribute().value();
        }
        return out + std::to_string(doc->select_nodes("//briefing/objective").size());
    };
    CHECK_EQ(order(), std::string("Step_1 Step_2 2"));
    CHECK(w.file("mod/md/hilfe.xml").find("md.RML_FlyTo.FlyTo") != std::string::npos);
    // a cue that resets itself without a delay is tried again at once: the game never gets out of loading
    CHECK(w.store().document(id)->select_nodes("//cue[actions//reset_cue[@cue='this']][not(delay)]").empty());
    CHECK(w.store().document(id)->select_node("//cue[@name='Offer']/delay[@exact='10s']"));
    auto d = *w.store().read(id, 44);
    CHECK(d.summary.own);
    CHECK_EQ(d.summary.name, std::string("Help"));
    std::vector<const x4::MissionStep*> tasks = steps(d, "task");
    CHECK_EQ(tasks.size(), std::size_t(2));
    CHECK_EQ(tasks[1]->values.at(2).display, std::string("Cells"));

    auto operate = [&](x4::MissionOp o) {
        x4::write_project_files(*w.base, w.root / "mod", w.store().edit(id, std::vector<x4::MissionOp>{std::move(o)}, 44));
        w.reload();
    };
    operate({"move", {}, "Step_2:", "", {}, -1});
    CHECK_EQ(order(), std::string("Step_2 Step_1 2"));
    operate({"duplicate", {}, "Step_2:", "", {}, 0});
    CHECK_EQ(order(), std::string("Step_2 Step_3 Step_1 3"));
    CHECK(w.file("mod/md/hilfe.xml").find("EndSignalCue\" value=\"Step_3_Done") != std::string::npos);
    operate({"remove", {}, "Step_2:", "", {}, 0});
    CHECK_EQ(order(), std::string("Step_3 Step_1 2"));
    operate({"values", {{"Step_3" + tasks[1]->values.at(2).key.substr(6), "ice", {}}}, {}, {}, {}, 0});
    CHECK(w.file("mod/md/hilfe.xml").find("ware.ice") != std::string::npos);
    CHECK(throws([&] { operate({"remove", {}, "Step_3:", "", {}, 0}); operate({"remove", {}, "Step_1:", "", {}, 0}); }));
    CHECK(throws([&] { w.store().create(m, 44); }));  // the name is taken

    x4::write_project_files(*w.base, w.root / "mod", w.store().remove(id));
    CHECK(!std::filesystem::exists(w.root / "mod/md/hilfe.xml"));
}

TEST(mission_rewards_by_what_they_mean) {
    World w;
    auto r = w.store().rewards(44);
    CHECK_EQ(r.values.size(), std::size_t(5));
    CHECK_EQ(r.values[1].level + " " + r.values[1].value.text, std::string("level.hard 40.0"));
    auto save = [&](std::vector<x4::MissionChange> c) {
        x4::write_project_files(*w.base, w.root / "mod", w.store().edit_rewards(c, 44));
        w.reload();
    };
    save({{r.values[1].value.key, "50", {}}, {r.values[2].value.key, "30000", {}}});
    CHECK(w.file("mod/md/lib_reward_balancing.xml").find(">50.0f<") != std::string::npos);
    CHECK(w.file("mod/md/lib_reward_balancing.xml").find(">$Value * 30000<") != std::string::npos);
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(2));
    save({{r.values[1].value.key, "40.0", {}}, {r.values[2].value.key, "24000", {}}});
    CHECK(!std::filesystem::exists(w.root / "mod/md/lib_reward_balancing.xml"));
    CHECK(throws([&] { save({{"Reward_Money:actions[1]/set_value[2]@max~0", "9", {}}}); }));  // no number of the page
    // what a level adds is a share: the script keeps its number, people read percent
    auto level = std::find_if(r.values.begin(), r.values.end(), [](auto& x) { return x.value.percent; });
    CHECK(level != r.values.end() && level->value.text == "0.1" && r.values[2].value.unit == "Cr" && !r.values[1].value.percent);
    save({{level->value.key, "0.125", {}}});
    CHECK(w.file("mod/md/lib_reward_balancing.xml").find(">0.125f<") != std::string::npos);
    const auto told = w.store().project_changes(44);
    CHECK_EQ(told.at(0).before + " > " + told.at(0).after, std::string("10 % > 12.5 %"));
}

TEST(mission_conditions_in_words_with_their_things) {
    World w;
    w.put("mod/md/mine.xml", "<mdscript name='Mine'><cues><cue name='A'><conditions><event_object_destroyed object='$Ship'/>"
                             "<check_value value='$Ship.distanceto.{$Station} lt 5km and $Ship.owner == faction.xenon'/><check_value value='$Count == 1'/><check_value value='faction.argon.relationto.{faction.xenon} ge 0.01'/></conditions>"
                             "<actions><create_mission cue='A' name=\"'Mine'\"/></actions></cue></cues></mdscript>");
    w.reload();
    const char* id = "extensions/my_mod/md/mine.xml";
    auto d = *w.store().read(id, 44);
    auto& c = d.cues.at(0).conditions;
    CHECK_EQ(c.size(), std::size_t(4));
    std::string words;
    for (auto& x : c[1].words) words += x.text + "|";
    CHECK_EQ(words, std::string("\xE2\x80\x9EShip\xE2\x80\x9C|: distance to|\xE2\x80\x9EStation\xE2\x80\x9C|is less than|5 km|and|\xE2\x80\x9EShip\xE2\x80\x9C|\xE2\x80\xBA|owner|is|Xenon|"));
    CHECK_EQ(c[1].values.size(), std::size_t(2));
    CHECK_EQ(c[1].values[1].ref + c[1].values[1].text, std::string("factionxenon"));
    // a relation is said and edited in the points of the menus, the script keeps its own number
    CHECK_EQ(c[3].words.back().text, std::string("10"));
    CHECK(c[3].values.back().standing && c[3].values.back().text == "0.01" && !c[1].values[0].standing);
    CHECK(c[2].values.empty());  // a bare 1 is the script's own state
    w.save(id, {{c[1].values[0].key, "8", {}}, {c[1].values[1].key, "argon", {}}});
    CHECK(w.file("mod/md/mine.xml").find("$Ship.distanceto.{$Station} lt 8km and $Ship.owner == faction.argon") != std::string::npos);
    CHECK(throws([&] { w.save(id, {{c[1].values[1].key, "nobody", {}}}); }));
}

TEST(mission_is_changed_by_the_mods_texts_only_where_it_says_a_text_of_the_game_anew) {
    World w;
    auto changed = [&] { return w.store().list(44)[0].modified; };
    w.put("mod/t/0001-l044.xml", "<diff><add sel=\"/language\"><page id='900001'><t id='1'>Mine</t></page></add></diff>");
    w.reload();
    CHECK(!changed());
    // the same page of the game, added to: read and compared
    w.put("mod/t/0001-l044.xml", "<diff><add sel=\"/language/page[@id='200']\"><t id='7777'>New</t></add></diff>");
    w.reload();
    CHECK(!changed());
    for (auto patch : {"<diff><replace sel=\"/language/page[@id='200']/t[@id='1001']/text()\">Other</replace></diff>",
                       "<diff><replace sel=\"//t[@id='1001']/text()\">Other</replace></diff>"}) {
        w.put("mod/t/0001-l044.xml", patch);
        w.reload();
        CHECK(changed());
    }
}

TEST(mission_several_numbers_of_one_condition_take_a_one) {
    // 0 and 1 are the script's own logic and no value to edit: the first number turned into one must not hide the second
    World w;
    w.put("mod/md/two.xml", "<mdscript name='Two'><cues><cue name='A'><conditions><check_value value='$P == 30 or $P == 40 or $P == 50'/></conditions>"
                            "<actions><create_mission cue='A' name=\"'x'\"/></actions></cue></cues></mdscript>");
    w.reload();
    std::vector<x4::MissionChange> changes;
    const char* id = "extensions/my_mod/md/two.xml";
    const auto d = w.store().read(id, 44);
    for (auto& c : d->cues)
        for (auto& k : c.conditions)
            for (auto& v : k.values) changes.push_back({v.key, v.text == "50" ? "7" : "1", v.text});
    CHECK_EQ(changes.size(), std::size_t(3));
    for (int turn = 0; turn < 2; ++turn, std::reverse(changes.begin(), changes.end())) {
        const auto files = w.store().edit(id, changes, 44);
        CHECK_EQ(std::string(files.at(id)->select_node("//check_value/@value").attribute().value()), std::string("$P == 1 or $P == 1 or $P == 7"));
    }
}

TEST(mission_texts_named_elsewhere_stay) {
    World w;
    const char* a = "Offer:actions[1]/do_if[1]/show_notification[1]@text#0";
    const char* b = "Offer:actions[1]/do_if[2]/show_notification[1]@text#0";
    w.save(kId, {{a, "Same", {}}});
    const auto ref = find(*w.store().read(kId, 44), a)->text;
    w.put("mod/.x4kit/menus/shop.json", "{\"title\": \"" + ref + "\"}");
    w.reload();
    // b gets the same words, but names another text now: it is no place of this one
    w.save(kId, {{a, "Other", {}}, {b, "Other", {}}});
    auto d = *w.store().read(kId, 44);
    CHECK(find(d, a)->text != ref);
    CHECK(w.file("mod/t/0001-l044.xml").find(">Same<") != std::string::npos);
    CHECK_EQ(find(d, a)->text, find(d, b)->text);
    std::filesystem::remove(w.root / "mod/.x4kit/menus/shop.json");
    w.reload();
    const char* c = "Offer:actions[1]/do_if[3]/show_notification[1]@text#0";
    w.save(kId, {{a, "New", {}}, {c, "New", {}}});
    CHECK_EQ(find(*w.store().read(kId, 44), b)->display, std::string("Other"));
}

TEST(mission_briefing_follows_the_task) {
    World w;
    x4::MissionStore::NewMission m;
    m.file = "Tour";
    m.values = {{"name", "Tour"}, {"description", "D"}, {"difficulty", "level.easy"}, {"faction", "argon"}, {"relation", "any"},
                {"minimum", "0"}, {"money", "5000"}, {"reputation", "0.01"}};
    m.steps = {{"pause", {{"text", "Wait"}, {"time", "9"}}}, {"visit", {{"text", "Go"}, {"sector", "Cluster_01_Sector001_macro"}}}};
    x4::write_project_files(*w.base, w.root / "mod", w.store().create(m, 44));
    w.reload();
    const char* id = "extensions/my_mod/md/tour.xml";
    auto words = [&](const char* xpath) { return std::string(w.store().document(id)->select_node(xpath).attribute().value()); };
    const char *task = "//set_value[@name='$Task']/@exact", *objective = "//briefing/objective/@customaction", *wait = "//set_objective[@action='objective.wait']/@text";
    const std::string first = words(task);
    w.save(id, {{"Step_1:actions[1]/set_value[1]@exact#0", "Wait now", {}}});
    CHECK_EQ(words(task), first);  // its own copies are no other use of the text
    CHECK_EQ(find(*w.store().read(id, 44), "Step_1:actions[1]/set_value[1]@exact#0")->display, std::string("Wait now"));
    w.save(id, {{"Step_2:actions[1]/set_value[1]@exact#0", "Go now", {}}});
    CHECK_EQ(words("//cue[@name='Step_2']//set_value[@name='$Task']/@exact"), words("//briefing/objective[2]/@customaction"));
    CHECK_EQ(find(*w.store().read(id, 44), "Step_2:actions[1]/set_value[1]@exact#0")->text, words("//briefing/objective[2]/@customaction"));
    CHECK(w.file("mod/t/0001-l044.xml").find(">Go<") == std::string::npos);
    // with a text of its own it takes them along
    w.put("mod/.x4kit/menus/shop.json", "{\"title\": \"" + first + "\"}");
    w.reload();
    w.save(id, {{"Step_1:actions[1]/set_value[1]@exact#0", "Later", {}}});
    CHECK(words(task) != first);
    CHECK_EQ(words(objective), words(task));
    CHECK_EQ(words(wait), words(task));
    // a script formatted by hand is not written for words it has already
    CHECK(w.store().edit(id, std::vector<x4::MissionChange>{{"Step_1:actions[1]/set_value[1]@exact#0", "Later", {}}}, 44).empty());
}
