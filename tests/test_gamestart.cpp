// game starts and loadouts as forms (core/src/entities/gamestarts.cpp), and what the engine learned for them: references
// by macro, elements in the schema's order, going back to the game's values without a leftover
#include <fstream>

#include "check.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/station.h"
#include "x4/xml_diff.h"

namespace {

struct World {
    std::filesystem::path root;
    std::shared_ptr<const x4::GameFs> game, base;
    World() {
        root = std::filesystem::temp_directory_path() / ("x4kit-starts-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        put("version.dat", "800");
        std::vector<x4::CatalogInput> in;
        auto add = [&](const char* path, const char* text) {
            auto src = "src/" + std::to_string(in.size());
            put(src, text);
            in.push_back({path, root / src});
        };
        add("libraries/gamestarts.xml",
            "<gamestarts><groups><group group='1' name='{1,1}'/><group group='2'/><group group='1' name='{1,2}'/></groups>"
            "<gamestart id='fight' name='{1,3}' description='{1,4}' image='gamestart_a' group='1'>"
            "<info><item name='{1,5}' value='{1,6}'/><item/><item name='@player'/></info><cutscene ref='c' voice='v'/>"
            "<location galaxy='g' zone='zone001_cluster_01_sector001_macro'><position x='1' z='2'/></location>"
            "<player macro='hero_macro' money='5000' name='{1,6}'>"
            "<ship macro='ship_a_macro'><loadout><macros><engine macro='engine_a_macro' path='../con_engine_01'/>"
            "<engine macro='engine_a_macro' path='../con_engine_02'/>"
            "<weapon macro='gun_a_macro' path='../con_weapon_01' optional='true'/><shield macro='story_macro' path='../con_shield_01'/></macros>"
            "<virtualmacros><thruster macro='engine_a_macro'/></virtualmacros></loadout></ship>"
            "<inventory><ware ware='knife' amount='1'/></inventory><theme paint='p'/></player></gamestart>"
            "<gamestart id='station' name='{1,3}' group='2'><location station='hq_macro' faction='player'><player disembarked='true'><position x='1'/></player>"
            "<interior room='r'/></location><player macro='hero_macro'><theme paint='p'/></player></gamestart>"
            "<gamestart id='advert'><info/></gamestart></gamestarts>");
        add("libraries/loadouts.xml", "<loadouts><loadout id='basic' macro='ship_a_macro'><macros/></loadout></loadouts>");
        add("libraries/wares.xml",
            "<wares><ware id='knife' name='{1,7}' transport='inventory'/><ware id='fighter' name='{1,8}' transport='ship'><component ref='ship_a_macro'/></ware>"
            "<ware id='engine_a' name='{1,9}' transport='equipment' tags='engine equipment'><component ref='Engine_A_macro'/></ware>"
            "<ware id='module_a' name='{1,9}' transport='container' tags='module'><component ref='m_macro'/></ware>"
            "<ware id='secret' name='{1,9}' transport='equipment' tags='equipment noblueprint'/></wares>");
        add("libraries/character_macros.xml", "<macros><macro name='hero_macro' class='player'><properties><identification name='{1,6}' race='argon' female='true'/></properties></macro>"
                                              "<macro name='npc_macro' class='npc'/></macros>");
        add("libraries/mapdefaults.xml", "<defaults><dataset macro='Cluster_01_Sector001_macro'><properties><identification name='{1,10}'/></properties></dataset></defaults>");
        add("libraries/factions.xml", "<factions><faction id='argon'/><faction id='player'/></factions>");
        add("libraries/races.xml", "<races/>");
        add("libraries/icons.xml", "<icons><icon name='gamestart_a'/><icon name='other'/></icons>");
        add("libraries/people.xml", "<peopledefinitions/>");
        add("libraries/constructionplans.xml", "<plans><plan id='wharf' name='{1,1}'/></plans>");
        add("libraries/god.xml", "<god><stations><station id='hq'><quotas><quota galaxy='1' gamestart='station'/><quota galaxy='1' gamestart='other'/></quotas></station></stations></god>");
        add("index/macros.xml", "<index><entry name='story_macro' value='assets\\story_macro'/></index>");
        add("index/components.xml", "<index/>");
        add("assets/story_macro.xml", "<macros><macro name='story_macro' class='shieldgenerator'><properties><identification name='{1,11}'/></properties></macro></macros>");
        add("t/0001-l044.xml", "<language id='44'><page id='1'><t id='1'>Foundations</t><t id='2'>Vendetta</t><t id='3'>The Warrior</t><t id='4'>A story</t>"
                               "<t id='5'>Name</t><t id='6'>Aman</t><t id='7'>Knife</t><t id='8'>Perseus</t><t id='9'>Engine Mk1</t><t id='10'>Trinity</t>"
                               "<t id='11'>Story Shield</t></page></language>");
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
    void reload() {
        x4::GameFsOptions o;
        o.game = root;
        base = x4::GameFs::open(o);
        o.extension_folders = {root / "mod"};
        game = x4::GameFs::open(o);
    }
    // the files just put become the game's second catalog
    void repack(std::initializer_list<const char*> paths) {
        std::vector<x4::CatalogInput> in;
        for (auto* p : paths) in.push_back({p, root / p});
        x4::write_catalog(root / "02.cat", in);
        reload();
    }
    x4::EntityStore store() const {
        auto index = std::make_shared<const x4::AssetIndex>(x4::AssetIndex::load(*game));
        return x4::EntityStore(game, base, index, "my_mod",
                               [g = game](int l) { return std::make_shared<const x4::TextDb>(x4::TextDb::load(*g, l)); });
    }
    std::size_t save(const x4::EditedFiles& files) {
        std::size_t ops = 0;
        for (auto& p : x4::write_project_files(*base, root / "mod", files)) ops += p.ops;
        reload();
        return ops;
    }
    bool patched() const { return std::filesystem::exists(root / "mod/libraries/gamestarts.xml"); }
};

x4::EntityValue val(std::string text) {
    x4::EntityValue v;
    v.present = !text.empty();
    v.text = std::move(text);
    return v;
}
x4::EntityValue rows(std::vector<std::map<std::string, x4::EntityValue>> r) {
    x4::EntityValue v;
    v.present = true;
    v.rows = std::move(r);
    return v;
}
const x4::EntityKind& start() { return *x4::find_entity_kind("gamestart"); }

}  // namespace

TEST(gamestart_reads_as_a_form) {
    World w;
    auto s = w.store();
    auto list = s.list(start(), 44);
    CHECK_EQ(list.size(), std::size_t(2));  // the advert has no player
    CHECK_EQ(list[0].name, std::string("The Warrior"));
    CHECK_EQ(list[0].group_name, std::string("Foundations"));
    CHECK_EQ(list[0].icon, std::string("gamestart_a"));
    CHECK_EQ(list[1].group_name, std::string());  // its heading has no text
    auto v = s.read(start(), "fight", 44)->values;
    CHECK_EQ(v["ship"].display, std::string("Perseus"));  // a macro, named by the ware that sells it
    CHECK_EQ(v["engines"].rows.at(0)["macro"].display, std::string("Engine Mk1"));  // names compare without case
    CHECK_EQ(v["shields"].rows.at(0)["macro"].display, std::string("Story Shield"));  // nobody sells it: its own file
    CHECK_EQ(v["weapons"].rows.at(0)["macro"].display, std::string());
    CHECK_EQ(v["zone"].display, std::string("Trinity"));  // a zone reads as its sector
    CHECK_EQ(v["character"].display, std::string("Aman"));
}

TEST(gamestart_edits_make_small_patches_and_leave_nothing_behind) {
    World w;
    const auto game = w.store().read(start(), "fight", 44)->values;
    CHECK_EQ(w.save(w.store().edit(start(), "fight", {{"money", val("9000")}}, 44)), std::size_t(1));
    CHECK_EQ(w.save(w.store().edit(start(), "fight", {{"zone", val("")}, {"sector", val("cluster_02_sector001_macro")}}, 44)), std::size_t(3));
    // other equipment, an emptied slot, a ware more, things the start had no element for
    auto engines = rows({{{"slot", val("../con_engine_01")}, {"macro", val("engine_b_macro")}}});
    w.save(w.store().edit(start(), "fight", {{"engines", engines}, {"jobs", val("false")}, {"facts", rows({})}, {"inventory", rows({})},
        {"relations", rows({{{"faction", val("argon")}, {"otherfaction", val("player")}, {"relation", val("0.1")}}})}}, 44));
    auto now = w.store().read(start(), "fight", 44)->values;
    CHECK_EQ(now["engines"].rows.size(), std::size_t(1));
    CHECK_EQ(now["money"].text, std::string("9000"));
    auto doc = w.store().document("libraries/gamestarts.xml");
    auto row = doc->select_node("//gamestart[@id='fight']").node();
    CHECK_EQ(std::string(row.select_node("player/ship/loadout/macros/weapon/@optional").attribute().value()), std::string("true"));
    CHECK_EQ(std::string(row.last_child().name()), std::string("universe"));
    // the game's own values again, all in one save: no trace, also not an empty <universe> or engines behind the weapons
    std::vector<x4::EntityChange> back;
    for (auto& [key, v] : game)
        if (!x4::find_field(start(), key)->readonly) back.push_back({key, v});
    CHECK_EQ(w.save(w.store().edit(start(), "fight", back, 44)), std::size_t(0));
    CHECK(!w.patched());
}

TEST(gamestart_names_places_in_lower_case) {
    // the game looks for them as they are written, among names it keeps in lower case: else it goes back to the menu
    World w;
    w.save(w.store().edit(start(), "fight", {{"sector", val("Cluster_77_Sector001_macro")}}, 44));
    CHECK_EQ(w.store().read(start(), "fight", 44)->values.at("sector").text, std::string("cluster_77_sector001_macro"));
    // one written so before is put right along with any other change
    std::string text = "<diff><add sel=\"/gamestarts\"><gamestart id='own'><location sector='Cluster_1_macro'/><player macro='Hero_macro' name='N'><ship macro='Ship_A_macro'/></player></gamestart></add></diff>";
    w.put("mod/libraries/gamestarts.xml", text);
    w.reload();
    w.save(w.store().edit(start(), "own", {{"money", val("5")}}, 44));
    const auto v = w.store().read(start(), "own", 44)->values;
    CHECK(v.at("sector").text == "cluster_1_macro" && v.at("character").text == "hero_macro" && v.at("ship").text == "ship_a_macro" && v.at("player_name").text == "N");
}

TEST(gamestart_new_elements_take_the_schemas_place) {
    World w;
    w.save(w.store().edit(start(), "station", {{"ship", val("ship_a_macro")}, {"x", val("5")}, {"crew_marines", val("3")},
        {"engines", rows({{{"slot", val("../con_engine_01")}, {"macro", val("engine_a_macro")}}})}}, 44));
    auto doc = w.store().document("libraries/gamestarts.xml");
    auto row = doc->select_node("//gamestart[@id='station']").node();
    CHECK_EQ(std::string(row.child("location").first_child().name()), std::string("position"));
    CHECK_EQ(std::string(row.child("player").first_child().name()), std::string("ship"));
    CHECK_EQ(std::string(row.child("player").last_child().name()), std::string("theme"));
    auto loadout = row.select_node("player/ship/loadout").node();
    CHECK_EQ(std::string(loadout.first_child().name()), std::string("macros"));
    CHECK_EQ(std::string(loadout.child("crew").child("crew").attribute("role").value()), std::string("marine"));
    // clearing the marines takes their element along; the engines stay
    w.save(w.store().edit(start(), "station", {{"crew_marines", val("")}}, 44));
    doc = w.store().document("libraries/gamestarts.xml");
    loadout = doc->select_node("//gamestart[@id='station']/player/ship/loadout").node();
    CHECK(loadout && !loadout.child("crew") && loadout.child("macros"));
}

TEST(gamestart_duplicate_is_complete) {
    World w;
    w.save(w.store().duplicate(start(), "fight", "mine", "My Start", 44));
    auto s = w.store();
    auto doc = s.document("libraries/gamestarts.xml");
    auto a = doc->select_node("//gamestart[@id='fight']").node(), b = doc->select_node("//gamestart[@id='mine']").node();
    CHECK(b);
    for (auto x = a.first_child(), y = b.first_child(); x || y; x = x.next_sibling(), y = y.next_sibling()) CHECK(x && y && x4::xml_equal(x, y));
    auto d = *s.read(start(), "mine", 44);
    CHECK(d.summary.added);
    CHECK_EQ(d.summary.name, std::string("My Start"));
    CHECK_EQ(d.description, std::string());
    CHECK_EQ(d.values["description"].display, std::string("A story"));
    // the copy is edited like any other, and removing it leaves the mod without a patch
    w.save(w.store().edit(start(), "mine", {{"money", val("1")}}, 44));
    CHECK_EQ(w.store().read(start(), "fight", 44)->values["money"].text, std::string("5000"));
    w.save(w.store().remove(start(), "mine"));
    CHECK(!w.patched());
}

TEST(gamestart_references_offer_what_fits) {
    World w;
    auto s = w.store();
    auto blueprints = s.list(*x4::find_entity_kind("blueprint"), 44);
    CHECK_EQ(blueprints.size(), std::size_t(2));  // the module and the engine, not the secret or the ship without a tag
    CHECK_EQ(blueprints[0].kind, std::string("engine"));  // the kind whose page it has
    CHECK_EQ(blueprints[0].macro, std::string("Engine_A_macro"));
    CHECK_EQ(blueprints[1].icon, std::string("module_m_macro"));
    CHECK_EQ(s.list(*x4::find_entity_kind("startgroup"), 44).size(), std::size_t(1));
    CHECK_EQ(s.list(*x4::find_entity_kind("playercharacter"), 44).size(), std::size_t(1));
    CHECK_EQ(s.list(*x4::find_entity_kind("startpicture"), 44).size(), std::size_t(1));
    CHECK_EQ(s.list(*x4::find_entity_kind("loadout"), 44).at(0).group_name, std::string("Perseus"));
}

TEST(gamestart_changes_in_plain_words) {
    World w;
    w.save(w.store().edit(start(), "fight", {{"inventory", rows({{{"ware", val("knife")}, {"amount", val("3")}}})}, {"ship", val("story_macro")}}, 44));
    auto changes = w.store().project_changes(44);
    CHECK_EQ(changes.size(), std::size_t(2));  // the lookup kinds of the same files report nothing of their own
    CHECK_EQ(changes[0].before + " -> " + changes[0].after, std::string("Perseus -> Story Shield"));
    CHECK_EQ(changes[1].before + " -> " + changes[1].after, std::string("1 Knife -> 3 Knife"));
    // equipment that came with another ship is part of that change, and so is the zone a sector replaces
    w.save(w.store().edit(start(), "fight", {{"engines", rows({})}, {"zone", val("")}, {"sector", val("cluster_02_sector001_macro")}}, 44));
    changes = w.store().project_changes(44);
    CHECK_EQ(changes.size(), std::size_t(3));
    CHECK_EQ(changes[0].field + ": " + changes[0].before + " -> " + changes[0].after, std::string("sector: Trinity -> cluster_02_sector001_macro"));
    CHECK(x4::reverts_with(*x4::find_field(start(), "engines"), "ship") && x4::reverts_with(*x4::find_field(start(), "ship"), "ship"));
    CHECK(!x4::reverts_with(*x4::find_field(start(), "ship"), "engines"));
}

TEST(gamestart_copy_gets_the_stations_of_its_original) {
    World w;
    w.save(w.store().duplicate(start(), "station", "mine", "", 44));
    auto s = w.store();
    auto god = s.document("libraries/god.xml");
    CHECK_EQ(god->select_nodes("//quota").size(), std::size_t(3));
    CHECK_EQ(god->select_nodes("//quota[@gamestart='mine'][@galaxy='1']").size(), std::size_t(1));
    auto changes = s.project_changes(44);
    CHECK_EQ(changes.size(), std::size_t(1));  // the station's quota is part of the new start
    CHECK_EQ(changes[0].action, std::string("added"));
    w.save(w.store().remove(start(), "mine"));
    CHECK(!std::filesystem::exists(w.root / "mod/libraries/god.xml"));
    CHECK(!w.patched());
}

TEST(gamestart_leaves_the_station) {
    World w;
    const auto game = w.store().read(start(), "station", 44)->values;
    std::vector<x4::EntityChange> leave, back;
    for (auto& key : {"aboard", "interior", "at_station", "at_faction"}) {
        leave.push_back({key, {}});
        back.push_back({key, game.at(key)});
    }
    w.save(w.store().edit(start(), "station", leave, 44));
    auto changes = w.store().project_changes(44);
    CHECK_EQ(changes.size(), std::size_t(1));  // one thing to take back
    CHECK_EQ(changes[0].field, std::string("aboard"));
    auto doc = w.store().document("libraries/gamestarts.xml");
    auto place = doc->select_node("//gamestart[@id='station']/location").node();
    CHECK(place && !place.first_child() && !place.first_attribute());
    w.save(w.store().edit(start(), "station", back, 44));  // with the positions the form does not show
    CHECK(!w.patched());
}

TEST(gamestart_copy_joins_the_scripts_of_its_original) {
    World w;
    const std::string script =
        "<mdscript name='GS'><cues><cue name='Start' namespace='this' module='fight'><conditions><event_cue_signalled cue='x'/></conditions>"
        "<actions><do_if value=\"not player.module == 'fight' and $a\"/></actions></cue>"
        "<cue name='Bare' module='fight'><actions/></cue><cue name='Other' module='station'/>"
        "<cue name='Story'><conditions><check_value value=\"player.module != 'fight' or (player.module=='station')\"/></conditions></cue></cues></mdscript>";
    w.put("md/gs.xml", script);
    w.put("md/silent.xml", "<mdscript name='S'><cues><cue name='A'/></cues></mdscript>");
    w.repack({"md/gs.xml", "md/silent.xml"});
    auto at = [&](const char* path) {
        auto doc = w.store().document("md/gs.xml");
        return std::string(doc->select_node(path).attribute().value());
    };
    w.save(w.store().duplicate(start(), "fight", "one", "", 44));
    w.save(w.store().duplicate(start(), "one", "two", "", 44));  // a copy of a copy joins as well
    CHECK(!std::filesystem::exists(w.root / "mod/md/silent.xml"));
    CHECK_EQ(at("//cue[@name='Start']/@module"), std::string());
    CHECK_EQ(at("//cue[@name='Start']/conditions/check_value/@value"),
             std::string("(player.module == 'fight' or (player.module == 'one' or player.module == 'two'))"));
    CHECK_EQ(at("//do_if/@value"), std::string("not (player.module == 'fight' or (player.module == 'one' or player.module == 'two')) and $a"));
    CHECK_EQ(at("//cue[@name='Story']//check_value/@value"),
             std::string("(player.module != 'fight' and (player.module != 'one' and player.module != 'two')) or (player.module=='station')"));
    CHECK_EQ(at("//cue[@name='Other']/@module"), std::string("station"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(2));  // the two starts, not the script
    // they leave without a trace, the first copy before its own copy
    w.save(w.store().remove(start(), "one"));
    CHECK_EQ(at("//do_if/@value"), std::string("not (player.module == 'fight' or player.module == 'two') and $a"));
    w.save(w.store().remove(start(), "two"));
    CHECK(!std::filesystem::exists(w.root / "mod/md/gs.xml"));
    // only what the form shows, when asked for
    w.save(w.store().duplicate(start(), "fight", "bare", "", 44, {"scripts", "facts"}));
    CHECK(!std::filesystem::exists(w.root / "mod/md/gs.xml"));
    CHECK(w.store().read(start(), "bare", 44)->values["facts"].rows.empty());
}

TEST(gamestart_further_ships_and_modifications) {
    World w;
    auto engines = rows({{{"slot", val("../con_engine_01")}, {"macro", val("engine_a_macro")}}});
    w.save(w.store().edit(start(), "fight", {
        {"property_ships", rows({{{"id", val("ship_1")}, {"ship", val("ship_a_macro")}, {"count", val("2")}, {"engines", engines}, {"sector", val("cluster_01_sector001_macro")}, {"x", val("5")},
                                  {"pilot_race", val("argon")}, {"pilot_name", val("Ada")}, {"skill_piloting", val("12")}, {"people", val("crew")},
                                  {"cargo", rows({{{"ware", val("energycells")}, {"amount", val("50")}}})}}})},
        {"property_stations", rows({{{"id", val("station_1")}, {"macro", val("s_macro")}, {"plan", val("wharf")}, {"manager_race", val("argon")}, {"skill_management", val("9")}, {"yaw", val("90")}}})},
        {"paint", val("blue")}, {"mod_ship", val("m")}, {"mod_weapon", val("n")}, {"skill_piloting", val("9")}}, 44));
    auto doc = w.store().document("libraries/gamestarts.xml");
    auto ship = doc->select_node("//gamestart[@id='fight']/player/property/ship").node();
    CHECK_EQ(std::string(ship.first_child().name()), std::string("location"));  // the schema's order
    CHECK_EQ(std::string(ship.last_child().name()), std::string("people"));
    auto pilot = ship.child("pilot");  // a further ship has its own, as the first one
    CHECK_EQ(std::string(pilot.next_sibling().name()), std::string("people"));
    CHECK_EQ(std::string(pilot.attribute("race").value()) + "/" + pilot.attribute("name").value(), std::string("argon/{917464,1}"));
    CHECK_EQ(std::string(pilot.select_node("skills/skill[@type='piloting']/@value").attribute().value()), std::string("12"));
    CHECK_EQ(std::string(ship.previous_sibling().name()), std::string("station"));
    CHECK_EQ(std::string(ship.select_node("cargo/ware[@ware='energycells']/@amount").attribute().value()), std::string("50"));
    CHECK_EQ(std::string(ship.child("cargo").next_sibling().name()), std::string("pilot"));
    auto manager = ship.previous_sibling().last_child();  // the schema's order: location, construction, cargo, manager
    CHECK_EQ(std::string(manager.name()) + "/" + manager.attribute("race").value(), std::string("manager/argon"));
    CHECK_EQ(std::string(manager.select_node("skills/skill[@type='management']/@value").attribute().value()), std::string("9"));
    CHECK_EQ(std::string(ship.previous_sibling().select_node("location/rotation/@yaw").attribute().value()), std::string("90"));
    auto own = doc->select_node("//gamestart[@id='fight']/player/ship").node();
    CHECK_EQ(std::string(own.child("modification").child("equipment").first_child().name()), std::string("weapon"));
    auto d = *w.store().read(start(), "fight", 44);
    CHECK_EQ(d.values["property_ships"].rows.at(0)["sector"].display, std::string("Trinity"));
    CHECK_EQ(d.values["property_ships"].rows.at(0)["engines"].rows.at(0)["macro"].display, std::string("Engine Mk1"));
    CHECK_THROWS(w.store().edit(start(), "fight", {{"skill_piloting", val("16")}}, 44));
    std::vector<x4::EntityChange> back;
    for (auto key : {"property_ships", "property_stations", "paint", "mod_ship", "mod_weapon", "skill_piloting"}) back.push_back({key, d.game_values[key]});
    w.save(w.store().edit(start(), "fight", back, 44));
    CHECK(!w.patched());
}

TEST(gamestart_numbers_of_a_faction_in_percent) {
    World w;
    auto quota = [&](const char* tag, const char* factor) { return std::map<std::string, x4::EntityValue>{{"faction", val("argon")}, {"tag", val(tag)}, {"factor", val(factor)}}; };
    // one faction, once for each tag; the file keeps its factor
    w.save(w.store().edit(start(), "fight", {{"quota_jobs", rows({quota("trader", "2"), quota("miner", "0.5")})}, {"intro", val("gamestart3")}}, 44));
    auto doc = w.store().document("libraries/gamestarts.xml");
    auto row = doc->select_node("//gamestart[@id='fight']").node();
    CHECK_EQ(row.select_nodes("universe/jobs/quotas/quota[@faction='argon']").size(), std::size_t(2));
    CHECK_EQ(std::string(row.select_node("universe/jobs/quotas/quota[@tag='miner']/@factor").attribute().value()), std::string("0.5"));
    CHECK_THROWS(w.store().edit(start(), "fight", {{"quota_jobs", rows({quota("trader", "-1")})}}, 44));
    CHECK_THROWS(w.store().edit(start(), "fight", {{"at_docked", val("perhaps")}}, 44));
    // the camera flight can be taken out again, and so can the film
    w.save(w.store().edit(start(), "fight", {{"quota_jobs", rows({})}, {"intro", val("")}}, 44));
    CHECK(!w.patched());
    w.save(w.store().edit(start(), "fight", {{"cutscene", val("")}}, 44));
    CHECK_EQ(w.store().read(start(), "fight", 44)->values["cutscene"].text, std::string());
}

TEST(tasks_and_their_settings) {
    World w;
    w.put("aiscripts/patrol.xml", "<aiscript name='p'><order id='Patrol' name='{1,3}'><params>"
          "<param name='maxbuy' type='number' default='0' text='{1,7}' comment='c'><input_param name='min' value='1'/><input_param name='max' value='[x].max'/></param>"
          "<param type='bool'/></params></order></aiscript>");
    w.put("aiscripts/helper.xml", "<aiscript name='h'/>");
    w.put("aiscripts/broken.xml", "<aiscript><order id=");
    w.repack({"aiscripts/patrol.xml", "aiscripts/helper.xml", "aiscripts/broken.xml"});
    auto orders = *w.store().orders();
    CHECK_EQ(orders.size(), std::size_t(1));
    CHECK_EQ(orders[0].params.size(), std::size_t(1));
    CHECK(orders[0].params[0].min == 1 && !orders[0].params[0].max);
}

// "New" without a template: the plain start of the game's editor, less what makes it the editor's
TEST(gamestart_new_is_plain) {
    World w;
    auto s = w.store();
    x4::EntityKind kind = start();
    CHECK_EQ(kind.blank, std::string("custom_creative"));
    kind.blank = "fight";  // (the test's world has no editor)
    kind.blank_without = {"@description", "player/inventory", "cutscene", "nothing/here"};
    w.save(s.create(kind, "mine", "My Start", 44));
    auto doc = w.store().document("libraries/gamestarts.xml");
    auto mine = doc->select_node("//gamestart[@id='mine']").node(), fight = doc->select_node("//gamestart[@id='fight']").node();
    CHECK(mine && !mine.attribute("description") && !mine.child("player").child("inventory") && mine.child("player").child("ship") && !mine.child("cutscene"));
    CHECK(fight.attribute("description") && fight.child("player").child("inventory"));
    CHECK_THROWS(w.store().create(kind, "other", "", 44));
    CHECK_THROWS(w.store().create(kind, "mine", "Again", 44));
    w.save(w.store().remove(start(), "mine"));
    CHECK(!w.patched());
}

// how a module of a station plan is turned: up is a positive tilt, to the right a positive roll; <rotation> wins
TEST(plan_place_turns_as_the_game) {
    pugi::xml_document d;
    d.load_string("<plan><entry><offset><position x='1' y='2' z='3'/><rotation pitch='90'/></offset></entry><entry><offset><rotation roll='90'/><quaternion qy='1' qw='0'/></offset></entry>"
                  "<entry><offset><rotation yaw='90'/></offset></entry><entry><offset><quaternion qy='1' qw='0'/></offset></entry><entry/><entry><offset><rotation yaw='nan'/></offset></entry></plan>");
    std::vector<std::array<float, 3>> front, up;
    for (auto e : d.child("plan").children("entry")) {
        x4::Transform t = x4::plan_place(e);
        t.pos = {0, 0, 0};
        front.push_back(t.apply({0, 0, 1})), up.push_back(t.apply({0, 1, 0}));
    }
    auto is = [](const std::array<float, 3>& a, float x, float y, float z) { return std::abs(a[0] - x) + std::abs(a[1] - y) + std::abs(a[2] - z) < 1e-4f; };
    CHECK(is(front[0], 0, 1, 0) && is(up[1], 1, 0, 0) && is(front[1], 0, 0, 1) && is(front[2], 1, 0, 0) && is(front[3], 0, 0, -1) && is(front[4], 0, 0, 1) && is(front[5], 0, 0, 1));
    CHECK_EQ(x4::plan_place(d.child("plan").child("entry")).pos[2], 3.0f);
}

namespace {
std::string settled(const char* xml) {
    pugi::xml_document d;
    d.load_string(xml);
    x4::settle_plan(d.document_element());
    std::string out;
    for (auto e : d.document_element().children("entry")) {
        out += std::string(e.attribute("index").value()) + e.attribute("macro").value();
        if (e.child("predecessor")) out += std::string("-") + e.child("predecessor").attribute("index").value();
        else if (e.attribute("connection")) out += "?";
        out += " ";
    }
    return out;
}
}  // namespace

TEST(settle_plan_numbers_in_order) {
    // as the game has them: nothing changes
    CHECK_EQ(settled("<plan><entry index='1' macro='a'/><entry index='2' macro='b' connection='x'><predecessor index='1' connection='y'/></entry></plan>"), std::string("1a 2b-1 "));
    // a neighbour that went lets go; the numbers close up
    CHECK_EQ(settled("<plan><entry index='1' macro='a'/><entry index='3' macro='c' connection='x'><predecessor index='2' connection='y'/></entry>"
                     "<entry index='4' macro='d' connection='x'><predecessor index='3' connection='y'/></entry></plan>"), std::string("1a 2c 3d-2 "));
    // hung at one further down: that one comes first
    CHECK_EQ(settled("<plan><!-- c --><entry index='1' macro='a' connection='x'><predecessor index='3' connection='y'/></entry><entry index='2' macro='b'/><entry index='3' macro='c'/></plan>"),
             std::string("1c 2a-1 3b "));
    // a ring, itself, half a joint
    CHECK_EQ(settled("<plan><entry index='1' macro='a' connection='x'><predecessor index='2' connection='y'/></entry><entry index='2' macro='b' connection='x'><predecessor index='1' connection='y'/></entry></plan>"),
             std::string("1b 2a-1 "));
    CHECK_EQ(settled("<plan><entry index='1' macro='a' connection='x'><predecessor index='1' connection='y'/></entry><entry index='2' macro='b'><predecessor index='1' connection='y'/></entry></plan>"),
             std::string("1a 2b "));
    CHECK_EQ(settled("<plan/>"), std::string());
}

TEST(stationplan_new_and_edited) {
    World w;
    x4::EntityKind kind = *x4::find_entity_kind("stationplan");
    CHECK_EQ(kind.blank, std::string("arg_tradestation"));
    kind.blank = "wharf";  // (the test's world has no other)
    w.save(w.store().create(kind, "mine", "My Station", 44));
    auto cell = [](std::string text) { x4::EntityValue v; v.present = true, v.text = std::move(text); return v; };
    x4::EntityValue modules;
    modules.rows = {{{"index", cell("1")}, {"macro", cell("m_macro")}, {"x", cell("10")}, {"turned", cell("0 0 0")}},
                    {{"index", cell("7")}, {"macro", cell("m_macro")}, {"connection", cell("snap1")}, {"to", cell("1")}, {"to_connection", cell("snap2")}, {"yaw", cell("90")}, {"z", cell("-5.5")}}};
    x4::EditedFiles files = w.store().edit(kind, "mine", {{"modules", modules, {}}}, 44);
    w.save(std::move(files));
    auto doc = w.store().document("libraries/constructionplans.xml");
    auto mine = doc->select_node("//plan[@id='mine']").node();
    auto second = mine.child("entry").next_sibling("entry");
    CHECK_EQ(second.attribute("index").as_int(), 2);
    CHECK_EQ(std::string(second.first_child().name()) + second.first_child().attribute("index").value(), std::string("predecessor1"));
    CHECK_EQ(std::string(second.child("offset").first_child().name()), std::string("position"));
    CHECK(!mine.child("entry").child("offset").child("rotation") && second.child("offset").child("rotation").attribute("yaw").as_int() == 90);
    // the first goes: the other stands by itself
    modules.rows.erase(modules.rows.begin());
    modules.rows[0]["index"] = cell("2");
    w.save(w.store().edit(kind, "mine", {{"modules", modules, {}}}, 44));
    doc = w.store().document("libraries/constructionplans.xml");
    mine = doc->select_node("//plan[@id='mine']").node();
    CHECK(mine.child("entry").attribute("index").as_int() == 1 && !mine.child("entry").child("predecessor") && !mine.child("entry").attribute("connection") && !mine.child("entry").next_sibling("entry"));
    // one without a place of its own is turned (the first module of the player's headquarters has none)
    modules.rows = {{{"index", cell("5")}, {"macro", cell("m_macro")}, {"turned", cell("")}}};
    w.save(w.store().edit(kind, "mine", {{"modules", modules, {}}}, 44));
    CHECK(!w.store().document("libraries/constructionplans.xml")->select_node("//plan[@id='mine']/entry/offset").node());
    modules.rows[0]["index"] = cell("1"), modules.rows[0]["yaw"] = cell("45");
    w.save(w.store().edit(kind, "mine", {{"modules", modules, {}}}, 44));
    CHECK_EQ(w.store().document("libraries/constructionplans.xml")->select_node("//plan[@id='mine']/entry/offset/rotation").node().attribute("yaw").as_int(), 45);
    // shields before turrets, as in every plan of the game; none left: no empty <upgrades> stays
    x4::EntityValue guns, shields;
    guns.rows = {{{"group", cell("g1")}, {"macro", cell("gun_macro")}, {"exact", cell("2")}}};
    shields.rows = {{{"group", cell("g1")}, {"macro", cell("shield_macro")}, {"exact", cell("1")}}};
    modules.rows[0]["turrets"] = guns, modules.rows[0]["shields"] = shields;
    w.save(w.store().edit(kind, "mine", {{"modules", modules, {}}}, 44));
    doc = w.store().document("libraries/constructionplans.xml");
    auto groups = doc->select_node("//plan[@id='mine']/entry/upgrades/groups").node();
    CHECK_EQ(std::string(groups.first_child().name()) + groups.last_child().name() + groups.last_child().attribute("exact").value(), std::string("shieldsturrets2"));
    modules.rows[0]["turrets"].rows.clear(), modules.rows[0]["shields"].rows.clear();
    w.save(w.store().edit(kind, "mine", {{"modules", modules, {}}}, 44));
    CHECK(!w.store().document("libraries/constructionplans.xml")->select_node("//plan[@id='mine']/entry/upgrades").node());
}
