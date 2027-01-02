// entities as forms: values from the merged game, edits back into documents, the patch they make
#include <set>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <functional>

#include <nlohmann/json.hpp>

#include "check.h"
#include "x4/catalog.h"
#include "x4/entity.h"
#include "x4/model.h"
#include "x4/error.h"
#include "x4/map.h"
#include "x4/map_edit.h"
#include "x4/mission.h"
#include "x4/model.h"
#include "x4/project.h"
#include "x4/faction.h"
#include "x4/effect.h"
#include "x4/film.h"
#include "x4/in_save.h"
#include "x4/diplomacy_event.h"
#include "x4/terraform_world.h"
#include "x4/report.h"
#include "x4/ship.h"
#include "x4/sky.h"
#include "x4/sound_file.h"
#include "x4/voice.h"
#include "x4/sky_json.h"
#include "x4/ani.h"
#include "x4/image.h"
#include "x4/material.h"
#include "x4/texture.h"
#include "x4/xmf.h"
#include "../core/src/own_meshes.h"
#include "x4/xml_diff.h"

namespace {

struct World {
    std::filesystem::path root;
    std::shared_ptr<const x4::GameFs> game, base;
    World() {
        root = std::filesystem::temp_directory_path() / ("x4kit-entity-" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        std::filesystem::remove_all(root);
        put("version.dat", "800");
        std::vector<x4::CatalogInput> in;
        auto add = [&](const char* path, const char* text) {
            auto src = "src/" + std::to_string(in.size());
            put(src, text);
            in.push_back({path, root / src});
        };
        add("libraries/wares.xml",
            "<wares><ware id='cells' name='{20201,1}' group='energy' transport='container' volume='1'>"
            "<price min='10' average='16' max='22'/><production time='60' amount='100' method='default' name='{20206,1}'>"
            "<primary><ware ware='ice' amount='5'/></primary><effects><effect type='work'/></effects></production>"
            "<owner faction='argon'/></ware><ware id='ice' name='{20201,2}' transport='solid'/>"
            "<ware id='ship_a' name='{20101,1}' transport='ship'><component ref='ship_a_macro'/></ware>"
            "<ware id='seta' name='{20201,2}' transport='research' tags='research' sortorder='100'><research time='60'><primary><ware ware='cells' amount='5'/></primary></research></ware></wares>");
        add("libraries/waregroups.xml", "<groups><group id='energy' name='{20215,1}'/></groups>");
        add("libraries/factions.xml", "<factions><faction id='argon' name='{20203,1}'><color ref='f'/></faction>"
            "<faction id='antigone' name='{20203,1}'><licences><licence type='capitalship' minrelation='0.1' precursor='x'/>"
            "<licence type='police' minrelation='0.01'/><licence type='capitalship' factions='argon'/></licences></faction></factions>");
        add("libraries/jobs.xml",
            "<jobs><job id='patrol' name='{20201,1}'><category faction='argon' tags='[military, fighter]' size='ship_s'/>"
            "<quota galaxy='3'/><orders><order order='Patrol' default='true'><param name='range' value='class.sector'/></order></orders>"
            "<ship><select faction='argon' tags='[military, fighter]' size='ship_s'/></ship></job>"
            "<job id='traffic'><masstraffic ref='x'/></job></jobs>");
        add("libraries/modulegroups.xml", "<groups><group name='prod_a'><select macro='ship_a_macro'/></group></groups>");
        add("libraries/modules.xml",
            "<modules><module id='prod_a' group='prod_a'><category faction='[argon, teladi]'/><compatibilities>"
            "<production ref='other' chance='50'/><production ware='ice' chance='20'/></compatibilities></module>"
            "<module id='prod_b' group='prod_a'><category faction='argon'><extension faction='[split, freesplit]' hidden='1'/><note/>"
            "<extension faction='boron' race='boron' hidden='2'/><extension hidden='3'/></category></module></modules>");
        add("libraries/mapdefaults.xml",
            "<defaults><dataset macro='Cluster_01_macro'><properties><identification name='{20201,1}(Cells)'/></properties></dataset>"
            "<dataset macro='Cluster_01_Sector001_macro'><properties><identification name='{20201,2}'/><area sunlight='1.5' economy='0.5' security='0.25'/></properties></dataset>"
            "<dataset macro='Cluster_02_Sector001_macro'><properties><identification name='{20101,1}'/><area sunlight='1'/></properties></dataset>"
            "<dataset macro='Cluster_02_macro'><properties><area sunlight='3' security='0.75'/><sounds><music ref='m2'/></sounds><system><planets><planet part='p2'/></planets></system></properties></dataset><dataset macro='demo_Cluster_01_macro'/></defaults>");
        add("libraries/equipmentmods.xml", "<equipmentmods><weapon><damage ware='seta' quality='1' min='1.1' max='1.2'><bonus chance='1' max='1'><!-- one --><cooling min='0.7' max='0.8'/>"
            "<reload min='0.9' max='2' weight='3'/></bonus></damage></weapon></equipmentmods>");
        add("libraries/region_definitions.xml", "<regions><region name='rocks'><resources><resource ware='ice' yield='low'/></resources></region></regions>");
        add("libraries/regionobjectgroups.xml", "<groups/>");
        add("libraries/god.xml",
            "<god><stations><station id='a' owner='argon'><location class='zone' macro='zone_a_macro'/></station>"
            "<station id='b' owner='ownerless'><location class='sector' macro='cluster_02_sector001_macro'/></station>"
            "<station id='c' owner='player'><location class='sector' macro='cluster_02_sector001_macro'/></station></stations></god>");
        add("libraries/colors.xml", "<colormap><colors><color id='blue' r='1' g='2' b='300'/></colors><mappings><mapping id='f' ref='blue'/></mappings></colormap>");
        add("maps/xu_ep2_universe/galaxy.xml",
            "<macros><macro name='XU_EP2_universe_macro' class='galaxy'><connections>"
            "<connection name='Cluster_01_connection' ref='clusters'><macro ref='Cluster_01_macro' connection='galaxy'/></connection>"
            "<connection name='Cluster_02_connection' ref='clusters'><offset><position x='15000000' y='0' z='8660000'/></offset><macro ref='Cluster_02_macro' connection='galaxy'/></connection>"
            "<connection name='Gate' ref='destination' path='../Cluster_01_connection/S1_connection/Z/g'>"
            "<macro connection='destination' path='../../../cluster_02_connection/S1_connection/Z/g'/></connection>"
            "<connection name='Broken' ref='destination' path='../nowhere'><macro path=''/></connection>"
            "</connections></macro></macros>");
        add("maps/xu_ep2_universe/clusters.xml",
            "<macros><macro name='Cluster_01_macro' class='cluster'><connections><connection ref='content'><macro><component connection='space' ref='sky_01'/></macro></connection>"
            "<connection name='S1_connection' ref='sectors'><macro ref='Cluster_01_Sector001_macro'/></connection>"
            "<connection name='R' ref='regions'><macro name='r'><properties><region ref='rocks'/></properties></macro></connection></connections></macro>"
            "<macro name='Cluster_02_macro' class='cluster'><connections><connection ref='content'><macro><component connection='space' ref='sky_02'/></macro></connection>"
            "<connection name='S1_connection' ref='sectors'><macro ref='Cluster_02_Sector001_macro'/></connection></connections></macro></macros>");
        add("maps/xu_ep2_universe/sectors.xml",
            "<macros><macro name='Cluster_01_Sector001_macro' class='sector'><connections><connection name='z' ref='zones'>"
            "<macro ref='Zone_A_macro'/></connection></connections></macro><macro name='Cluster_02_Sector001_macro' class='sector'/></macros>");
        add("maps/xu_ep2_universe/zones.xml", "<macros><macro name='Zone_A_macro' class='zone'><connections><connection name='g' ref='gates'/></connections></macro></macros>");
        add("libraries/highwayconfigurations.xml",
            "<highwayconfigurations><configurations><configuration id='ringlocal'><tubeconfiguration ref='tube'/><entryandexitgateconfiguration ref='ends'/></configuration></configurations>"
            "<tubeconfigurations><tubeconfiguration id='tube' adsignmacroname='adsign_gen_signholder_02_macro'/></tubeconfigurations>"
            "<entryandexitgateconfigurations><entryandexitgateconfiguration id='ends' entrygate='he_gen_localhighway_entrance_01_macro' exitgate='he_gen_localhighway_exit_01_macro'/></entryandexitgateconfigurations></highwayconfigurations>");
        add("libraries/icons.xml", "<icons><icon name='ship_*' texture='pics\\*.tga'/></icons>");
        add("pics/ship_a_macro.gz", "x");
        add("libraries/races.xml", "<races/>");
        add("libraries/regionyields.xml", "<regionyields><boundaries><boundary id='sphere_tiny'/></boundaries><yields><yield id='low'/></yields><gatherspeeds><gatherspeed id='slow'/></gatherspeeds></regionyields>");
        add("index/macros.xml", "<index><entry name='ship_a_macro' value='assets\\ship_a_macro'/><entry name='xu_ep2_universe_macro' value='maps\\xu_ep2_universe\\galaxy'/>"
            "<entry name='cluster_01_sector*' value='maps\\xu_ep2_universe\\sectors'/><entry name='cluster_02_sector*' value='maps\\xu_ep2_universe\\sectors'/><entry name='zone_*' value='maps\\xu_ep2_universe\\zones'/><entry name='cluster_*' value='maps\\xu_ep2_universe\\clusters'/></index>");
        add("index/components.xml", "<index/>");
        add("assets/ship_a_macro.xml",
            "<macros><macro name='ship_a_macro' class='ship_s'><properties><identification name='{20101,1}'/><hull max='3100'/></properties></macro></macros>");
        add("libraries/sound_library.xml", "<soundlibrary><sound id='20101_normal' is3d='1'><sample start='voice\\20101\\normal'/><effects/></sound></soundlibrary>");
        add("t/0001-l044.xml", "<language id='44'><page id='20201'><t id='1'>Energy Cells</t><t id='2'>Ice</t></page>"
                               "<page id='20101'><t id='1'>Nova</t></page><page id='20203'><t id='1'>Argon</t></page></language>");
        add("t/0001-l049.xml", "<language id='49'><page id='20201'><t id='1'>Energiezellen</t><t id='2'>Eis</t></page>"
                               "<page id='20101'><t id='1'>Nova</t></page><page id='20203'><t id='1'>Argonen</t></page></language>");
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
        if (std::filesystem::exists(root / "ext")) o.extension_dirs = {root / "ext"};  // mods by others
        base = x4::GameFs::open(o);
        o.extension_folders = {root / "mod"};
        game = x4::GameFs::open(o);
    }
    x4::EntityStore store() const {
        auto index = std::make_shared<const x4::AssetIndex>(x4::AssetIndex::load(*game));
        return x4::EntityStore(game, base, index, "my_mod",
                               [g = game](int l) { return std::make_shared<const x4::TextDb>(x4::TextDb::load(*g, l)); });
    }
    // as the editor saves: each edited document becomes the project's patch
    std::size_t save(const x4::EditedFiles& files) {
        std::size_t ops = 0;
        const auto left_over = store().unused_texts(files);
        for (auto& p : x4::write_project_files(*base, root / "mod", files)) ops += p.ops;
        x4::write_project_files(*base, root / "mod", left_over);
        reload();
        return ops;
    }
};

x4::EntityValue val(std::string text) {
    x4::EntityValue v;
    v.present = true;
    v.text = std::move(text);
    return v;
}

const x4::EntityKind& kind(const char* id) { return *x4::find_entity_kind(id); }

}  // namespace

TEST(entity_makes_a_faction_that_lives_and_takes_it_out_again) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const char* text) {
        const auto src = "more/" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/factions.xml", "<factions><faction id='argon' name='{20203,1}' policefaction='argon'><color ref='f'/><licences><licence type='ship' factions='teladi'/></licences>"
                                  "<relations><relation faction='teladi' relation='0.2'/></relations></faction>"
                                  "<faction id='teladi' name='{20203,1}'><licences><licence type='ship' factions='argon'/></licences><relations><relation faction='argon' relation='0.2'/></relations></faction>"
                                  "<faction id='argonaut' name='{20203,1}'/></factions>");
    add("libraries/ships.xml", "<ships><ship id='argon_miner' group='g'><category faction='[argon, teladi]' size='ship_m'/></ship><ship id='tel_x'><category faction='argonaut'/></ship></ships>");
    add("libraries/god.xml",
        "<god><stations><station id='def' owner='argon'><quotas><quota galaxy='1' zone='1'/></quotas><location class='zone' macro='zone_a_macro'/><station><select faction='argon' tags='[defence]'/></station></station>"
        "<station id='yard_argon' owner='argon'><quotas><quota galaxy='1'/></quotas><location class='sector' macro='cluster_01_sector001_macro'/><position x='1' y='2' z='3'/>"
        "<station><select faction='argon' tags='[shipyard]'/></station></station></stations>"
        "<products><product id='arg_ice' ware='ice' owner='argon'><quotas><quota galaxy='5'/></quotas><location class='galaxy' macro='g' faction='argon'/><module><select ware='ice' faction='argon'/></module></product></products></god>");
    add("libraries/jobs.xml",
        "<jobs><job id='argon_guard'><category faction='argon' tags='[military]'/><quota galaxy='10' maxgalaxy='0'/><location class='galaxy' faction='[argon, teladi]'/>"
        "<subordinates><subordinate job='argon_wing'/></subordinates><ship><select faction='argon'/><owner exact='argon'/></ship></job>"
        "<job id='argon_wing' startactive='false'><category faction='argon'/><quota wing='2'/><location class='galaxy'/><ship><select faction='argon'/><owner exact='argon'/></ship></job>"
        "<job id='argon_story' startactive='false'><category faction='argon'/><location class='galaxy'/></job>"
        "<job id='argon_there'><category faction='argon'/><location class='sector' macro='cluster_01_sector001_macro'/></job></jobs>");
    add("md/factionlogic.xml", "<mdscript name='FactionLogic'><cues><cue name='All'><cues><cue name='ArgonLogic'><cues><cue name='ArgonManager' ref='Manager'><param name='Faction' value='faction.argon'/>"
                               "<param name='PreferredHQSpaceMacro' value='macro.cluster_01_macro' comment='Home'/><param name='ExcludedSectorMacros' value='[macro.x]'/></cue></cues></cue></cues></cue></cues></mdscript>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    const auto kind = x4::find_entity_kind("faction");
    {
        auto s = w.store();
        const auto all = x4::faction_templates(s, 44);
        CHECK(all.size() == 1 && all[0].id == "argon" && all[0].jobs == 2 && all[0].factories == 1 && all[0].stations == std::vector<std::string>{"shipyard"});
        x4::NewFaction what{"guild", "Free Guild", "FRG", "", "argon", {"Cluster_02_Sector001_macro"}, 200, 100, 0, 0.25};
        for (auto wrong : {"Guild", "1st", "gu ild", ""}) {
            auto bad = what;
            bad.id = wrong;
            CHECK_THROWS(x4::add_faction(s, bad, 44));
        }
        auto nowhere = what, twice = what, other = what;
        nowhere.sectors = {"no_such_macro"}, twice.sectors.push_back("cluster_02_sector001_macro"), other.like = "teladi";
        CHECK_THROWS(x4::add_faction(s, nowhere, 44));
        CHECK_THROWS(x4::add_faction(s, twice, 44));
        CHECK_THROWS(x4::add_faction(s, other, 44));
        auto chosen = what, elsewhere = what, unknown = what;
        using Start = x4::StartStation;
        chosen.stations = std::vector{Start{"shipyard", "cluster_02_sector001_macro"}, Start{"shipyard", "Cluster_02_Sector001_macro"}};
        elsewhere.stations = std::vector{Start{"defence", "cluster_01_sector001_macro"}}, unknown.stations = std::vector{Start{"wharf", "Cluster_02_Sector001_macro"}};
        CHECK_THROWS(x4::add_faction(s, elsewhere, 44));
        CHECK_THROWS(x4::add_faction(s, unknown, 44));
        {
            const auto two = x4::add_faction(s, chosen, 44);
            const auto& god = two.files.at("libraries/god.xml");
            CHECK(two.stations == 2 && god->select_node("//station[@id='guild_shipyard_1']") && god->select_node("//station[@id='guild_shipyard_1_2']") && !god->select_node("//station[contains(@id, 'guild_defence')]"));
        }
        const auto split = x4::suggested_stations({"x", "X", {"shipyard", "wharf", "equipmentdock"}}, {"a", "b"});
        CHECK(split.size() == 5 && split[1].kind == "defence" && split[1].sector == "b" && split[3].kind == "wharf" && split[3].sector == "b" && split[4].sector == "a");
        const auto made = x4::add_faction(s, what, 44);
        CHECK(made.stations == 2 && made.factories == 1 && made.jobs == 2 && made.ships == 1);
        w.save(made.files);
    }
    auto s = w.store();
    auto row = [&](const char* file, const char* path) { return s.document(file)->select_node(path).node(); };
    auto value = [&](const char* file, const char* path) { return std::string(s.document(file)->select_node(path).attribute().value()); };
    CHECK(value("libraries/factions.xml", "//faction[@id='guild']/@policefaction") == "guild");
    CHECK(value("libraries/factions.xml", "//faction[@id='guild']/color/@ref") == "faction_guild");
    CHECK(value("libraries/colors.xml", "//mapping[@id='faction_guild']/@ref") == "guild_colour" && value("libraries/colors.xml", "//color[@id='guild_colour']/@g") == "100");
    // relations on both sides, with the same number
    CHECK(value("libraries/factions.xml", "//faction[@id='teladi']/relations/relation[@faction='guild']/@relation") == "0.2");
    CHECK(value("libraries/factions.xml", "//faction[@id='argon']/relations/relation[@faction='guild']/@relation") == value("libraries/factions.xml", "//faction[@id='guild']/relations/relation[@faction='argon']/@relation"));
    CHECK(row("libraries/factions.xml", "//faction[@id='teladi']/licences/licence[@factions='guild']"));
    CHECK(value("libraries/ships.xml", "//ship[@id='guild_miner']/category/@faction") == "guild" && value("libraries/ships.xml", "//ship[@id='argon_miner']/category/@faction") == "[argon, teladi]");
    CHECK(row("libraries/wares.xml", "//ware[@id='cells']/owner[@faction='guild']") && !row("libraries/wares.xml", "//ware[@id='ice']/owner"));
    CHECK(row("libraries/modules.xml", "//module[@id='prod_a']/category/extension[@faction='guild']"));
    CHECK(value("libraries/god.xml", "//station[@id='guild_shipyard_1']/location/@macro") == "Cluster_02_Sector001_macro" && value("libraries/god.xml", "//station[@id='guild_defence_1']/station/select/@faction") == "guild");
    CHECK(row("libraries/god.xml", "//station[@id='guild_shipyard_1']/position") && value("libraries/god.xml", "//station[@id='guild_shipyard_1']/location/@matchextension") == "false");
    CHECK(value("libraries/god.xml", "//product[@id='guild_arg_ice']/quotas/quota/@galaxy") == "2" && value("libraries/god.xml", "//product[@id='guild_arg_ice']/module/select/@faction") == "argon");
    CHECK(value("libraries/jobs.xml", "//job[@id='guild_guard']/quota/@galaxy") == "3" && value("libraries/jobs.xml", "//job[@id='guild_guard']/quota/@maxgalaxy") == "0");
    CHECK(value("libraries/jobs.xml", "//job[@id='guild_guard']/location/@faction") == "guild" && value("libraries/jobs.xml", "//job[@id='guild_guard']/subordinates/subordinate/@job") == "guild_wing");
    CHECK(value("libraries/jobs.xml", "//job[@id='guild_wing']/ship/owner/@exact") == "guild" && !row("libraries/jobs.xml", "//job[@id='guild_story' or @id='guild_there']"));
    const std::string manager = "//cue[@name='guild_FactionLogic_Manager']";
    CHECK(value("md/factionlogic.xml", (manager + "/param[@name='Faction']/@value").c_str()) == "faction.guild" && !row("md/factionlogic.xml", (manager + "/param[@name='ExcludedSectorMacros']").c_str()));
    CHECK(value("md/factionlogic.xml", (manager + "/param[@name='PreferredHQSpaceMacro']/@value").c_str()) == "macro.cluster_02_sector001_macro");
    // another list of the mod that names it besides others keeps those; then nothing is left
    {
        auto files = s.edit(*x4::find_entity_kind("job"), "argon_guard", {{"location_faction", val("argon guild teladi")}}, 44);
        w.save(files);
    }
    w.save(w.store().remove(*kind, "guild"));
    auto left = w.store();
    auto after = [&](const char* file, const char* path) { return left.document(file)->select_node(path).node(); };
    CHECK(!after("libraries/jobs.xml", "//job[contains(@id, 'guild')]") && !after("libraries/god.xml", "//*[@owner='guild']") && !after("md/factionlogic.xml", "//cue[contains(@name, 'guild')]"));
    for (auto& [path, f] : w.game->files())
        if (path.starts_with("libraries/") && path.ends_with(".xml") && !f.patches.empty()) CHECK(!left.document(path)->select_node("//@*[contains(., 'guild')]"));
}

TEST(entity_reads_a_ware_as_a_form) {
    World w;
    auto s = w.store();
    auto list = s.list(kind("ware"), 49);
    CHECK_EQ(list.size(), std::size_t(2));  // the ship is another kind
    CHECK_EQ(list[0].name, std::string("Energiezellen"));
    auto d = s.read(kind("ware"), "cells", 49);
    CHECK(d.has_value());
    CHECK_EQ(d->values["price_average"].text, std::string("16"));
    auto& recipe = d->values["production"].rows.at(0);
    CHECK_EQ(recipe["ingredients"].rows.at(0)["ware"].display, std::string("Eis"));
    CHECK_EQ(d->values["owners"].rows.at(0)["faction"].display, std::string("Argonen"));
}

TEST(entity_edit_becomes_one_small_patch_and_a_readable_change) {
    World w;
    CHECK_EQ(w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("20")}}, 49)), std::size_t(1));
    auto s = w.store();
    auto changes = s.project_changes(49);
    CHECK_EQ(changes.size(), std::size_t(1));
    CHECK_EQ(changes[0].name, std::string("Energiezellen"));
    CHECK_EQ(changes[0].label, std::string("Average price"));
    CHECK_EQ(changes[0].before + " -> " + changes[0].after, std::string("16 -> 20"));
    CHECK(s.list(kind("ware"), 49)[0].modified);
    CHECK(!s.list(kind("ware"), 49)[1].modified);
}

TEST(entity_research_of_ones_own) {
    World w;
    w.save(w.store().duplicate(kind("research"), "seta", "seta_two", "More SETA", 44));
    x4::EntityValue needs;
    needs.present = true;
    needs.rows.push_back({{"ware", val("seta")}});
    w.save(w.store().edit(kind("research"), "seta_two", {{"needs", needs}, {"time", val("90")}, {"tags", val("research hidden")}}, 44));
    auto r = w.store().read(kind("research"), "seta_two", 44);
    CHECK_EQ(r->summary.name, std::string("More SETA"));
    CHECK_EQ(r->values["needs"].rows.size(), std::size_t(1));
    CHECK_EQ(r->values["cost"].rows.at(0).at("ware").text, std::string("cells"));  // taken over
    for (auto& one : w.store().list(kind("research"), 44))
        if (one.id == "seta_two") CHECK_EQ(one.group, std::string("Not in the menu"));
    CHECK_EQ(w.store().read(kind("research"), "seta", 44)->values["time"].text, std::string("60"));
    for (auto& ware : w.store().list(kind("ware"), 44)) CHECK(ware.id != "seta_two");  // no ware to trade
}

TEST(entity_ship_edits_its_macro_file) {
    World w;
    auto files = w.store().edit(kind("ship"), "ship_a", {{"hull", val("5000")}}, 44);
    CHECK_EQ(files.size(), std::size_t(1));
    CHECK(files.contains("assets/ship_a_macro.xml"));
    CHECK_EQ(w.save(files), std::size_t(1));
    auto s = w.store();
    CHECK_EQ(s.read(kind("ship"), "ship_a", 44)->values["hull"].text, std::string("5000"));
    CHECK_EQ(s.read(kind("ship"), "ship_a", 44)->game_values["hull"].text, std::string("3100"));
    auto c = s.project_changes(44);
    CHECK_EQ(c.size(), std::size_t(1));
    CHECK_EQ(c[0].kind + " " + c[0].name + " " + c[0].field, std::string("ship Nova hull"));
}

TEST(entity_ship_chooses_another_bridge) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const char* text) {
        const auto src = "src/b" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/wares.xml", "<wares><ware id='ship_a' name='{20101,1}' transport='ship'><component ref='ship_a_macro'/></ware>"
                               "<ware id='ship_l' name='{20101,1}' transport='ship'><component ref='ship_l_macro'/></ware></wares>");
    add("libraries/races.xml", "<races><race id='argon' name='{20203,1}'/></races>");
    add("index/macros.xml", "<index><entry name='ship_a_macro' value='assets\\ship_a_macro'/><entry name='ship_l_macro' value='assets\\ship_l_macro'/>"
                            "<entry name='bridge_arg_l_01_macro' value='assets\\bridge_arg_l_01_macro'/><entry name='bridge_new_xl_02_macro' value='assets\\bridge_new_xl_02_macro'/>"
                            "<entry name='storage_macro' value='assets\\storage_macro'/></index>");
    add("index/components.xml", "<index><entry name='bridge_arg_l_01' value='assets\\bridge_arg_l_01'/><entry name='bridge_new_xl_02' value='assets\\bridge_new_xl_02'/></index>");
    add("assets/ship_l_macro.xml", "<macros><macro name='ship_l_macro' class='ship_l'><properties><hull max='1'/></properties><connections>"
                                   "<connection ref='con_storage'><macro ref='storage_macro' connection='ship'/></connection>"
                                   "<connection ref='con_cockpit'><macro ref='bridge_arg_l_01_macro' connection='con_cockpit'/></connection></connections></macro></macros>");
    add("assets/bridge_arg_l_01_macro.xml", "<macros><macro name='bridge_arg_l_01_macro' class='cockpit'><component ref='bridge_arg_l_01'/></macro></macros>");
    add("assets/bridge_new_xl_02_macro.xml", "<macros><macro name='bridge_new_xl_02_macro' class='cockpit'><component ref='bridge_new_xl_02'/></macro></macros>");
    add("assets/storage_macro.xml", "<macros><macro name='storage_macro' class='storage'/></macros>");
    add("assets/bridge_arg_l_01.xml", "<components><component name='bridge_arg_l_01' class='cockpit'><connections><connection name='con_cockpit' tags='component'/></connections></component></components>");
    add("assets/bridge_new_xl_02.xml", "<components><component name='bridge_new_xl_02' class='cockpit'><connections><connection name='con_cockpit_01' tags='component'/></connections></component></components>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();

    // told apart by their ids: the game calls them all "Bridge"
    std::map<std::string, std::string> names;
    for (auto& b : w.store().list(kind("bridge"), 44)) names[b.id] = b.name;
    CHECK_EQ(names.size(), std::size_t(2));
    CHECK_EQ(names["bridge_arg_l_01_macro"], std::string("Argon L"));
    CHECK_EQ(names["bridge_new_xl_02_macro"], std::string("NEW XL 2"));

    CHECK_EQ(w.store().read(kind("ship"), "ship_l", 44)->values["bridge"].text, std::string("bridge_arg_l_01_macro"));
    CHECK(w.store().read(kind("ship"), "ship_a", 44)->values["bridge"].text.empty());
    // the bridge's own connection goes with it
    CHECK_EQ(w.save(w.store().edit(kind("ship"), "ship_l", {{"bridge", val("bridge_new_xl_02_macro")}}, 44)), std::size_t(2));
    CHECK_EQ(w.store().read(kind("ship"), "ship_l", 44)->values["bridge"].text, std::string("bridge_new_xl_02_macro"));
    const auto doc = w.store().document("assets/ship_l_macro.xml");
    CHECK_EQ(std::string(doc->select_node("//connection[@ref='con_cockpit']/macro/@connection").attribute().value()), std::string("con_cockpit_01"));
    CHECK_EQ(std::string(doc->select_node("//connection[@ref='con_storage']/macro/@connection").attribute().value()), std::string("ship"));
    // and back: nothing is left of it
    CHECK_EQ(w.save(w.store().edit(kind("ship"), "ship_l", {{"bridge", val("bridge_arg_l_01_macro")}}, 44)), std::size_t(0));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_l", {{"bridge", val("storage_macro")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"bridge", val("bridge_arg_l_01_macro")}}, 44));
}

// The macros of the hangars are shared: a ship's number is its own, and going back to the game's leaves nothing
TEST(entity_ship_changes_its_hangar) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const std::string& text) {
        const auto src = "src/h" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    auto ship = [](const std::string& id) {
        return "<macros><macro name='" + id + "_macro' class='ship_xl'><properties><hull max='1'/></properties><connections>"
               "<connection ref='con_pad'><macro ref='pad_s_macro' connection='object'/></connection>"
               "<connection ref='con_shipstorage01'><macro ref='shipstorage_gen_s_six_macro' connection='object'/></connection></connections></macro></macros>";
    };
    auto bay = [](const std::string& name, const std::string& dock) {
        return "<macros><macro name='" + name + "' class='dockingbay'><component ref='generic_dockingbay'/><properties><dock " + dock +
               "/><docksize tags='dock_s'/></properties></macro></macros>";
    };
    add("libraries/wares.xml", "<wares><ware id='ship_a' name='{20101,1}' transport='ship'><component ref='ship_a_macro'/></ware>"
                               "<ware id='ship_l' name='{20101,1}' transport='ship'><component ref='ship_l_macro'/></ware>"
                               "<ware id='ship_m' name='{20101,1}' transport='ship'><component ref='ship_m_macro'/></ware></wares>");
    add("index/macros.xml", "<index><entry name='ship_a_macro' value='assets\\ship_a_macro'/><entry name='ship_l_macro' value='assets\\macros\\ship_l_macro'/>"
                            "<entry name='ship_m_macro' value='assets\\macros\\ship_m_macro'/><entry name='pad_s_macro' value='assets\\macros\\pad_s_macro'/>"
                            "<entry name='shipstorage_gen_s_six_macro' value='assets\\macros\\shipstorage_gen_s_six_macro'/></index>");
    add("assets/macros/ship_l_macro.xml", ship("ship_l"));
    add("assets/macros/ship_m_macro.xml", ship("ship_m"));
    add("assets/macros/pad_s_macro.xml", bay("pad_s_macro", "external='1' capacity='1'"));
    add("assets/macros/shipstorage_gen_s_six_macro.xml", bay("shipstorage_gen_s_six_macro", "capacity='6' storage='1'"));
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    auto room = [&](const char* id) { return w.store().read(kind("ship"), id, 44)->values["hangar_s"].text; };

    CHECK_EQ(room("ship_l"), std::string("6"));  // not the pad's 1
    CHECK(w.store().read(kind("ship"), "ship_l", 44)->values["hangar_m"].text.empty());
    CHECK(room("ship_a").empty());
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"hangar_s", val("4")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("-1")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("")}}, 44));

    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("20")}}, 44));
    CHECK_EQ(room("ship_l"), std::string("20"));
    CHECK_EQ(room("ship_m"), std::string("6"));
    CHECK_EQ(w.store().read(kind("ship"), "ship_l", 44)->game_values["hangar_s"].text, std::string("6"));
    CHECK(w.store().read(kind("ship"), "ship_l", 44)->summary.modified);
    auto changes = w.store().project_changes(44);
    CHECK_EQ(changes.size(), std::size_t(1));
    CHECK_EQ(changes[0].field + " " + changes[0].before + " -> " + changes[0].after, std::string("hangar_s 6 -> 20"));
    const auto own = w.root / "mod/assets/macros/shipstorage_ship_l_s_macro.xml";
    CHECK(std::filesystem::exists(own));
    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("24")}}, 44));  // the same one again
    CHECK_EQ(room("ship_l"), std::string("24"));

    // a copy starts with that number and goes its own way
    w.save(w.store().duplicate(kind("ship"), "ship_l", "ship_two", "Two", 44));
    CHECK_EQ(room("ship_two"), std::string("24"));
    w.save(w.store().edit(kind("ship"), "ship_two", {{"hangar_s", val("9")}}, 44));
    CHECK_EQ(room("ship_two") + " " + room("ship_l"), std::string("9 24"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(2));
    w.save(w.store().remove(kind("ship"), "ship_two"));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/macros/shipstorage_ship_two_s_macro.xml"));
    CHECK_EQ(room("ship_l"), std::string("24"));

    // ... also when the original goes back meanwhile
    w.save(w.store().duplicate(kind("ship"), "ship_l", "ship_two", "Two", 44));
    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("6")}}, 44));
    CHECK_EQ(room("ship_two") + " " + room("ship_l"), std::string("24 6"));
    w.save(w.store().remove(kind("ship"), "ship_two"));
    CHECK(w.store().project_changes(44).empty() && !std::filesystem::exists(own) && !std::filesystem::exists(w.root / "mod/index/macros.xml"));
    CHECK(!std::filesystem::exists(own));
    CHECK(w.store().project_changes(44).empty());

    // the ship's patch taken out by hand leaves the hangar behind: it is no reason to refuse the next change
    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("20")}}, 44));
    std::filesystem::remove(w.root / "mod/assets/macros/ship_l_macro.xml");
    w.reload();
    CHECK_EQ(room("ship_l"), std::string("6"));
    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("30")}}, 44));
    CHECK_EQ(room("ship_l"), std::string("30"));
    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("0")}}, 44));  // no limit
    CHECK_EQ(room("ship_l"), std::string("0"));
    std::filesystem::remove(own);  // and the index entry without its file likewise
    std::filesystem::remove(w.root / "mod/assets/macros/ship_l_macro.xml");
    w.reload();
    w.save(w.store().edit(kind("ship"), "ship_l", {{"hangar_s", val("12")}}, 44));
    CHECK_EQ(room("ship_l"), std::string("12"));
}

// Terraforming, diplomacy and the rules of the game: rows four levels deep, a file that is one page, scripts a copy joins
TEST(entity_world_rules) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const std::string& text) {
        const auto src = "src/r" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/terraforming.xml", "<terraforming><stats><stat id='oxygen' name='{20101,1}' default='1'><range end='3' state='0' r='1' g='2' b='3'/><range end='9' state='1' r='4' g='5' b='6'/></stat></stats>"
                                      "<projectgroups><projectgroup id='water' name='{20101,1}'/></projectgroups><projects>"
                                      "<project id='rain' group='water' name='{20101,1}' version='1'><effects><effect stat='oxygen' change='1'/></effects><resources price='100'><ware ware='ore' amount='2'/></resources></project>"
                                      "<project id='rain_more' group='water' name='{20101,1}'/></projects></terraforming>");
    add("libraries/diplomacy.xml", "<diplomacy><events><event id='a' name='{20101,1}'><options><option id='a_1' name='{20101,1}'><success weight='80'/></option></options></event>"
                                   "<event id='b' name='{20101,1}'><options><option id='b_1' name='{20101,1}'><success weight='20'/></option></options></event><event id='c' name='{20101,1}'><options><option id='a_1' name='{20101,1}'><success weight='20'/></option></options></event></events>"
                                   "<gifts><defaults negative='-5' positive='10'/></gifts></diplomacy>");
    add("libraries/parameters.xml", "<parameters><missions limit='10' limitenabled='false'/><god><factor production='1.0'/></god></parameters>");
    add("md/worlds.xml", "<mdscript name='Worlds'><cues><cue name='A'><actions><add_terraforming_project cluster='$C' id=\"'rain'\"><predecessors><predecessor id=\"'rain_more'\"/></predecessors></add_terraforming_project>"
                         "<add_terraforming_project cluster='$C' id=\"'rain_more'\"/><append_to_list name='$L' exact=\"'rain'\"/></actions></cue></cues></mdscript>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    auto now = [&](const char* k, const char* id, const char* field) { return w.store().read(kind(k), id, 44)->values[field].text; };

    // an answer of the second event; what stands in the first stays
    w.save(w.store().edit(kind("diplomacyoption"), "b_1", {{"weight", val("35")}}, 44));
    CHECK_EQ(now("diplomacyoption", "a_1", "weight") + " " + now("diplomacyoption", "b_1", "weight"), std::string("80 35"));

    CHECK_EQ(w.store().list(kind("diplomacyoption"), 44)[1].group, std::string("b"));  // (headed by its event)
    // the third event calls its answer as the first does, as three of the game's do: both have a page, and each its own values
    CHECK_EQ(w.store().list(kind("diplomacyoption"), 44)[2].id, std::string("c/a_1"));
    w.save(w.store().edit(kind("diplomacyoption"), "c/a_1", {{"weight", val("55")}}, 44));
    CHECK_EQ(now("diplomacyoption", "a_1", "weight") + " " + now("diplomacyoption", "c/a_1", "weight"), std::string("80 55"));
    CHECK_THROWS(w.store().edit(kind("diplomacyoption"), "a_1", {{"bonus", val("often")}}, 44));
    // all answers of an event at once; what changed is told as the answer's
    auto answers = w.store().read(kind("diplomacyevent"), "c", 44)->values["answers"];
    CHECK_EQ(answers.rows.size(), std::size_t(1));
    answers.rows[0]["weight"] = val("40"), answers.rows[0]["bonus"] = val("guaranteed");
    w.save(w.store().edit(kind("diplomacyevent"), "c", {{"answers", answers}}, 44));
    CHECK_EQ(now("diplomacyoption", "a_1", "weight") + " " + now("diplomacyoption", "c/a_1", "weight") + " " + now("diplomacyoption", "c/a_1", "bonus"), std::string("80 40 guaranteed"));
    CHECK(!w.store().list(kind("diplomacyevent"), 44)[2].modified);
    w.save(w.store().edit(kind("diplomacyoption"), "c/a_1", {{"weight", val("20")}, {"bonus", val("")}}, 44));

    // two pages of settings: listed, told, back again, never taken out
    CHECK_EQ(w.store().list(kind("gamerules"), 44).size(), std::size_t(1));
    w.save(w.store().edit(kind("gamerules"), "parameters", {{"mission_limit", val("3")}, {"mission_limit_on", val("true")}, {"production", val("1.5")}}, 44));
    CHECK_EQ(now("gamerules", "parameters", "mission_limit") + now("gamerules", "parameters", "mission_limit_on") + now("gamerules", "parameters", "production"), std::string("3true1.5"));
    CHECK_THROWS(w.store().edit(kind("gamerules"), "parameters", {{"mission_limit", val("3.5")}}, 44));
    CHECK_THROWS(w.store().remove(kind("gamerules"), "parameters"));
    CHECK_THROWS(w.store().duplicate(kind("gamerules"), "parameters", "second", "Second", 44));
    w.save(w.store().edit(kind("diplomacyrules"), "diplomacy", {{"gift_negative", val("-20")}}, 44));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(5));
    // (back as the page does it: each field gets the game's value)
    auto back = [&](const char* k, const char* id) {
        std::vector<x4::EntityChange> changes;
        for (auto& [key, v] : w.store().read(kind(k), id, 44)->game_values)
            if (!x4::find_field(kind(k), key)->readonly) changes.push_back({key, v});
        w.save(w.store().edit(kind(k), id, changes, 44));
    };
    back("gamerules", "parameters");
    CHECK_EQ(now("gamerules", "parameters", "mission_limit") + now("diplomacyrules", "diplomacy", "gift_negative"), std::string("10-20"));
    back("diplomacyrules", "diplomacy");
    CHECK(!w.store().list(kind("diplomacyrules"), 44)[0].modified);  // the changed answer is not its business
    back("diplomacyoption", "b_1");
    CHECK(w.store().project_changes(44).empty());

    // a copied project is offered where the original is, and only that one; and goes without a trace
    w.save(w.store().duplicate(kind("terraforming"), "rain", "rain_own", "Own rain", 44));
    auto script = [&] {
        std::string out;
        for (auto& n : w.store().document("md/worlds.xml")->select_nodes("//actions/*")) out += std::string(n.node().name()).substr(0, 3) + n.node().attribute(n.node().attribute("id") ? "id" : "exact").value();
        return out;
    };
    CHECK_EQ(script(), std::string("add'rain'add'rain_own'add'rain_more'app'rain'app'rain_own'"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(1));  // (the script goes with it)
    w.save(w.store().remove(kind("terraforming"), "rain_own"));
    CHECK_EQ(script(), std::string("add'rain'add'rain_more'app'rain'"));
    CHECK(w.store().project_changes(44).empty());
}

// A point added to a curve comes to stand between its neighbours: the game reads them in order
TEST(entity_curve_points_in_order) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const std::string& text) {
        const auto src = "src/v" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/wares.xml", "<wares><ware id='ship_l' name='{20101,1}' transport='ship'><component ref='ship_l_macro'/></ware></wares>");
    add("index/macros.xml", "<index><entry name='ship_l_macro' value='assets\\macros\\ship_l_macro'/></index>");
    add("assets/macros/ship_l_macro.xml", "<macros><macro name='ship_l_macro' class='ship_m'><properties><hull max='1'/><steeringcurve><point position='1.01' value='1'/>"
                                          "<point position='2.7' value='0.2'/></steeringcurve></properties></macro></macros>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    x4::EntityValue curve;
    for (auto [at, v] : {std::pair("1.01", "1"), std::pair("2.7", "0.2"), std::pair("1.6", "0.8")}) curve.rows.push_back({{"position", val(at)}, {"value", val(v)}});
    w.save(w.store().edit(kind("ship"), "ship_l", {{"steering", curve}}, 44));
    std::string got;
    for (auto& r : w.store().read(kind("ship"), "ship_l", 44)->values["steering"].rows) got += r.at("position").text + "=" + r.at("value").text + " ";
    CHECK_EQ(got, std::string("1.01=1 1.6=0.8 2.7=0.2 "));
}

// Variants share the cargo hold, too, and it has two fields: it goes back to the game's only when both are the game's again
TEST(entity_ship_changes_its_cargo_hold) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const std::string& text) {
        const auto src = "src/c" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    auto ship = [](const std::string& id, const std::string& hold) {
        return "<macros><macro name='" + id + "_macro' class='ship_m'><properties><hull max='1'/></properties><connections>" + hold + "</connections></macro></macros>";
    };
    const std::string hold = "<connection ref='con_storage01'><macro ref='storage_both_macro' connection='ShipConnection'/></connection>";
    add("libraries/wares.xml", "<wares><ware id='ship_l' name='{20101,1}' transport='ship'><component ref='ship_l_macro'/></ware>"
                               "<ware id='ship_m' name='{20101,1}' transport='ship'><component ref='ship_m_macro'/></ware>"
                               "<ware id='ship_o' name='{20101,1}' transport='ship'><component ref='ship_o_macro'/></ware>"
                               "<ware id='ship_n' name='{20101,1}' transport='ship'><component ref='ship_n_macro'/></ware></wares>");
    add("assets/macros/ship_o_macro.xml", ship("ship_o", "<connection ref='con_storage01'><macro ref='storage_one_macro' connection='ShipConnection'/></connection>"));
    add("assets/macros/storage_one_macro.xml", "<macros><macro name='storage_one_macro' class='storage'><component ref='generic_storage'/><properties>"
                                               "<cargo max='60' tags='liquid'/><hull integrated='1'/></properties></macro></macros>");
    add("index/macros.xml", "<index><entry name='ship_l_macro' value='assets\\macros\\ship_l_macro'/><entry name='ship_m_macro' value='assets\\macros\\ship_m_macro'/>"
                            "<entry name='ship_o_macro' value='assets\\macros\\ship_o_macro'/><entry name='storage_one_macro' value='assets\\macros\\storage_one_macro'/>"
                            "<entry name='ship_n_macro' value='assets\\macros\\ship_n_macro'/><entry name='storage_both_macro' value='assets\\macros\\storage_both_macro'/></index>");
    add("assets/macros/ship_l_macro.xml", ship("ship_l", hold));
    add("assets/macros/ship_m_macro.xml", ship("ship_m", hold));
    add("assets/macros/ship_n_macro.xml", ship("ship_n", ""));
    add("assets/macros/storage_both_macro.xml", "<macros><macro name='storage_both_macro' class='storage'><component ref='generic_storage'/><properties>"
                                                "<cargo max='800' tags='container'/><hull integrated='1'/></properties></macro></macros>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    auto now = [&](const char* id) {
        auto v = w.store().read(kind("ship"), id, 44)->values;
        return v["cargo"].text + " " + v["cargo_tags"].text;
    };
    const auto own = w.root / "mod/assets/macros/shipstorage_ship_l_hold_macro.xml";

    CHECK_EQ(now("ship_l"), std::string("800 container"));
    CHECK_EQ(now("ship_n"), std::string(" "));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_n", {{"cargo", val("4")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_l", {{"cargo", val("-1")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_l", {{"cargo", val("")}}, 44));

    w.save(w.store().edit(kind("ship"), "ship_l", {{"cargo", val("5000")}, {"cargo_tags", val("container solid")}}, 44));
    CHECK_EQ(now("ship_l"), std::string("5000 container solid"));
    CHECK_EQ(now("ship_m"), std::string("800 container"));
    CHECK(std::filesystem::exists(own));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(2));

    // a copy takes the hold along as one of its own
    w.save(w.store().duplicate(kind("ship"), "ship_l", "ship_two", "Two", 44));
    w.save(w.store().edit(kind("ship"), "ship_two", {{"cargo", val("7")}}, 44));
    CHECK_EQ(now("ship_two") + ", " + now("ship_l"), std::string("7 container solid, 5000 container solid"));
    w.save(w.store().remove(kind("ship"), "ship_two"));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/macros/shipstorage_ship_two_hold_macro.xml"));

    w.save(w.store().edit(kind("ship"), "ship_l", {{"cargo", val("800")}}, 44));  // the kinds of wares stay changed
    CHECK_EQ(now("ship_l"), std::string("800 container solid"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(1));
    w.save(w.store().edit(kind("ship"), "ship_l", {{"cargo_tags", val("container")}}, 44));
    CHECK_EQ(now("ship_l"), std::string("800 container"));
    CHECK(w.store().project_changes(44).empty() && !std::filesystem::exists(own) && !std::filesystem::exists(w.root / "mod/index/macros.xml"));

    // no other ship has this one's: it is changed where it is, which reaches the ships of a savegame, too
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_o", {{"cargo", val("70.5")}}, 44));
    w.save(w.store().edit(kind("ship"), "ship_o", {{"cargo", val("70")}, {"cargo_tags", val("solid")}, {"hull", val("5")}}, 44));
    CHECK_EQ(now("ship_o"), std::string("70 solid"));
    CHECK(std::filesystem::exists(w.root / "mod/assets/macros/storage_one_macro.xml") && !std::filesystem::exists(w.root / "mod/index/macros.xml"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(3));  // each told once
    CHECK(w.store().read(kind("ship"), "ship_o", 44)->summary.modified);
    w.save(w.store().duplicate(kind("ship"), "ship_o", "ship_two", "Two", 44));  // the copy keeps it when the original goes back
    w.save(w.store().edit(kind("ship"), "ship_o", {{"cargo", val("60")}, {"cargo_tags", val("liquid")}, {"hull", val("1")}}, 44));
    CHECK_EQ(now("ship_two") + ", " + now("ship_o"), std::string("70 solid, 60 liquid"));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/macros/storage_one_macro.xml"));
    w.save(w.store().remove(kind("ship"), "ship_two"));
    CHECK(w.store().project_changes(44).empty() && !std::filesystem::exists(w.root / "mod/index/macros.xml"));

    // both at once
    w.save(w.store().edit(kind("ship"), "ship_l", {{"cargo", val("9")}, {"cargo_tags", val("solid")}}, 44));
    w.save(w.store().edit(kind("ship"), "ship_l", {{"cargo", val("800")}, {"cargo_tags", val("container")}}, 44));
    CHECK(w.store().project_changes(44).empty() && !std::filesystem::exists(own));
}

// A pad is a place in the shared component and a dock area in the ship's own macro; a ship without a hangar gets one
TEST(entity_ship_gets_landing_pads) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const std::string& text) {
        const auto src = "src/p" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    auto ship = [](const std::string& id, const char* more = "") {
        return "<macros><macro name='" + id + "_macro' class='ship_s'><component ref='hull'/><properties><hull max='1'/></properties><connections>" + more + "</connections></macro></macros>";
    };
    add("libraries/wares.xml", "<wares><ware id='ship_a' name='{20101,1}' transport='ship'><component ref='ship_a_macro'/></ware>"
                               "<ware id='ship_b' name='{20101,1}' transport='ship'><component ref='ship_b_macro'/></ware></wares>");
    add("index/macros.xml", "<index><entry name='ship_a_macro' value='assets\\units\\macros\\ship_a_macro'/><entry name='ship_b_macro' value='assets\\units\\macros\\ship_b_macro'/>"
                            "<entry name='area_macro' value='assets\\macros\\area_macro'/><entry name='bay_macro' value='assets\\macros\\bay_macro'/><entry name='hall_macro' value='assets\\macros\\hall_macro'/></index>");
    add("index/components.xml", "<index><entry name='hull' value='assets\\units\\hull'/><entry name='area' value='assets\\area'/><entry name='hall' value='assets\\hall'/><entry name='bay' value='assets\\bay'/></index>");
    add("assets/bay.xml", "<components><component name='bay' class='dockingbay'><connections><connection name='x' tags='component'/><connection name='in' tags='todock '><offset><position x='0' y='30' z='0'/></offset></connection>"
                          "<connection name='out' tags='launchpos '><offset><position x='0' y='20' z='0'/></offset></connection>"
                          "<connection name='stand' tags='dockpos '><offset><position x='0' y='1' z='0'/></offset></connection></connections></component></components>");
    add("assets/units/macros/ship_a_macro.xml", ship("ship_a"));
    add("assets/units/macros/ship_b_macro.xml", ship("ship_b", "<connection ref='con_dock'><macro ref='area_macro' connection='root'/></connection>"));
    add("assets/units/hull.xml", "<components><component name='hull' class='ship_s'><connections><connection name='con_dock' tags='dockarea'><offset><position x='1' y='2' z='3'/></offset></connection></connections></component></components>");
    add("assets/area.xml", "<components><component name='area' class='dockarea'><connections><connection name='root' tags='part component'/>"
                           "<connection name='b1' tags='dockingbay'><offset><position x='0' y='0' z='5'/></offset></connection></connections></component></components>");
    add("assets/hall.xml", "<components><component name='hall' class='dockarea'><connections><connection name='root' tags='part component'/>"
                           "<connection name='b1' tags='dockingbay'/><connection name='b2' tags='dockingbay' group='far'><offset><position x='0' y='0' z='-45'/></offset></connection></connections></component></components>");
    add("assets/macros/hall_macro.xml", "<macros><macro name='hall_macro' class='dockarea'><component ref='hall'/><connections><connection ref='b1'><macro ref='bay_macro' connection='x'/></connection>"
                                        "<connection ref='b2'><macro ref='bay_macro' connection='x'/></connection></connections></macro></macros>");
    add("assets/macros/area_macro.xml", "<macros><macro name='area_macro' class='dockarea'><component ref='area'/><connections><connection ref='b1'><macro ref='bay_macro' connection='x'/></connection></connections></macro></macros>");
    add("assets/macros/bay_macro.xml", "<macros><macro name='bay_macro' class='dockingbay'><component ref='bay'/><properties><dock capacity='1'/><docksize tags='dock_s'/></properties></macro></macros>");
    const std::string orders = "if this.ship.isclass.[class.ship_s, class.ship_xs] then [class.station, class.ship_m, class.ship_l] else [class.station, class.ship_l]";
    add("aiscripts/order.dock.xml", "<aiscript name='order.dock'><order id='DockAt'><params><param name='destination'><input_param name='class' value='" + orders + "'/></param></params></order></aiscript>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    auto pads = [&](const char* id) { return w.store().read(kind("ship"), id, 44)->values["pads"]; };
    auto dock_at = [&] { return std::string(w.store().document("aiscripts/order.dock.xml")->select_node("//input_param/@value").attribute().value()); };
    auto with = [&](const char* id, const char* name, const char* macro) {
        auto v = pads(id);
        v.rows.push_back({{"name", val(name)}, {"macro", val(macro)}, {"x", val("0")}, {"y", val("9")}, {"z", val("0")}, {"turn", val("0 0 0")}});
        return v;
    };

    const auto list = x4::load_pads(*w.game, x4::AssetIndex::load(*w.game));
    CHECK_EQ(list.size(), std::size_t(1));
    CHECK_EQ(list[0].macro + " " + list[0].bays.at(0).size + " " + list[0].ship, std::string("area_macro dock_s ship_b_macro"));
    CHECK_EQ(list[0].bays[0].at[2], 5.0f);
    // a ship shown on it stands on its landing place, not in the middle of the pad
    x4::ModelOptions landed;
    landed.connected = true, landed.meshes = false;
    landed.equip[std::string(x4::kLandedShip)] = "ship_a_macro";
    const auto shown = x4::load_model(*w.game, x4::AssetIndex::load(*w.game), "area_macro", landed);
    const auto on_it = std::ranges::find(shown.attachments, x4::kLandedShip, &x4::ModelAttachment::slot);
    CHECK(on_it != shown.attachments.end() && on_it->world.pos == (std::array<float, 3>{0, 1, 5}));
    const auto both = x4::load_model(*w.game, x4::AssetIndex::load(*w.game), "hall_macro", landed);  // and on each it fits
    std::vector<float> at;
    for (auto& a : both.attachments)
        if (a.slot == x4::kLandedShip) at.push_back(a.world.pos[2]);
    CHECK(at == (std::vector<float>{0, -45}));

    CHECK(pads("ship_a").rows.empty());  // the place is in the hull, nothing hangs there
    CHECK_EQ(pads("ship_b").rows.at(0)["y"].text, std::string("2"));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"pads", with("ship_a", "con_other", "area_macro")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"pads", with("ship_a", "con_x4kitpad_a_01", "bay_macro")}}, 44));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"pads", with("ship_a", "con_x4kitpad_a_01", "no_macro")}}, 44));

    w.save(w.store().edit(kind("ship"), "ship_a", {{"pads", with("ship_a", "con_x4kitpad_a_01", "area_macro")}, {"hangar_s", val("10")}}, 44));
    CHECK_EQ(pads("ship_a").rows.size(), std::size_t(1));
    CHECK_EQ(pads("ship_a").rows[0]["macro"].text + pads("ship_a").rows[0]["y"].text, std::string("area_macro9"));
    CHECK_EQ(pads("ship_b").rows.size(), std::size_t(1));  // (one hull, its own pads)
    CHECK_EQ(w.store().read(kind("ship"), "ship_a", 44)->values["hangar_s"].text, std::string("10"));
    CHECK(w.store().read(kind("ship"), "ship_b", 44)->values["hangar_s"].text.empty());
    CHECK_EQ(dock_at(), std::string("if this.ship.isclass.[class.ship_s, class.ship_xs] then [class.station, class.ship_s, class.ship_m, class.ship_l] else [class.station, class.ship_l]"));
    std::string told;
    for (auto& c : w.store().project_changes(44)) told += c.id + "." + c.field + " ";
    CHECK_EQ(told, std::string("ship_a.hangar_s ship_a.pads "));
    const auto hung = w.store().document("assets/units/macros/ship_a_macro.xml");
    CHECK_EQ(std::string(hung->select_node("//connection[@ref='con_x4kitpad_a_01']/macro/@connection").attribute().value()), std::string("root"));

    // a pad of the game's moves
    auto moved = pads("ship_b");
    moved.rows[0]["y"].text = "4";
    w.save(w.store().edit(kind("ship"), "ship_b", {{"pads", moved}}, 44));
    CHECK_EQ(pads("ship_b").rows.at(0)["y"].text, std::string("4"));

    // ... and goes: from this ship alone, its place stays; it comes back where its variants have it, and without a trace of itself
    const auto pad_there = pads("ship_b");
    const auto changes_then = w.store().project_changes(44).size();
    auto no_pad = pad_there;
    no_pad.rows.clear();
    w.save(w.store().edit(kind("ship"), "ship_b", {{"pads", no_pad}}, 44));  // (a list that names none, without a base, says nothing)
    CHECK_EQ(pads("ship_b").rows.size(), std::size_t(1));
    w.save(w.store().edit(kind("ship"), "ship_b", {{"pads", no_pad, pad_there}}, 44));
    CHECK(pads("ship_b").rows.empty() && pads("ship_a").rows.size() == 1);
    bool told_gone = false;
    for (auto& c : w.store().project_changes(44)) told_gone |= c.id == "ship_b" && c.after.starts_with("- ");
    CHECK(told_gone);
    w.save(w.store().edit(kind("ship"), "ship_b", {{"pads", w.store().read(kind("ship"), "ship_b", 44)->game_values["pads"], no_pad}}, 44));
    CHECK_EQ(pads("ship_b").rows.size(), std::size_t(1));
    CHECK_EQ(pads("ship_b").rows.at(0)["y"].text, std::string("4"));
    CHECK_EQ(w.store().project_changes(44).size(), changes_then);

    // another approach: a copy of the pad for this ship, or of its bay for all ships with it
    CHECK_EQ(list[0].bays[0].from[1] + list[0].bays[0].leave[1], 50.0f);
    auto pointed = [&](const char* id, const char* line, bool whole) {
        auto v = pads(id);
        v.rows.at(0)["line"] = val(line), v.rows[0]["whole"] = val(whole ? "1" : "");
        w.save(w.store().edit(kind("ship"), id, {{"pads", v}}, 44));
    };
    auto hangs = [&](const char* id) { return std::string(w.store().document(std::string("assets/units/macros/") + id + "_macro.xml")->select_node("//connection[macro]/macro/@ref").attribute().value()); };
    pointed("ship_a", "1 40 2", false);
    CHECK_EQ(hangs("ship_a"), std::string("area_x4kit_ship_a_macro"));
    CHECK_EQ(pads("ship_a").rows[0]["macro"].text + "|" + pads("ship_a").rows[0]["line"].text + "|" + pads("ship_a").rows[0]["leave"].text, std::string("area_macro|1 40 2|"));
    CHECK(pads("ship_b").rows[0]["line"].text.empty());
    CHECK_EQ(x4::load_pads(*w.game, x4::AssetIndex::load(*w.game)).size(), std::size_t(1));  // (the copy is none to choose)
    pointed("ship_a", "1 45 2", false);
    CHECK_EQ(hangs("ship_a") + pads("ship_a").rows[0]["line"].text, std::string("area_x4kit_ship_a_macro1 45 2"));
    pointed("ship_a", "1 45 2", true);
    CHECK_EQ(hangs("ship_a"), std::string("area_macro"));
    CHECK(!x4::AssetIndex::load(*w.game).macros.resolve("area_x4kit_ship_a_macro"));
    CHECK_EQ(pads("ship_b").rows[0]["line"].text + pads("ship_b").rows[0]["whole"].text, std::string("1 45 21"));
    CHECK_THROWS(pointed("ship_a", "1 2", false));
    CHECK_THROWS(pointed("ship_a", "1 2 99999", false));
    pointed("ship_b", "0 30 0", true);  // the pad's own again
    auto along = [&](const char* path) {
        auto v = pads("ship_b");
        v.rows.at(0)["path"] = val(path);
        w.save(w.store().edit(kind("ship"), "ship_b", {{"pads", v}}, 44));
        return pads("ship_b").rows[0]["path"].text + "|" + pads("ship_b").rows[0]["line"].text;
    };
    CHECK_EQ(along("0 60 -200, 0 40 -50,0 40 200"), std::string("0 60 -200, 0 40 -50, 0 40 200|"));
    CHECK_EQ(hangs("ship_b"), std::string("area_x4kit_ship_b_macro"));
    CHECK_EQ(along("0 60 -200, 0 40 200"), std::string("0 60 -200, 0 40 200|"));
    const auto way_at = x4::AssetIndex::load(*w.game).components.resolve("area_x4kit_ship_b")->path;
    const auto way = w.store().document(way_at);
    CHECK_EQ(std::string(way->select_node("//connection[@tags='dockingbay']/@group").attribute().value()), std::string(way->select_node("//waypoint[@tags='dockpath end']/@group").attribute().value()));
    CHECK_EQ(std::string(way->select_node("//waypoint[@tags='dockpath start']/links/link/@ref").attribute().value()), std::string("x4kit_path_02"));
    CHECK_THROWS(along("0 60 -200"));
    CHECK_EQ(along(""), std::string("|"));
    CHECK_EQ(hangs("ship_b"), std::string("area_macro"));
    CHECK(!w.game->find(way_at));
    CHECK(pads("ship_a").rows[0]["line"].text.empty());
    told.clear();
    for (auto& c : w.store().project_changes(44)) told += c.id + "." + c.field + " ";
    CHECK_EQ(told, std::string("ship_a.pads ship_b.pads ship_a.hangar_s "));

    // a pad with several places: each its own points, those that are alike share a copy of the bay
    w.save(w.store().edit_pad("area_macro", {"0 44 0", "", "0 60 -200, 0 40 200"}));
    CHECK_EQ(pads("ship_b").rows[0]["line"].text + pads("ship_b").rows[0]["whole"].text + pads("ship_b").rows[0]["path"].text, std::string("0 44 010 60 -200, 0 40 200"));
    const auto page = w.store().project_changes(44);
    CHECK(std::ranges::any_of(page, [](auto& c) { return c.kind == "padpoints" && c.id == "area_macro"; }) && std::ranges::none_of(page, [](auto& c) { return c.kind.empty(); }));
    w.save(w.store().edit_pad("area_macro", {}));
    CHECK(pads("ship_b").rows[0]["line"].text.empty() && w.store().pad_points("area_macro").empty());
    CHECK(w.store().has_pad("area_macro") && !w.store().has_pad("of_another_mod_macro"));
    auto hall = [&](const char* line, const char* leave, const char* path) {
        w.save(w.store().edit_pad("hall_macro", {line, leave, path}));
        const auto p = w.store().pad_points("hall_macro");
        return p.line + "|" + p.leave + "|" + p.path;
    };
    auto bays = [&] {
        const auto doc = w.store().document("assets/macros/hall_macro.xml");
        std::string out = doc->select_node("//component/@ref").attribute().value();
        for (auto& c : doc->select_nodes("//connection/macro")) out += std::string(" ") + c.node().attribute("ref").value();
        return out;
    };
    CHECK_EQ(hall("; 0 70 3", "", ""), std::string("; 0 70 3||"));
    CHECK_EQ(bays(), std::string("hall bay_macro bay_x4kit_hall_macro"));
    CHECK_EQ(hall("0 70 3; 0 70 3", "", ""), std::string("0 70 3; 0 70 3||"));
    CHECK_EQ(bays(), std::string("hall bay_x4kit_hall_macro bay_x4kit_hall_macro"));
    CHECK_EQ(hall("0 70 3; 0 30 0", "; 9 20 0", ""), std::string("0 70 3|; 9 20 0|"));  // (30 up is what it has)
    CHECK_EQ(bays(), std::string("hall bay_x4kit_hall_macro bay_x4kit_hall_place2_macro"));
    CHECK_EQ(hall("", "", "0 60 -200, 0 40 200"), std::string("||0 60 -200, 0 40 200"));
    CHECK_EQ(bays(), std::string("hall_x4kit_hall bay_macro bay_macro"));
    CHECK(!x4::AssetIndex::load(*w.game).macros.resolve("bay_x4kit_hall_place2_macro"));
    CHECK_THROWS(hall("1 2 3; 1 2 3; 1 2 3", "", ""));
    CHECK_EQ(hall("", "", "; 1 2 3, 4 5 6, 7 8 9"), std::string("||; 1 2 3, 4 5 6, 7 8 9"));  // a path for each group of places
    const auto far = w.store().document(x4::AssetIndex::load(*w.game).components.resolve("hall_x4kit_hall")->path);
    CHECK(far->select_node("//waypoint[@group='far' and @tags='dockpath end']") && !far->select_node("//connection[@group='x4kit_path']"));
    CHECK_THROWS(hall("", "", "1 2 3, 4 5 6; ; 1 2 3, 4 5 6"));
    CHECK_EQ(hall("5 5 5; 6 6 6", "", ""), std::string("5 5 5; 6 6 6||"));  // for all ships; one ship then goes its own way from the pad as it was
    auto lone = with("ship_a", "con_x4kitpad_hall", "hall_macro");
    lone.rows.back()["line"] = val("; 0 77 0");
    w.save(w.store().edit(kind("ship"), "ship_a", {{"pads", lone}}, 44));
    CHECK_EQ(pads("ship_a").rows.back()["line"].text + pads("ship_a").rows.back()["whole"].text, std::string("; 0 77 0"));
    CHECK_EQ(w.store().pad_points("hall_macro").line, std::string("5 5 5; 6 6 6"));
    const auto copy = w.store().document(x4::AssetIndex::load(*w.game).macros.resolve("hall_x4kit_ship_a_macro")->path);
    CHECK(copy->select_node("//connection[@ref='b1']/macro[@ref='bay_macro']") && copy->select_node("//connection[@ref='b2']/macro[@ref='bay_x4kit_ship_a_macro']"));
    lone.rows.pop_back();
    w.save(w.store().edit(kind("ship"), "ship_a", {{"pads", lone}}, 44));
    CHECK_EQ(hall("", "", ""), std::string("||"));
    CHECK_EQ(bays(), std::string("hall bay_macro bay_macro"));

    // a copy keeps them and goes its own way
    pointed("ship_a", "0 50 0", false);
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_two", "Two", 44));
    CHECK_EQ(pads("ship_two").rows.size(), std::size_t(1));
    auto none = pads("ship_a");
    none.rows.clear();
    w.save(w.store().edit(kind("ship"), "ship_a", {{"pads", none}, {"hangar_s", val("")}}, 44));
    CHECK(pads("ship_a").rows.empty());
    CHECK(w.store().read(kind("ship"), "ship_a", 44)->values["hangar_s"].text.empty());
    CHECK_EQ(pads("ship_two").rows.at(0)["line"].text, std::string("0 50 0"));
    CHECK_EQ(w.store().read(kind("ship"), "ship_two", 44)->values["hangar_s"].text, std::string("10"));
    CHECK(dock_at() != orders);  // (the copy is one too)
    w.save(w.store().remove(kind("ship"), "ship_two"));
    CHECK_EQ(dock_at(), orders);
    w.save(w.store().edit(kind("ship"), "ship_b", {{"pads", w.store().read(kind("ship"), "ship_b", 44)->game_values["pads"]}}, 44));
    told.clear();
    for (auto& c : w.store().project_changes(44)) told += c.path + " " + c.action + " " + c.id + "." + c.field + " " + c.after + "\n";
    CHECK_EQ(told, std::string());

    // a ship another mod imported with X4Kit: only the project's own import sets its docks there
    const std::string there = "ext/other/";
    w.put(there + "content.xml", "<content id='other' version='100' name='Other' enabled='1' save='0'/>");
    w.put(there + "libraries/wares.xml", "<diff><add sel='/wares'><ware id='ship_own_s_far' name='Far' transport='ship' tags='ship'><component ref='ship_own_s_far_macro'/></ware></add></diff>");
    w.put(there + "index/macros.xml", "<diff><add sel='/index'><entry name='ship_own_s_far_macro' value='extensions\\other\\far_macro'/></add></diff>");
    w.put(there + "index/components.xml", "<diff><add sel='/index'><entry name='ship_own_s_far' value='extensions\\other\\far'/></add></diff>");
    w.put(there + "far_macro.xml", "<macros><macro name='ship_own_s_far_macro' class='ship_s'><component ref='ship_own_s_far'/><connections><connection ref='con_dock'><macro ref='area_macro' connection='root'/></connection></connections></macro></macros>");
    w.put(there + "far.xml", "<components><component name='ship_own_s_far' class='ship_s'><connections><connection name='con_dock' tags='dockarea'/></connections></component></components>");
    w.reload();
    auto theirs = pads("ship_own_s_far");
    CHECK_EQ(theirs.rows.size(), std::size_t(1));
    if (theirs.rows.empty()) return;
    theirs.rows[0]["y"].text = "6";
    w.save(w.store().edit(kind("ship"), "ship_own_s_far", {{"pads", theirs}}, 44));
    CHECK_EQ(pads("ship_own_s_far").rows.at(0)["y"].text, std::string("6"));
}

TEST(own_landing_pad_nobody_sees) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const std::string& text) {
        const auto src = "src/q" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/material_library.xml", "<materiallibrary/>");
    add("index/macros.xml", "<index><entry name='ship_a_macro' value='assets\\units\\macros\\ship_a_macro'/><entry name='area_macro' value='assets\\macros\\area_macro'/><entry name='bay_macro' value='assets\\macros\\bay_macro'/></index>");
    add("index/components.xml", "<index><entry name='hull' value='assets\\units\\hull'/><entry name='area' value='assets\\dock\\area'/><entry name='bay' value='assets\\bay'/></index>");
    add("assets/units/macros/ship_a_macro.xml", "<macros><macro name='ship_a_macro' class='ship_l'><component ref='hull'/><properties><hull max='1'/></properties><connections>"
                                                "<connection ref='con_dock'><macro ref='area_macro' connection='root'/></connection></connections></macro></macros>");
    add("assets/units/hull.xml", "<components><component name='hull' class='ship_l'><connections><connection name='con_dock' tags='dockarea'/></connections></component></components>");
    add("assets/dock/area.xml", "<components><component name='area' class='dockarea'><source geometry='assets\\area_data'/><connections><connection name='root' tags='part component '><offset/><parts><part name='part_main'/></parts></connection>"
                           "<connection name='lamp' tags='part ' parent='part_main'><parts><part name='part_lamp'/></parts></connection>"
                           "<connection name='b1' tags='dockingbay' parent='part_main'><offset><position x='0' y='0' z='5'/></offset></connection></connections></component></components>");
    add("assets/bay.xml", "<components><component name='bay' class='dockingbay'><source geometry='assets\\bay_data'/><connections><connection name='x' tags='component '/><connection name='floor' tags='part '><parts><part name='part_floor'/></parts></connection>"
                          "<connection name='stand' tags='dockpos ' parent='part_floor'/><connection name='in' tags='todock '><offset><position x='0' y='30' z='0'/></offset></connection>"
                          "<connection name='out' tags='launchpos '><offset><position x='0' y='20' z='0'/></offset></connection></connections></component></components>");
    add("assets/macros/area_macro.xml", "<macros><macro name='area_macro' class='dockarea'><component ref='area'/><connections><connection ref='b1'><macro ref='bay_macro' connection='x'/></connection></connections></macro></macros>");
    add("assets/macros/bay_macro.xml", "<macros><macro name='bay_macro' class='dockingbay'><component ref='bay'/><properties><dock external='1'/><docksize tags='dock_s'/></properties></macro></macros>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    const auto like = x4::read_ship_template(*w.game, x4::AssetIndex::load(*w.game), "area_macro", x4::OwnKind::Pad);
    CHECK_EQ(like.bays.size(), std::size_t(1));
    CHECK_EQ(like.points.at(0).place.pos[2], 5.0f);
    x4::ShipImportOptions o;
    o.id = "gap", o.like = "area_macro", o.name = "Gap", o.invisible = true;
    o.points["in"].pos = {0, -60, 5};
    x4::ProjectShip notes;
    auto import = [&] {
        const auto files = x4::import_ship(w.store(), *w.game, "my_mod", {}, like, o);
        notes.id = o.id, notes.ware = files.ware, notes.like = like.ware, notes.options = o;
        x4::write_ship(*w.base, w.root / "mod", files, notes);
        w.reload();
    };
    import();
    CHECK_EQ(notes.ware, std::string("pad_own_s_gap"));
    auto pads = x4::load_pads(*w.game, x4::AssetIndex::load(*w.game));
    CHECK_EQ(pads.size(), std::size_t(2));
    CHECK(pads.at(0).own && pads[0].bare && !pads[0].seen && pads[0].ships == 0 && pads[0].macro == "pad_own_s_gap_macro");
    CHECK_EQ(pads[0].bays.at(0).from[1], -60.0f);
    CHECK_EQ(pads[0].bays[0].at[2], 5.0f);
    CHECK_EQ(x4::ship_templates(*w.game, x4::AssetIndex::load(*w.game), x4::OwnKind::Pad).size(), std::size_t(1));  // (own ones are no templates)
    const auto index = x4::AssetIndex::load(*w.game);
    const auto area = w.store().document(index.components.resolve("pad_own_s_gap")->path);
    CHECK(area->select_node("//connection[@name='root']") && area->select_node("//connection[@name='b1']") && !area->select_node("//connection[@name='lamp']"));  // it hangs on the ship by root
    CHECK(!area->select_node("//part") && !area->select_node("//@parent"));
    std::string told;
    for (auto& c : x4::with_ship_changes(w.root / "mod", "my_mod", w.store().project_changes(44))) told += c.kind + ":" + c.id + " ";
    CHECK_EQ(told, std::string("pad:pad_own_s_gap "));

    // on a ship, for it alone with another approach: it cannot go while it is there
    auto on = w.store().read(kind("ship"), "ship_a", 44)->values["pads"];
    on.rows.push_back({{"name", val("con_x4kitpad_a_01")}, {"macro", val("pad_own_s_gap_macro")}, {"x", val("0")}, {"y", val("9")}, {"z", val("0")}, {"turn", val("0 0 0")}, {"line", val("0 -70 0")}});
    w.save(w.store().edit(kind("ship"), "ship_a", {{"pads", on}}, 44));
    CHECK_EQ(w.store().read(kind("ship"), "ship_a", 44)->values["pads"].rows.at(1)["macro"].text, std::string("pad_own_s_gap_macro"));
    CHECK_THROWS(x4::remove_ship(w.store(), *w.base, w.root / "mod", "gap", x4::OwnKind::Pad));
    on.rows.pop_back();
    w.save(w.store().edit(kind("ship"), "ship_a", {{"pads", on}}, 44));
    o.name = "Gap two";
    import();
    x4::remove_ship(w.store(), *w.base, w.root / "mod", "gap", x4::OwnKind::Pad);
    w.reload();
    CHECK_EQ(x4::load_pads(*w.game, x4::AssetIndex::load(*w.game)).size(), std::size_t(1));
    CHECK(w.store().project_changes(44).empty());
    std::string left;
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod"))
        if (f.is_regular_file() && f.path().generic_string().find("gap") != std::string::npos) left += f.path().generic_string() + " ";
    CHECK_EQ(left, std::string());
    o.id = "a_x4kit_b";
    CHECK_THROWS(import());
}

TEST(entity_rename_writes_texts_of_the_project) {
    World w;
    w.save(w.store().edit(kind("ware"), "cells", {{"name", val("Super (Zellen)")}}, 49));
    CHECK_EQ(w.store().read(kind("ware"), "cells", 49)->summary.name, std::string("Super (Zellen)"));
    // the other languages keep the game's wording: changing the German name is no English one
    CHECK_EQ(w.store().read(kind("ware"), "cells", 44)->summary.name, std::string("Energy Cells"));
    auto ref = w.store().read(kind("ware"), "cells", 49)->values["name"].text;
    w.save(w.store().edit(kind("ware"), "cells", {{"name", val("Zellen")}}, 49));  // the same text entry again
    CHECK_EQ(w.store().read(kind("ware"), "cells", 49)->values["name"].text, ref);
    CHECK_EQ(w.store().read(kind("ware"), "cells", 49)->summary.name, std::string("Zellen"));
}

TEST(entity_names_with_recordings) {
    World w;
    x4::Recording tone{22050, std::vector<float>(4000)};
    for (std::size_t i = 0; i < tone.samples.size(); ++i) tone.samples[i] = 0.3f * std::sin(static_cast<float>(i) * 0.2f);
    const auto sound = x4::write_wav(tone);
    auto with = [&](x4::EntityValue v, std::vector<int> langs, bool out = false) {
        for (int l : langs) v.voice[l] = out ? std::vector<std::uint8_t>() : sound;
        return v;
    };
    auto recordings = [&] {
        std::string out;
        for (auto& l : x4::project_recordings(w.root / "mod")) out += l.key() + " ";
        return out;
    };
    auto now = [&](int lang) { return w.store().read(kind("ship"), "ship_a", lang)->values["basename"]; };
    // a typed name with recordings in two languages: its text stands on a page the game speaks
    w.save(w.store().edit(kind("ship"), "ship_a", {{"basename", with(val("Falcon"), {44, 49})}}, 44));
    const auto ref = now(44).text;
    const auto key = x4::parse_text_ref(ref);
    CHECK(key.has_value() && key->page >= 990000);
    CHECK_EQ(now(44).display, std::string("Falcon"));
    CHECK(x4::TextDb::load(*w.game, 44).voiced(key->page));
    auto page_sounds = [&] {  // what the game finds the page's recordings by
        std::string out;
        for (auto s : w.store().document("libraries/sound_library.xml")->document_element().children("sound"))
            if (s.attribute("id").as_uint() == key->page) out += std::string(s.attribute("id").value() + 7) + ":" + s.child("sample").attribute("start").value() + " ";
        return out;
    };
    const std::string heard = "voice\\" + std::to_string(key->page) + "\\normal ";
    CHECK_EQ(page_sounds(), "normal:" + heard + "comm:" + heard);
    const std::string id = std::to_string(key->page) + "/" + std::to_string(key->id);
    CHECK_EQ(recordings(), "l044/" + id + " l049/" + id + " ");
    for (auto k : x4::kVoiceKinds) {
        const auto* f = w.game->find(x4::voice_path({49, key->page, key->id}, k));
        CHECK(f && f->base && x4::read_recording(w.game->read(*f->base)).samples.size() > 100);
    }
    // another wording keeps its place and recordings; other texts of the mod go to the other page
    w.save(w.store().edit(kind("ship"), "ship_a", {{"basename", val("Falke")}, {"name", val("Falke Mk1")}}, 49));
    CHECK(now(49).text == ref && now(49).display == "Falke" && now(44).display == "Falcon");
    CHECK(x4::parse_text_ref(w.store().read(kind("ship"), "ship_a", 49)->values["name"].text)->page < 990000);
    CHECK_EQ(recordings(), "l044/" + id + " l049/" + id + " ");
    const auto told = x4::with_voice_changes(w.root / "mod", w.store().project_changes(44), [](auto&) { return std::string("Falcon"); });
    CHECK_EQ(std::ranges::count_if(told, [](auto& c) { return c.kind == "recording"; }), 1);
    CHECK_EQ(std::ranges::count_if(told, [](auto& c) { return (c.path.ends_with(".ogg") || c.path.ends_with("sound_library.xml")) && c.kind.empty(); }), 0);
    // one language taken out, then the name gone: its recordings and texts go with it
    w.save(w.store().edit(kind("ship"), "ship_a", {{"basename", with(now(44), {49}, true)}}, 44));
    CHECK_EQ(recordings(), "l044/" + id + " ");
    CHECK_EQ(now(44).text, ref);
    w.save(w.store().edit(kind("ship"), "ship_a", {{"basename", val("{20101,1}")}}, 44));
    CHECK_EQ(recordings(), std::string());
    CHECK(!std::filesystem::exists(w.root / "mod/subst"));
    CHECK(!x4::TextDb::load(*w.game, 44).raw({key->page, key->id}));
    CHECK_EQ(page_sounds(), std::string());
    // the name as it is, on a page without a voice: the words of every language move along
    w.save(w.store().edit(kind("ware"), "cells", {{"name", with(w.store().read(kind("ware"), "cells", 44)->values["name"], {44})}}, 44));
    CHECK_EQ(w.store().read(kind("ware"), "cells", 49)->summary.name, std::string("Energiezellen"));
    CHECK_EQ(w.store().read(kind("ware"), "cells", 44)->summary.name, std::string("Energy Cells"));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"variation", with(val(""), {44})}}, 44));
    CHECK_THROWS(w.save(w.store().edit(kind("ship"), "ship_a", {{"variation", [] { auto v = val("x"); v.voice[44] = {1, 2, 3}; return v; }()}}, 44)));
}

TEST(entity_rows_keep_what_the_form_does_not_show) {
    World w;
    auto s = w.store();
    auto recipes = s.read(kind("ware"), "cells", 44)->values["production"];
    auto& ingredients = recipes.rows[0]["ingredients"].rows;
    ingredients[0]["amount"] = val("7");
    ingredients.push_back({{"ware", val("cells")}, {"amount", val("1")}});
    auto files = s.edit(kind("ware"), "cells", {{"production", recipes}}, 44);
    auto& doc = *files.at("libraries/wares.xml");
    CHECK(doc.select_node("//ware[@id='cells']/production/effects/effect"));  // not in the form: untouched
    CHECK_EQ(std::string(doc.select_node("//production/primary/ware[@ware='ice']/@amount").attribute().value()), std::string("7"));
    CHECK(doc.select_node("//production/primary/ware[@ware='cells']"));
    CHECK_EQ(w.save(files), std::size_t(2));
}

TEST(entity_moons_of_a_planet) {
    World w;
    w.put("map", "<defaults><dataset macro='Cluster_01_macro'><properties><identification name='Two'/><system><planets>"
                 "<planet name='{20201,1}(Cells)' population='{1042,10011}(None)'><shaderparams><param/></shaderparams></planet>"
                 "<planet name='Big' part='p' population='{1042,10021}' maxpopulation='5'><moons>"
                 "<moon name='Small' population='{1042,16011}(Uninhabited)'><shaderparams><param/></shaderparams></moon><moon name='{20201,2}'/></moons></planet>"
                 "</planets></system></properties></dataset></defaults>");
    x4::write_catalog(w.root / "02.cat", {{"libraries/mapdefaults.xml", w.root / "map"}});
    w.reload();
    auto s = w.store();
    auto planets = s.read(kind("cluster"), "Cluster_01_macro", 44)->values["planets"];
    CHECK(planets.rows.size() == 2 && planets.rows[0]["moons"].rows.empty() && planets.rows[1]["moons"].rows.size() == 2);
    CHECK_EQ(planets.rows[1]["moons"].rows[1]["name"].display, std::string("Ice"));
    auto edited = [&] {
        auto files = s.edit(kind("cluster"), "Cluster_01_macro", {{"planets", planets}}, 44);
        return std::move(files.at("libraries/mapdefaults.xml"));
    };
    auto has = [](const auto& doc, const char* what) { return doc->select_nodes((std::string("//planets/") + what).c_str()).size(); };
    // a moon for a planet without any, before what the schema wants behind it; another one's people get their text
    planets.rows[0]["moons"].rows.push_back({{"name", val("Mine")}, {"maxpopulation", val("12")}});
    planets.rows[1]["moons"].rows.erase(planets.rows[1]["moons"].rows.begin() + 1);
    planets.rows[1]["maxpopulation"] = val("");
    auto doc = edited();
    CHECK_EQ(has(doc, "planet[1]/moons[following-sibling::shaderparams]/moon[@maxpopulation='12'][@population='{1042,10021}']"), 1u);
    CHECK_EQ(has(doc, "planet[2][not(@maxpopulation)][starts-with(@population,'{1042,16011}')]/moons/moon[shaderparams]"), 1u);
    // renamed, planet and moon stay the elements they were
    auto renamed = val("Bigger"), moon = val("Smaller");
    renamed.from = "Big", moon.from = "Small";
    planets.rows[1]["name"] = renamed;
    planets.rows[1]["moons"].rows[0]["name"] = moon;
    planets.rows.erase(planets.rows.begin());
    doc = edited();
    CHECK_EQ(has(doc, "planet"), 1u);
    CHECK_EQ(has(doc, "planet[@part='p'][not(@name='Big')]/moons/moon[shaderparams][not(@name='Small')]"), 1u);
    planets.rows[0]["moons"].rows.clear();
    CHECK_EQ(has(edited(), "planet//moon"), 0u);
}

TEST(entity_duplicate_remove_and_refusals) {
    World w;
    w.save(w.store().duplicate(kind("ware"), "cells", "my_cells", "Meine Zellen", 49));
    auto s = w.store();
    auto d = s.read(kind("ware"), "my_cells", 49);
    CHECK(d && d->summary.added);
    CHECK_EQ(d->summary.name, std::string("Meine Zellen"));
    CHECK_EQ(s.project_changes(49).at(0).action, std::string("added"));
    // what a user meets is a sentence the page can say in their language
    auto refused = [](auto&& f, std::string_view text, std::string_view about = {}) {
        try {
            f();
        } catch (const x4::MessageError& e) {
            return e.message.text.contains(text) && e.about == about;
        }
        return false;
    };
    CHECK(refused([&] { s.duplicate(kind("ware"), "cells", "ice", "", 49); }, "already"));
    CHECK(refused([&] { s.duplicate(kind("ware"), "cells", "bad id", "", 49); }, "letters, digits"));
    CHECK(refused([&] { s.edit(kind("ware"), "cells", {{"price_average", val("abc")}}, 49); }, "not a number", "price_average"));
    // a value out of its range is never bent into it, a name never emptied
    CHECK(refused([&] { s.edit(kind("ware"), "cells", {{"volume", val("-5")}}, 49); }, "too small", "volume"));
    CHECK(refused([&] { s.edit({{&kind("ware"), "cells", {{"volume", val("-5")}}}}, 49); }, "too small", "Energiezellen: volume"));
    CHECK(refused([&] { s.edit(kind("ware"), "cells", {{"name", val("")}}, 49); }, "name cannot be empty", "name"));
    CHECK(refused([&] { s.edit(kind("ware"), "my_cells", {{"name", val("  ")}}, 49); }, "name cannot be empty", "name"));
    CHECK_THROWS(s.edit(kind("ware"), "cells", {{"nope", val("1")}}, 49));
    CHECK(s.removed(kind("ware"), 44).empty());
    w.save(s.remove(kind("ware"), "ice"));
    CHECK_EQ(w.store().removed(kind("ware"), 44).size(), std::size_t(1));
    CHECK(!w.store().read(kind("ware"), "ice", 49));
}

TEST(entity_jobs_and_modules) {
    World w;
    auto s = w.store();
    CHECK_EQ(s.list(kind("job"), 49).size(), std::size_t(1));  // mass traffic has no ship to describe
    auto files = s.edit(kind("job"), "patrol", {{"quota_sector", val("2")}, {"ship_tags", val("[military, carrier]")}, {"rebuild", val("true")}}, 49);
    auto& jobs = *files.at("libraries/jobs.xml");
    CHECK_EQ(std::string(jobs.select_node("//job[@id='patrol']/quota/@sector").attribute().value()), std::string("2"));
    CHECK_EQ(std::string(jobs.select_node("//job[@id='patrol']/modifiers/@rebuild").attribute().value()), std::string("true"));
    w.save(files);
    CHECK_EQ(w.store().project_changes(49).size(), std::size_t(3));

    auto d = s.read(kind("moduleplan"), "prod_a", 49);
    CHECK(d.has_value());
    CHECK_EQ(d->summary.name, std::string("Nova"));                     // named by its group's macro
    CHECK_EQ(d->summary.icon, std::string("module_ship_a_macro"));
    auto rows = d->values.at("together");
    CHECK_EQ(rows.rows.size(), std::size_t(2));
    rows.rows[1]["chance"].text = "35";
    auto plans = s.edit(kind("moduleplan"), "prod_a", {{"together", rows}}, 49);
    auto& plan = *plans.at("libraries/modules.xml");
    CHECK(plan.select_node("//production[@ref='other'][@chance='50']"));  // a row without the key attribute stays
    CHECK(plan.select_node("//production[@ware='ice'][@chance='35']"));
    x4::EntityValue nameless;
    nameless.rows.push_back({{"chance", val("1")}});
    CHECK_THROWS(s.edit(kind("job"), "patrol", {{"params", nameless}}, 49));
}

// category/extension: rows whose first column is itself an editable list, so nothing in them is a fixed key
TEST(entity_rows_without_a_key_keep_their_elements) {
    auto text = [](x4::EntityValue& row_cell, const char* t) { row_cell = val(t); };
    // the extensions after an edit as "faction|race|hidden", and the operations of the patch
    auto after = [&](auto&& edit, std::size_t ops) {
        World w;
        auto rows = w.store().read(kind("moduleplan"), "prod_b", 49)->values.at("extensions");
        CHECK_EQ(rows.rows.size(), std::size_t(3));
        edit(rows.rows);
        CHECK_EQ(w.save(w.store().edit(kind("moduleplan"), "prod_b", {{"extensions", rows}}, 49)), ops);
        auto s = w.store();
        std::string out;
        for (auto n : s.document("libraries/modules.xml")->select_nodes("//module[@id='prod_b']/category/*"))
            out += n.node().name() == std::string_view("note") ? std::string("note ")
                 : std::string(n.node().attribute("faction").value()) + "|" + n.node().attribute("race").value() + "|" +
                       n.node().attribute("hidden").value() + " ";
        if (ops) CHECK_EQ(s.project_changes(49).at(0).field, std::string("extensions"));
        return out;
    };
    using Rows = decltype(x4::EntityValue::rows);
    const std::string same = "[split, freesplit]||1 note boron|boron|2 ||3 ";
    CHECK_EQ(after([](Rows&) {}, 0), same);
    // one list edited, wholly replaced (faction is a key attribute to make_diff: the one element goes and comes back
    // changed); a second column cleared is only the removal of its attribute
    CHECK_EQ(after([&](Rows& r) { text(r[0]["factions"], "[split, freesplit, court]"); }, 2), std::string("[split, freesplit, court]||1 note boron|boron|2 ||3 "));
    CHECK_EQ(after([&](Rows& r) { text(r[0]["factions"], "teladi"); }, 2), std::string("teladi||1 note boron|boron|2 ||3 "));
    CHECK_EQ(after([&](Rows& r) { text(r[1]["races"], ""); }, 1), std::string("[split, freesplit]||1 note boron||2 ||3 "));
    // deleted: the others keep what the form does not show; emptied is the same as deleted
    CHECK_EQ(after([](Rows& r) { r.erase(r.begin()); }, 1), std::string("note boron|boron|2 ||3 "));
    CHECK_EQ(after([&](Rows& r) { text(r[0]["factions"], ""); }, 1), std::string("note boron|boron|2 ||3 "));
    // deleted and another one added elsewhere: the new one does not take over the old element
    CHECK_EQ(after([](Rows& r) {
        r.erase(r.begin());
        r.push_back({{"factions", val("argon")}});
    }, 2), std::string("note boron|boron|2 ||3 argon|| "));
    CHECK_EQ(after([](Rows& r) { r.push_back({{"factions", val("")}, {"races", val("")}}); }, 0), same);  // nothing picked yet

    // "My mod" names who came, not how many rows there are
    World w;
    auto rows = w.store().read(kind("moduleplan"), "prod_b", 49)->values.at("extensions");
    text(rows.rows[1]["factions"], "[boron, argon]");
    w.save(w.store().edit(kind("moduleplan"), "prod_b", {{"extensions", rows}}, 49));
    auto c = w.store().project_changes(49).at(0);
    CHECK_EQ(c.before, std::string("split, freesplit; boron"));
    CHECK_EQ(c.after, std::string("split, freesplit; boron, Argonen"));
}

// since 9.00 a sector holds its resources itself: "<size>_<ware>_<yield>_<speed>" as four columns
TEST(resource_areas_saved_as_they_are_add_no_field) {
    // some sectors of the game have resources and no field for them: only another list of areas brings one
    World w;
    w.put("version.dat", "900");
    w.reload();
    const char* sector = "Cluster_01_Sector001_macro";
    const auto now = w.store().read(kind("sector"), sector, 49);
    auto v = now->values.at("resourceareas");
    v.rows.push_back({{"ware", val("ice")}});
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", v}}, 49));
    const auto after = w.store().read(kind("sector"), sector, 49)->values.at("resourceareas");
    CHECK_EQ(after.rows.size(), std::size_t(now->values.at("resourceareas").rows.size() + 1));
    for (auto& [path, doc] : w.store().edit(kind("sector"), sector, {{"resourceareas", after}, {"bounds_x", val("")}}, 49)) CHECK(path.find("clusters") == std::string::npos);
}

TEST(resource_areas_offer_a_mods_own_steps) {
    // a mod adds steps to regionyields.xml and its sectors name them: they belong to the choices, after the game's
    World w;
    w.put("version.dat", "900");
    w.put("ext/f/content.xml", "<content id='f' enabled='1'/>");
    w.put("ext/f/libraries/regionyields.xml", "<diff><add sel='/regionyields/boundaries'><boundary id='sphere_giant'/></add><add sel='/regionyields/yields'><yield id='ore17d40'/></add>"
                                              "<add sel='/regionyields/gatherspeeds'><gatherspeed id='instant'/></add></diff>");
    w.reload();
    std::size_t seen = 0;
    for (auto& s : kind("sector").sections)
        for (auto& f : s.fields)
            if (f.key == "resourceareas")
                for (auto& c : f.columns) {
                    const std::string own = c.key == "yield" ? "ore17d40" : c.key == "size" ? "sphere_giant" : c.key == "speed" ? "instant" : "";
                    if (own.empty()) continue;
                    ++seen;
                    const auto offered = w.store().choices(c, 49);
                    CHECK_EQ(offered.size(), std::size_t(6));  // the five of the game, each once
                    CHECK_EQ(offered.back().value, own);
                }
    CHECK_EQ(seen, std::size_t(3));
}

TEST(resource_areas_of_a_sector) {
    World w;
    w.put("version.dat", "900");
    w.reload();
    const char* sector = "Cluster_01_Sector001_macro";
    auto areas = [&] { return w.store().read(kind("sector"), sector, 49)->values.at("resourceareas"); };
    x4::EntityValue v;
    v.rows.push_back({{"ware", val("ice")}});  // the rest is filled up
    v.rows.push_back({{"ware", val("ice")}, {"amount", val("3")}, {"size", val("sphere_large")}, {"yield", val("high")}, {"speed", val("slow")}});
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", v}}, 49));
    auto doc = w.store().document("libraries/mapdefaults.xml");
    auto p = doc->document_element().find_child_by_attribute("macro", sector).child("properties");
    CHECK_EQ(std::string(p.child("identification").next_sibling().name()), std::string("resourceareas"));  // the schema's order
    auto r = p.child("resourceareas").first_child();
    CHECK_EQ(std::string(r.attribute("ref").value()), std::string("sphere_small_ice_low_average"));
    CHECK_EQ(std::string(r.next_sibling().attribute("ref").value()), std::string("sphere_large_ice_high_slow"));
    v = areas();
    CHECK_EQ(v.rows.at(1).at("size").text, std::string("sphere_large"));
    CHECK_EQ(v.rows.at(1).at("ware").display, std::string("Eis"));
    // one part changed: the others stay
    v.rows[1]["yield"] = val("veryhigh");
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", v}}, 49));
    CHECK_EQ(areas().rows.at(1).at("yield").text, std::string("veryhigh"));
    CHECK_EQ(areas().rows.at(1).at("speed").text, std::string("slow"));
    // on the map, and no regions are added any more
    auto s = w.store();
    auto m = x4::load_map(x4::AssetIndex::load(*w.game), [&](const std::string& f) { return s.document(f); }, [&](std::string_view raw) { return s.readable(raw, 49); });
    auto& found = m.clusters[0].sectors.at(0).resources;
    CHECK(std::any_of(found.begin(), found.end(), [](auto& x) { return x.region.empty() && x.yield == "veryhigh" && x.amount == 3 && x.holds == 0; }));
    // what an area holds, how fast it is mined and when the next one comes
    w.put("ext/y/content.xml", "<content id='y' enabled='1'/>");
    w.put("ext/y/libraries/regionyields.xml", "<diff><add sel='/regionyields/yields'><yield id='veryhigh'><ware id='ice' yield='2000000' respawndelay='180'/></yield></add><add sel='/regionyields/gatherspeeds/gatherspeed' type='@factor'>0.5</add></diff>");
    w.reload();
    auto rich = w.store();
    const auto told = x4::load_map(x4::AssetIndex::load(*w.game), [&](const std::string& f) { return rich.document(f); }, [&](std::string_view raw) { return rich.readable(raw, 49); });
    auto& ices = told.clusters[0].sectors.at(0).resources;
    CHECK(std::any_of(ices.begin(), ices.end(), [](auto& x) { return x.yield == "veryhigh" && x.holds == 2000000 && x.respawn == 180 && x.factor == 0.5; }));
    CHECK_THROWS(x4::add_region(s, sector, "rocks"));
    // what no region of the sector holds gets a field of the game, and loses it with the last of its areas
    CHECK_EQ(x4::resources_without_field(w.store()).at("cluster_01_sector001_macro").size(), std::size_t(1));  // (the test's game has none for ice)
    w.put("ext/f/content.xml", "<content id='f' enabled='1'/>");
    w.put("ext/f/libraries/regionobjectgroups.xml", "<diff><add sel='/groups'><group name='ice_l' resource='ice'/><group name='rock_l' resource='ore'/></add></diff>");
    w.put("ext/f/libraries/region_definitions.xml", "<diff><add sel='/regions'><region name='p1_40km_ice_field' density='4.5'><boundary class='cylinder'><size r='25000' linear='5000'/></boundary><fields><asteroid groupref='ice_l'/></fields></region>"
                                                    "<region name='p1_40km_hydrogen_field' density='1.5'><fields><volumetricfog medium='hydrogen' densityfactor='0.37'/><nebula resources='hydrogen helium'/></fields></region></add></diff>");
    w.reload();
    auto placed = [&](const char* region) { return w.store().document("maps/xu_ep2_universe/clusters.xml")->select_nodes(("//connection[@ref='regions'][macro/properties/region/@ref='" + std::string(region) + "']").c_str()).size(); };
    CHECK(x4::resources_without_field(w.store()).size() == 1 && placed("p1_40km_ice_field") == 0);
    x4::FieldCheck check;
    x4::resources_without_field(w.store(), &check);
    CHECK(check.sectors == 1 && check.skipped.empty());
    w.save(x4::settle_fields(w.store(), sector));  // (a mod made before X4Kit knew)
    CHECK(x4::resources_without_field(w.store()).empty() && placed("p1_40km_ice_field") == 3);  // (a large area: three)
    w.save(x4::settle_fields(w.store(), sector));  // (once more: no second one)
    CHECK_EQ(placed("p1_40km_ice_field"), std::size_t(3));
    v = areas();
    v.rows.push_back({{"ware", val("hydrogen")}});
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", v}}, 49));
    CHECK(placed("p1_40km_ice_field") == 3 && placed("p1_40km_hydrogen_field") == 1);
    // how far the two nearest fields are apart
    auto apart = [&] {
        const auto d = w.store().document("maps/xu_ep2_universe/clusters.xml");
        const auto all = d->select_nodes("//connection[@ref='regions'][contains(macro/properties/region/@ref, 'p1_40km')]/offset/position");
        double least = 1e300;
        for (std::size_t i = 0; i < all.size(); ++i)
            for (std::size_t j = 0; j < i; ++j)
                least = std::min(least, std::hypot(all[i].node().attribute("x").as_double() - all[j].node().attribute("x").as_double(), all[i].node().attribute("z").as_double() - all[j].node().attribute("z").as_double()));
        return least;
    };
    CHECK(apart() >= 30000);
    // little room: one of each only; more room again: they part
    w.save(w.store().edit(kind("sector"), sector, {{"bounds_x", val("8000")}, {"bounds_z", val("8000")}}, 49));
    CHECK(placed("p1_40km_ice_field") == 1 && placed("p1_40km_hydrogen_field") == 1 && apart() < 30000);
    w.save(w.store().edit(kind("sector"), sector, {{"bounds_x", val("200000")}, {"bounds_z", val("200000")}}, 49));
    CHECK(placed("p1_40km_ice_field") == 3 && placed("p1_40km_hydrogen_field") == 1 && apart() >= 30000);
    auto at = [&] { return w.store().document("maps/xu_ep2_universe/clusters.xml")->select_node("//connection[@ref='regions'][macro/properties/region/@ref='p1_40km_hydrogen_field']/offset/position/@x").attribute().as_double(); };
    const auto before = at();
    w.save(w.store().edit(kind("sector"), sector, {{"bounds_x", val("10000")}, {"bounds_z", val("10000")}, {"centre_x", val("500000")}}, 49));  // where the areas may lie
    CHECK(at() != before && placed("p1_40km_hydrogen_field") == 1);
    w.save(w.store().edit(kind("sector"), sector, {{"bounds_x", val("")}, {"bounds_z", val("")}, {"centre_x", val("")}}, 49));
    v.rows.erase(v.rows.begin(), v.rows.begin() + 2);
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", v}}, 49));
    CHECK(placed("p1_40km_ice_field") == 0 && placed("p1_40km_hydrogen_field") == 1);
    for (auto& c : w.store().project_changes(49)) CHECK_EQ(c.kind, std::string("sector"));
    // placed by hand: moved and added ones stay, whatever happens to the resources
    auto plan = [&] { return x4::sector_plan(w.store(), sector, 49); };
    auto own = [&] {
        std::vector<x4::FieldPlace> out;
        for (auto& f : plan().fields)
            out.push_back({f.id, {}, f.x, f.y, f.z});
        return out;
    };
    CHECK(plan().automatic && own().size() == 1 && !plan().ready.empty());
    auto places = own();
    places[0].x = 12000, places[0].y = -3000, places[0].z = 34000;
    places.push_back({{}, "p1_40km_ice_field", -50000, 0, 0});
    w.save(x4::arrange_fields(w.store(), sector, places));
    CHECK(!plan().automatic && own().size() == 2);
    auto moved = own()[0];
    CHECK(moved.x == 12000 && moved.y == -3000 && moved.z == 34000);
    v.rows.push_back({{"ware", val("ice")}, {"size", val("sphere_huge")}});
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", v}}, 49));
    CHECK_EQ(own().size(), std::size_t(2));  // (its ice lies in the one placed by hand)
    CHECK(own()[0].x == 12000);
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {{"nobody", {}, 0, 0, 0}}));
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {{moved.id, {}, 9e6, 0, 0}}));
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {{{}, "no_such_field", 0, 0, 0}}));
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {moved, moved}));
    w.save(x4::arrange_fields_anew(w.store(), sector));
    CHECK(plan().automatic && placed("p1_40km_ice_field") == 4 && placed("p1_40km_hydrogen_field") == 1);
    // the game's fields as well: moved, back, taken out and brought back, each time without a trace
    w.save(x4::arrange_fields(w.store(), sector, {}));
    CHECK(own().empty());
    w.put("ext/f/maps/xu_ep2_universe/clusters.xml", "<diff><add sel=\"/macros/macro[@name='Cluster_01_macro']/connections\"><connection name='Ice1' ref='regions'><offset><position x='700000' y='4' z='3000'/><rotation yaw='90'/></offset>"
                                                     "<macro name='ice1'><properties><region ref='p1_40km_ice_field'/></properties></macro></connection>"
                                                     "<connection name='Last' ref='regions'><macro name='last'><properties><region ref='p1_40km_hydrogen_field'/></properties></macro></connection></add></diff>");
    w.reload();
    const auto clusters = [&] { return w.store().project_changes(49); };
    const auto untouched = clusters().size();
    const auto game = own();
    CHECK(game.size() == 2 && !plan().fields[0].own && plan().gone.empty() && game[0].x == 700000);
    auto there = game;
    there[1].x = 5000;
    w.save(x4::arrange_fields(w.store(), sector, there));  // (the other one lies farther out than one may move it, and stays)
    CHECK(own().size() == 2 && own()[1].x == 5000 && plan().fields[1].moved && plan().fields[1].was_x == 0 && !plan().fields[0].moved);
    there[0].x = 700001;
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, there));
    w.save(x4::arrange_fields(w.store(), sector, game));
    CHECK(!plan().fields[1].moved && clusters().size() == untouched);
    w.save(x4::arrange_fields(w.store(), sector, {game[1]}));
    CHECK(own().size() == 1 && plan().gone.size() == 1 && plan().gone[0].id == "Ice1" && plan().gone[0].x == 700000);
    w.save(x4::arrange_fields(w.store(), sector, game));
    CHECK(own().size() == 2 && plan().gone.empty() && clusters().size() == untouched);
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {{"nobody", {}, 0, 0, 0}}));
    // what a field holds: a field of a kind that others use gets a version of its own, one that is alone changes in place
    const auto kinds = [&] { return w.store().document("libraries/region_definitions.xml")->select_nodes("//region[contains(@name, '_fieldkind')]").size(); };
    there = game;
    there[0].wares = {"ice", "hydrogen"};  // (Ice1's kind is one X4Kit places everywhere)
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(kinds() == 1 && plan().fields[0].wares == std::vector<std::string>({"hydrogen", "ice"}) && plan().fields[1].wares.size() == 2);
    CHECK(w.store().document("libraries/region_definitions.xml")->select_nodes("//region[contains(@name, '_fieldkind')]/fields/volumetricfog[@densityfactor > 0.12 and @densityfactor < 0.13]").size() == 1);  // (thinner, not gone)
    there.push_back({{}, "p1_40km_ice_field", 0, 0, 60000, {"ice", "hydrogen"}});
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(kinds() == 1 && own().size() == 3);  // (two alike are one)
    there = own();
    there.back().wares = {"hydrogen"};
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(kinds() == 2 && plan().fields[0].wares.size() == 2 && plan().fields.back().wares.size() == 1);
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {{game[0].id, {}, game[0].x, game[0].y, game[0].z, {"nosuchware"}}, game[1]}));
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, {{game[0].id, {}, game[0].x, game[0].y, game[0].z, {}, 9e6}, game[1]}));
    there = game;
    there[0].wares = {"ice"};
    w.save(x4::arrange_fields(w.store(), sector, there));  // as the game has it: its own kind again, and no version left
    CHECK(kinds() == 0 && clusters().size() == untouched);
    // a belt: a round field of the game gets a course, changes it, and is round again without a trace
    std::vector<x4::WayPoint> way = {{-60000, 0, 40000}, {0, 5000, -40000}, {60000, 0, 40000}};
    x4::smooth_way(way);
    CHECK(way[1].tx == 1 && way[1].before == 20000 && way[1].after == 20000 && way[0].before == 0 && way[0].tz < 0 && way[2].tz > 0 && way[2].after == 0);
    there = game;
    there[0].way = way, there[0].radius = 8000;
    w.save(x4::arrange_fields(w.store(), sector, there));
    const auto belt = [&] { return plan().fields[0]; };
    CHECK(belt().way.size() == 3 && belt().radius == 8000 && belt().bent && belt().was_way.empty() && std::abs(belt().way[1].x) < 0.1 && std::abs(belt().way[1].y - 5000) < 0.1 && belt().wares.size() == 1);
    // (its place is turned by 90 degrees: north there is east here)
    CHECK_EQ(w.store().document("libraries/region_definitions.xml")->select_node("//region[contains(@name, '_fieldkind')]/boundary/splineposition/@z").attribute().as_double(), -60000.0);
    way[1].tx = 0, way[1].tz = 1;
    there = game;
    there[0].way = way;
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(kinds() == 1 && std::abs(belt().way[1].tz - 1) < 1e-4 && belt().radius == 8000);
    there[0].way = std::vector<x4::WayPoint>{way[0], way[0]};
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, there));
    there[0].way = std::vector<x4::WayPoint>{way[0]};
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, there));
    there[0].way = way, (*there[0].way)[1].x = std::nan("");
    CHECK_THROWS(x4::arrange_fields(w.store(), sector, there));
    there = game;
    there[0].way = std::vector<x4::WayPoint>{}, there[0].radius = 25000;
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(kinds() == 0 && clusters().size() == untouched && belt().way.empty());
    // a belt with a hole cut into it (<boundaries>, as in the Boron sectors): seen, bent and put back; the hole stays
    w.put("ext/f/maps/xu_ep2_universe/clusters.xml", "<diff><add sel=\"/macros/macro[@name='Cluster_01_macro']/connections\"><connection name='Tube' ref='regions'>"
                                                     "<macro name='tube'><properties><region ref='tube'/></properties></macro></connection></add></diff>");
    w.put("ext/f/libraries/region_definitions.xml", "<diff><add sel='/regions'><region name='tube' density='1'><boundaries><boundary class='sphere' invert='true'><size r='900'/></boundary>"
                                                    "<boundary class='splinetube'><size r='7000'/><splineposition x='-9000' y='0' z='0' tx='1' ty='0' tz='0' inlength='0' outlength='500'/>"
                                                    "<splineposition x='9000' y='0' z='0' tx='1' ty='0' tz='0' inlength='500' outlength='0'/></boundary></boundaries>"
                                                    "<fields><nebula resources='hydrogen'/></fields></region></add></diff>");
    w.reload();
    const auto tube_untouched = clusters().size();
    there = own();
    CHECK(there.size() == 1 && plan().fields[0].radius == 7000 && plan().fields[0].way.size() == 2);
    const auto as_was = there;
    way = plan().fields[0].way;
    way[1].z = 4000;
    there[0].way = way, there[0].radius = 6000;
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(belt().bent && belt().radius == 6000 && std::abs(belt().way[1].z - 4000) < 0.1 && belt().was_radius == 7000);
    const auto shapes = [&] { return w.store().document("libraries/region_definitions.xml")->select_nodes("//region[@name='tube']/boundaries/boundary").size(); };
    CHECK(shapes() == 2 && w.store().document("libraries/region_definitions.xml")->select_nodes("//region[@name='tube']/boundary").empty());
    there = as_was;
    there[0].way = plan().fields[0].was_way, there[0].radius = 7000;
    w.save(x4::arrange_fields(w.store(), sector, there));
    CHECK(!belt().bent && clusters().size() == tube_untouched && shapes() == 2);
    // taken back: nothing is left of it
    w.save(w.store().edit(kind("sector"), sector, {{"resourceareas", {}}}, 49));
    CHECK(w.store().project_changes(49).empty());
}

TEST(map_of_the_galaxy) {
    World w;
    auto read = [&] {
        auto s = w.store();
        auto index = x4::AssetIndex::load(*w.game);
        return x4::load_map(index, [&](const std::string& p) { return s.document(p); },
                            [&](std::string_view raw) { return s.readable(raw, 49); });
    };
    auto m = read();
    CHECK_EQ(m.clusters.size(), std::size_t(2));
    CHECK_EQ(m.clusters[0].name, std::string("Energiezellen"));  // the comment behind the reference is dropped
    auto& first = m.clusters[0].sectors.at(0);
    CHECK_EQ(first.name, std::string("Eis"));
    CHECK_EQ(first.owner, std::string("argon"));                 // by a station in one of its zones
    CHECK_EQ(first.resources.at(0).ware, std::string("ice"));
    auto& second = m.clusters[1].sectors.at(0);
    CHECK(second.sunlight == 1 && second.security == 0.75);      // what the sector leaves open its cluster says
    CHECK(second.owner.empty());                                 // ownerless and the player's own claim nothing
    CHECK(second.stations.at(0).id == "b" && !second.stations[0].placed);  // (only a sector: the game chooses where)
    CHECK(first.stations.at(0).placed);                          // in a zone
    CHECK_EQ(m.links.size(), std::size_t(1));
    CHECK_EQ(m.notes.size(), std::size_t(1));                    // the broken gate is told, not fatal
    CHECK_EQ(int(m.factions.at(0).b), 255);

    // a cluster without an offset gets one, before its macro as the game writes it
    auto files = w.store().edit(kind("clusterposition"), "Cluster_01_connection", {{"x", val("30000000")}, {"z", val("0")}}, 49);
    auto c = files.at("maps/xu_ep2_universe/galaxy.xml")->select_node("//connection[@name='Cluster_01_connection']").node();
    CHECK_EQ(std::string(c.first_child().name()), std::string("offset"));
    w.save(files);
    CHECK(read().clusters[0].x == 30000000);
    auto changes = w.store().project_changes(49);
    CHECK_EQ(changes.at(0).name, std::string("Energiezellen"));
    CHECK_EQ(changes.at(0).label, std::string("East"));
    CHECK_EQ(w.store().list(kind("sector"), 49).size(), std::size_t(2));
    CHECK_EQ(w.store().list(kind("cluster"), 49).size(), std::size_t(2));  // the demo map's is left out
}

TEST(entity_duplicated_ship_has_its_own_macro) {
    World w;
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 49));
    CHECK(std::filesystem::exists(w.root / "mod/assets/ship_b_macro.xml"));
    auto d = w.store().read(kind("ship"), "ship_b", 49);
    CHECK(d && d->summary.added);
    CHECK_EQ(d->macro, std::string("ship_b_macro"));
    CHECK(w.store().document("libraries/icons.xml")->select_node("//icon[@name='ship_ship_b_macro'][contains(@texture,'ship_a_macro.tga')]"));
    CHECK_EQ(d->values.at("hull").text, std::string("3100"));
    // its hull is its own, and its name stands in the macro as well
    w.save(w.store().edit(kind("ship"), "ship_b", {{"hull", val("9000")}}, 49));
    auto s = w.store();
    CHECK_EQ(s.read(kind("ship"), "ship_b", 49)->values.at("hull").text, std::string("9000"));
    CHECK_EQ(s.read(kind("ship"), "ship_a", 49)->values.at("hull").text, std::string("3100"));
    auto macro = s.document(d->macro_path)->select_node("//identification/@name").attribute();
    CHECK_EQ(std::string(macro.value()), s.read(kind("ship"), "ship_b", 49)->values.at("name").text);
    auto changes = s.project_changes(49);  // one line for all of it: no word of index and macro files
    CHECK_EQ(changes.size(), std::size_t(1));
    CHECK_EQ(changes.at(0).action, std::string("added"));
    w.save(s.remove(kind("ship"), "ship_b"));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/ship_b_macro.xml"));
    CHECK(!std::filesystem::exists(w.root / "mod/index/macros.xml"));
    CHECK(!std::filesystem::exists(w.root / "mod/libraries/icons.xml"));
}

TEST(entity_renaming_a_ship_renames_its_macro) {
    World w;
    w.save(w.store().edit(kind("ship"), "ship_a", {{"name", val("Falke")}}, 49));
    auto s = w.store();
    auto d = s.read(kind("ship"), "ship_a", 49);
    CHECK_EQ(s.readable(s.document(d->macro_path)->select_node("//identification/@name").attribute().value(), 49), std::string("Falke"));
    CHECK_EQ(s.project_changes(49).size(), std::size_t(1));  // told once
    w.save(s.edit(kind("ship"), "ship_a", {{"name", d->game_values.at("name")}}, 49));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/ship_a_macro.xml"));
}

TEST(entity_table_shows_all_of_a_kind) {
    World w;
    w.save(w.store().edit(kind("ship"), "ship_a", {{"hull", val("4000")}}, 49));
    auto s = w.store();
    auto t = s.table(kind("ship"), {"hull", "price_average"}, 49);
    CHECK_EQ(t.rows.size(), s.list(kind("ship"), 49).size());
    auto row = std::find_if(t.rows.begin(), t.rows.end(), [](auto& r) { return r.summary.id == "ship_a"; });
    CHECK_EQ(row->summary.name, std::string("Nova"));
    CHECK(row->summary.modified);  // by its macro alone
    CHECK_EQ(row->values.at(0).text + " " + row->game.at(0).text, std::string("4000 3100"));
    CHECK(!row->values.at(1).present);
    // the same as the form, references by name
    auto jobs = s.table(kind("job"), {}, 49);
    auto d = s.read(kind("job"), "patrol", 49);
    for (std::size_t i = 0; i < jobs.fields.size(); ++i) {
        CHECK(jobs.rows.at(0).values.at(i) == d->values.at(jobs.fields[i]->key));
        CHECK_EQ(jobs.rows.at(0).values.at(i).display, d->values.at(jobs.fields[i]->key).display);
    }
    CHECK_EQ(jobs.fields.at(0)->key + " " + jobs.rows.at(0).values.at(0).display, std::string("faction Argonen"));
    CHECK_THROWS(s.table(kind("ware"), {"production"}, 49));
    CHECK_THROWS(s.table(kind("ware"), {"nope"}, 49));
}

TEST(entity_edits_of_several_make_one_patch_per_file) {
    World w;
    const auto& ware = kind("ware");
    auto files = w.store().edit({{&ware, "cells", {{"price_average", val("20")}, {"name", val("Zellen")}}},
                         {&ware, "ice", {{"volume", val("8")}, {"name", val("Eisblock")}}},
                         {&kind("ship"), "ship_a", {{"hull", val("4000")}}},
                         {&kind("job"), "patrol", {{"quota_galaxy", val("9")}}}}, 49);
    CHECK_EQ(files.size(), std::size_t(5));  // wares, jobs, the ship's macro, two languages
    w.save(files);
    auto s = w.store();
    CHECK_EQ(s.read(ware, "cells", 49)->values.at("price_average").text, std::string("20"));
    CHECK_EQ(s.read(ware, "cells", 49)->summary.name, std::string("Zellen"));  // each a text of its own
    CHECK_EQ(s.read(ware, "ice", 49)->summary.name, std::string("Eisblock"));
    CHECK_EQ(s.read(ware, "ice", 49)->values.at("volume").text, std::string("8"));
    CHECK_EQ(s.read(kind("ship"), "ship_a", 49)->values.at("hull").text, std::string("4000"));
    CHECK_EQ(s.project_changes(49).size(), std::size_t(6));
    // an entity whose macro alone changes does not take another's changes of the shared file with it, in either order
    CHECK(s.edit({{&ware, "cells", {{"volume", val("3")}}}, {&kind("ship"), "ship_a", {{"hull", val("1")}}}}, 49).contains("libraries/wares.xml"));
    CHECK(s.edit({{&kind("ship"), "ship_a", {{"hull", val("1")}}}, {&ware, "cells", {{"volume", val("3")}}}}, 49).contains("libraries/wares.xml"));
    try {
        s.edit({{&ware, "cells", {{"volume", val("3")}}}, {&ware, "ice", {{"volume", val("many")}}}}, 49);
        CHECK(false);
    } catch (const x4::Error& e) {
        CHECK(std::string(e.what()).starts_with("Eisblock: "));
    }
}

TEST(entity_texts_keep_lines_and_codes) {
    World w;
    const std::string text = "Zeile eins (alt)\nZeile zwei \x1b#red#rot\x1b" "1";
    w.save(w.store().edit(kind("ware"), "cells", {{"name", val(text)}}, 49));
    auto s = w.store();
    CHECK_EQ(s.read(kind("ware"), "cells", 49)->values.at("name").display, text);
    std::string raw;
    for (auto p : s.document("t/0001-l049.xml")->document_element().children("page"))
        if (p.attribute("id").as_uint() >= 900000) raw = p.child("t").text().get();
    CHECK_EQ(raw, std::string(R"(Zeile eins \(alt\)\nZeile zwei \033#red#rot\033()1)"));  // ESC in octal, as in the game's files
}

TEST(sky_of_ones_own_is_copied_changed_and_removed) {
    World w;
    // a sky with a shell, a globe in its air, and a moon that hangs on the globe
    std::vector<x4::CatalogInput> in;
    auto add = [&](const std::string& path, std::string_view bytes) {
        const auto src = "src/s" + std::to_string(in.size());
        w.put(src, bytes);
        in.push_back({path, w.root / src});
    };
    auto view = [](const std::vector<std::uint8_t>& b) { return std::string_view(reinterpret_cast<const char*>(b.data()), b.size()); };
    const std::string at = "assets/environments/cluster/sky_01_data/";
    std::string parts;
    auto part = [&](const char* id, const char* name, const char* material, float half, const char* more, const char* offset) {
        x4::Bounds box;
        box.min = {-half, -half, -half}, box.max = {half, half, half};
        auto m = x4::box_mesh(box);
        m.normals.resize(m.positions.size(), 0.5f), m.uvs.resize(m.vertex_count() * 2, 0);
        m.groups = {{"", 0, static_cast<std::uint32_t>(m.indices.size())}};
        add(at + name + "-lod0.xmf", view(x4::hull_xmf(m, {material})));
        add(at + name + "-collision.xmf", view(x4::collision_xmf(m)));
        const auto size = std::to_string(half);
        parts += "<connection name='" + std::string(id) + "' tags='part'" + more + "><offset><position " + offset + "/></offset><parts><part name='" + name + "'><lods><lod index='0'><materials><material id='1' ref='" +
                 material + "'/></materials></lod></lods><size><max x='" + size + "' y='" + size + "' z='" + size + "'/><center x='0' y='0' z='0'/></size></part></parts></connection>";
    };
    part("C1", "shell", "p1.p1_env_bg", 1000, "", "x='0'");
    part("C2", "globe", "sky.globe", 100, "", "x='500' y='0' z='0'");
    part("C3", "air", "sky.air", 102, "", "x='500' y='0' z='0'");
    part("C4", "moon", "sky.moon", 10, " parent='globe'", "x='0' y='200' z='0'");
    part("C5", "dust", "sky.dust", 800, "", "x='0'");
    add("assets/environments/cluster/sky_01.xml", "<components><component name='sky_01' class='celestialbody'><source geometry='assets\\environments\\cluster\\sky_01_data'/>"
        "<layers><layer><lights><omni name='sun' r='255' g='255' b='255' intensity='1' lenseffect='sun_a'><offset><position x='1' y='2' z='3'/></offset></omni><star x='1'/><star x='2'/></lights></layer></layers>"
        "<connections><connection name='space' tags='celestialbody'/>" + parts + "</connections></component></components>");
    add("index/components.xml", "<index><entry name='sky_01' value='assets\\environments\\cluster\\sky_01'/></index>");
    add("libraries/material_library.xml", "<materiallibrary><collection name='p1'><material name='p1_env_bg' shader='p1_simple_unlit.fx' blendmode='NONE'><properties/></material></collection><collection name='sky'>"
        "<material name='globe' shader='p1_planet_gas.fx' blendmode='NONE'><properties/></material>"
        "<material name='moon' shader='p1_planet_moon.fx' blendmode='NONE'><properties/></material>"
        "<material name='air' shader='p1_planet_atmosphere_scattering.fx' blendmode='PLANET_ATMOSPHERE'><properties><property type='Float' name='fOuterRadius' value='102'/><property type='Float' name='fInnerRadius' value='100'/></properties></material>"
        "<material name='dust' shader='p1_stars.fx' blendmode='ADDITIVE'><properties><property type='Color' name='color_emissive' r='100' g='100' b='100' a='255' value='(color 100 100 100)'/></properties></material>"
        "</collection></materiallibrary>");
    auto spin = x4::ani_track("globe", "loop", 10);
    add("assets/environments/cluster/sky_01_data.ani", view(x4::write_ani({spin})));
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();

    auto put = [&](const x4::SkyFiles& f) { x4::write_sky(*w.base, w.root / "mod", f), w.reload(); };
    auto read = [&](const char* id) { return x4::read_sky(w.store(), x4::MaterialLibrary::load(*w.game), id); };
    auto find = [](const x4::Sky& s, std::string_view id) {
        for (auto& p : s.parts)
            if (p.id == id) return p;
        throw x4::Error("no part " + std::string(id));
    };
    auto near = [](float a, float b) { return std::abs(a - b) < 0.05f; };

    CHECK_THROWS(x4::copy_sky(w.store(), "sky_01", "No good", ""));
    // the game's own by a patch: a move brings no files, a look the meshes with a material of the mod's, and taking it back leaves nothing
    {
        const auto before = x4::read_index_file(*w.game, "assets/environments/cluster/sky_01.xml");
        x4::SkyChanges g;
        g.places["C2"] = {{{0, 0, 300}, {0, 0, 0, 1}}, 1};
        put(x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_01", g));
        CHECK(near(find(read("sky_01"), "C4").place.pos[2], 300) && !std::filesystem::exists(w.root / "mod/assets/environments/cluster/sky_own__sky_01_data"));
        auto listed = x4::list_skies(w.store());
        CHECK(std::any_of(listed.begin(), listed.end(), [](auto& x) { return x.id == "sky_01" && x.changed && !x.own; }));
        g = {};
        g.looks["C2"].hue = 90, g.removed = {"C5"}, g.no_stars = true;
        put(x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_01", g));
        const auto now = read("sky_01");
        CHECK(near(*find(now, "C2").look.hue, 90) && near(find(now, "C2").place.pos[2], 300) && now.stars == 0 && now.parts.size() == 4 && !now.own);
        CHECK_EQ(find(now, "C2").materials[0], std::string("sky_own__sky_01.c2"));
        CHECK(std::filesystem::exists(w.root / "mod/assets/environments/cluster/sky_own__sky_01_data/globe-lod0.xmf"));
        CHECK_THROWS(x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_01", [] { x4::SkyChanges x; x.removed = {"nothing"}; return x; }()));
        put(x4::remove_sky(w.store(), "sky_01"));
        CHECK(!std::filesystem::exists(w.root / "mod/assets") && !std::filesystem::exists(w.root / "mod/libraries/material_library.xml") && !std::filesystem::exists(w.root / "mod/.x4kit/skies"));
        CHECK_EQ(x4::to_string(*x4::read_index_file(*w.game, "assets/environments/cluster/sky_01.xml")), x4::to_string(*before));
    }
    put(x4::copy_sky(w.store(), "Cluster_01_macro", "mine", "Mine"));
    CHECK_THROWS(x4::copy_sky(w.store(), "sky_01", "mine", ""));
    auto s = read("sky_own_mine");
    CHECK(s.own && s.title == "Mine" && s.like == "Cluster_01_macro" && s.stars == 2);
    CHECK_EQ(s.parts.size(), std::size_t(5));
    CHECK(find(s, "C1").kind == x4::SkyKind::Background && find(s, "C2").kind == x4::SkyKind::Planet && find(s, "C3").kind == x4::SkyKind::Atmosphere);
    CHECK(find(s, "C3").group == "C2" && find(s, "C4").group == "C2" && find(s, "C4").parent == "C2");
    CHECK(near(find(s, "C4").place.pos[0], 500) && near(find(s, "C4").place.pos[1], 200));

    // the globe moves, and the moon with it; the air twice as large needs a material of its own
    x4::SkyChanges c;
    c.places["C2"] = {{{0, 0, 300}, {0, 0, 0, 1}}, 1};
    c.places["C3"] = {{{0, 0, 300}, {0, 0, 0, 1}}, 2};
    c.looks["C2"].hue = 90;
    c.looks["C3"].color = std::array<int, 3>{255, 170, 90};
    c.looks["C5"].hue = 60;
    c.lights["sun"] = {"sun", true, {255, 0, 0}, 3, {7, 8, 9}, "sun_b"};
    c.no_stars = true;
    put(x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_own_mine", c));
    s = read("sky_own_mine");
    CHECK(near(find(s, "C4").place.pos[1], 200) && near(find(s, "C4").place.pos[2], 300) && near(find(s, "C4").place.pos[0], 0));
    CHECK(near(find(s, "C3").radius, 204) && s.stars == 0 && s.lights[0] == c.lights["sun"]);
    CHECK_EQ(find(s, "C3").materials[0], std::string("sky_own_mine.c3"));
    const auto lib = x4::MaterialLibrary::load(*w.game);
    CHECK(near(lib.find("sky_own_mine.c3")->value("fouterradius", 0), 204) && near(lib.find("sky_own_mine.c3")->value("finnerradius", 0), 200));
    CHECK(near(*find(s, "C2").look.hue, 90));
    // full red would switch the air's colour off, and the shader of star clouds has no colours of its own
    CHECK(find(s, "C3").look.color == (std::array<int, 3>{254, 170, 90}));
    const auto* dust = lib.find("sky_own_mine.c5");
    CHECK(dust && dust->shader.starts_with("p1_complex_unlit") && near(dust->value("base_hue_shift", 0), 60) && dust->value("camera_fade_range_far_end", 0) > 1e9f);
    CHECK(near(*find(s, "C5").look.hue, 60) && find(s, "C5").look.color == (std::array<int, 3>{255, 255, 255}));
    auto mesh = [&](const char* file) { return x4::read_xmf(w.game->read(*w.game->find("extensions/my_mod/assets/environments/cluster/" + std::string(file))->base)); };
    const auto air = mesh("sky_own_mine_data/air-lod0.xmf");
    CHECK(near(x4::bounds(x4::xmf_mesh(air)).max[0], 204));
    CHECK_EQ(air.materials[0].name, std::string("sky_own_mine.c3"));

    // own things: a globe with a picture, and one taken over
    x4::SkyAddition a;
    a.kind = x4::SkyAddition::Kind::Planet, a.name = "Neu", a.radius = 50, a.picture = {'P', '6', '\n'};
    CHECK_THROWS(x4::add_to_sky(w.store(), lib, "sky_own_mine", a));  // no picture
    const std::array<int, 3> blue{10, 20, 30}, dark{10, 11, 12};
    a.picture = x4::write_png({2, 1, {255, 0, 0, 255, 0, 0, 255, 255}}), a.atmosphere = blue;
    put(x4::add_to_sky(w.store(), lib, "sky_own_mine", a));
    x4::SkyAddition more;
    more.from = "sky_01", more.parts = {"C4"};
    put(x4::add_to_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_own_mine", more));
    s = read("sky_own_mine");
    CHECK_EQ(s.parts.size(), std::size_t(8));
    CHECK(near(find(s, "C4_2").place.pos[0], 500) && find(s, "C4_2").parent.empty() && find(s, "C4_2").name == "moon_2");
    CHECK(find(s, "x4kit_atmosphere_neu_air").group == "x4kit_planet_neu" && find(s, "x4kit_atmosphere_neu_air").look.color == blue);

    // a copy of the own one stands on its own feet: with the pictures
    put(x4::copy_sky(w.store(), "sky_own_mine", "other", "Other"));
    put(x4::remove_sky(w.store(), "sky_own_mine"));
    CHECK(!w.store().index().components.resolve("sky_own_mine") && !std::filesystem::exists(w.root / "mod/assets/textures/sky_own_mine") &&
          !std::filesystem::exists(w.root / "mod/assets/environments/cluster/sky_own_mine_data") && !std::filesystem::exists(w.root / "mod/.x4kit/skies/sky_own_mine.json"));
    const auto after = x4::MaterialLibrary::load(*w.game);
    const auto* painted = after.find("sky_own_other.x4kit_planet_neu");
    CHECK(painted && !painted->map("diffuse_map").empty());
    CHECK(!after.find("sky_own_mine.c3"));

    // own shapes have their front where their normals point: clockwise, or the game would draw their far side
    x4::SkyAddition flat = a, all = a;
    flat.kind = x4::SkyAddition::Kind::Picture, flat.name = "Bild", all.kind = x4::SkyAddition::Kind::Backdrop, all.name = "Rundum";
    put(x4::add_to_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_own_other", flat));
    put(x4::add_to_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_own_other", all));
    for (const char* file : {"neu", "neu_air", "bild", "rundum"}) {
        const auto m = x4::xmf_mesh(mesh(("sky_own_other_data/" + std::string(file) + "-lod0.xmf").c_str()));
        std::size_t wrong = 0;
        for (std::size_t i = 0; i + 2 < m.indices.size(); i += 3) {
            const float *p = &m.positions[m.indices[i] * 3], *q = &m.positions[m.indices[i + 1] * 3], *r = &m.positions[m.indices[i + 2] * 3], *n = &m.normals[m.indices[i + 2] * 3];
            float along = 0;
            for (int k = 0; k < 3; ++k) {
                const int u = (k + 1) % 3, v = (k + 2) % 3;
                along += ((q[u] - p[u]) * (r[v] - p[v]) - (q[v] - p[v]) * (r[u] - p[u])) * n[k];
            }
            wrong += along >= 0;
        }
        CHECK(!m.indices.empty());
        CHECK_EQ(wrong, std::size_t(0));
    }

    // clusters of the mod show it, and lose the planets it loses
    auto made = x4::add_cluster(w.store(), {"Neuland", 0, 2 * x4::kClusterHeight, "sky_own_other", 1}, 49);
    w.save(made.files);
    CHECK_EQ(x4::sky_of(w.store(), made.id), std::string("sky_own_other"));
    w.save(x4::set_sky(w.store(), made.id, "Cluster_02_macro"));
    w.save(x4::set_sky(w.store(), made.id, "sky_own_other"));
    CHECK(read("sky_own_other").clusters.size() == 1 && read("sky_own_other").clusters[0] == made.id);
    CHECK_THROWS(x4::remove_sky(w.store(), "sky_own_other"));
    x4::SkyChanges gone;
    gone.removed = {"C2"};
    put(x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_own_other", gone));
    s = read("sky_own_other");
    CHECK_EQ(s.parts.size(), std::size_t(7));  // (the moon on it went too)
    CHECK(!std::filesystem::exists(w.root / "mod/assets/environments/cluster/sky_own_other_data/globe-lod0.xmf"));
    // on a cluster of the game: the sky it gave up is still there to choose, under its name
    w.save(x4::set_sky(w.store(), "Cluster_01_macro", "sky_own_other"));
    CHECK_EQ(x4::sky_of(w.store(), "Cluster_01_macro"), std::string("sky_own_other"));
    CHECK(read("sky_01").clusters.empty() && read("sky_01").of == std::vector<std::string>{"Cluster_01_macro"});
    CHECK_THROWS(x4::remove_sky(w.store(), "sky_own_other"));
    w.save(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_01_macro"));
    CHECK_EQ(read("sky_01").clusters.size(), std::size_t(1));
    w.save(x4::remove_place(w.store(), made.id));
    put(x4::remove_sky(w.store(), "sky_own_other"));
    std::size_t files = 0;
    for (auto& e : std::filesystem::recursive_directory_iterator(w.root / "mod")) files += e.is_regular_file() && e.path().filename() != "content.xml";
    CHECK_EQ(files, std::size_t(0));

    // the page's words
    const auto j = nlohmann::json::parse(R"({"title":"T","places":{"C2":{"at":[1,2,3],"turn":[0,0,0,2]}},"looks":{"C2":{"color":"#0a0B0c"}},"lights":{"sun":{"intensity":5}}})");
    const auto parsed = x4::sky_changes(j, read("sky_01"));
    CHECK(parsed.places.at("C2").place.rot[3] == 1 && parsed.looks.at("C2").color == dark && parsed.lights.at("sun").intensity == 5 && parsed.lights.at("sun").lens == "sun_a");
    for (auto* bad : {R"({"places":{"C2":{"at":[1,2]}}})", R"({"places":{"C2":{"turn":[0,0,0,0]}}})", R"({"looks":{"C2":{"color":"red"}}})", R"({"lights":{"none":{}}})"})
        CHECK_THROWS(x4::sky_changes(nlohmann::json::parse(bad), read("sky_01")));
}

TEST(map_new_cluster_with_gate_and_back) {
    World w;
    auto read = [&] {
        auto s = w.store();
        return x4::load_map(s.index(), [&](const std::string& p) { return s.document(p); }, [&](std::string_view raw) { return s.readable(raw, 49); });
    };
    x4::NewCluster want{"Neuland", 0, 2 * x4::kClusterHeight, "Cluster_01_macro", 1.5};
    auto made = x4::add_cluster(w.store(), want, 49);
    w.save(made.files);
    auto m = read();
    CHECK_EQ(m.clusters.size(), std::size_t(3));
    CHECK_EQ(m.clusters[2].macro, made.id);
    CHECK_EQ(m.clusters[2].name, std::string("Neuland"));
    CHECK_EQ(m.clusters[2].sectors.at(0).name, std::string("Neuland"));
    CHECK(m.clusters[2].sectors[0].sunlight == 1.5);
    CHECK_THROWS(x4::add_cluster(w.store(), want, 49));  // the cell is taken
    want.x = 1000;
    CHECK_THROWS(x4::add_cluster(w.store(), want, 49));  // off the grid

    // another sky later on, and only for the mod's own
    CHECK_EQ(x4::sky_of(w.store(), made.id), std::string("Cluster_01_macro"));
    w.save(x4::set_sky(w.store(), made.id, "Cluster_02_macro"));
    CHECK_EQ(x4::sky_of(w.store(), made.id), std::string("Cluster_02_macro"));
    auto of_sky = [&](const char* what) {
        auto s = w.store();
        return s.document("libraries/mapdefaults.xml")->select_nodes(("/defaults/dataset[@macro='" + made.id + "']/properties/" + what).c_str()).size();
    };
    CHECK(of_sky("system/planets/planet[@part='p2']") == 1 && of_sky("sounds/music[@ref='m2']") == 1 && of_sky("identification/@name") == 1);
    // a cluster of the game, too: told as its sky, and its own comes back to the letter
    {
        const auto files = [&] {
            std::size_t n = 0;
            for (auto& e : std::filesystem::recursive_directory_iterator(w.root / "mod")) n += e.is_regular_file();
            return n;
        };
        const auto before = files();
        const auto told = [&] {
            std::vector<x4::ProjectChange> out;
            for (auto& c : w.store().project_changes(49))
                if (c.kind == "cluster" && c.field == "sky") out.push_back(c);
            return out;
        };
        CHECK(told().empty() && !x4::sky_changed(w.store(), "Cluster_01_macro"));
        CHECK_EQ(x4::sky_of(w.store(), "Cluster_02_macro"), std::string("Cluster_02_macro"));
        w.save(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_02_macro"));
        CHECK_EQ(x4::sky_of(w.store(), "Cluster_01_macro"), std::string("Cluster_02_macro"));
        CHECK(told().size() == 1 && told()[0].id == "Cluster_01_macro" && x4::sky_changed(w.store(), "Cluster_01_macro"));
        CHECK_EQ(w.store().document("libraries/mapdefaults.xml")->select_nodes("/defaults/dataset[@macro='Cluster_01_macro']/properties/system/planets/planet[@part='p2']").size(), std::size_t(0));
        CHECK_EQ(w.store().document("libraries/mapdefaults.xml")->select_nodes("/defaults/dataset[@macro='Cluster_01_macro']/properties/sounds").size(), std::size_t(0));  // (its planets and music stay)
        for (auto& c : w.store().project_changes(49)) CHECK(!c.kind.empty() || c.path.ends_with("galaxy.xml"));  // (the new cluster's)
        w.save(x4::set_sky(w.store(), "Cluster_02_macro", "Cluster_01_macro"));
        CHECK_EQ(told().size(), std::size_t(2));
        w.save(x4::set_sky(w.store(), "Cluster_02_macro", "Cluster_02_macro"));
        w.save(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_01_macro"));
        CHECK(told().empty() && !x4::sky_changed(w.store(), "Cluster_02_macro"));
        CHECK_EQ(files(), before);  // (no patch of clusters.xml is left)
        CHECK_THROWS(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_99_macro"));
    }
    w.save(x4::set_sky(w.store(), made.id, "Cluster_01_macro"));
    CHECK(of_sky("system") == 0 && of_sky("sounds") == 0);
    CHECK_EQ(read().clusters[2].name, std::string("Neuland"));

    const auto sector = m.clusters[2].sectors[0].macro;
    auto gate = x4::add_gate(w.store(), sector, "Cluster_01_Sector001_macro");
    w.save(gate.files);
    m = read();
    CHECK_EQ(m.links.size(), std::size_t(2));
    CHECK_EQ(m.links[1].from, sector);
    CHECK_EQ(m.notes.size(), std::size_t(1));  // only the broken gate of the test data
    CHECK_THROWS(x4::add_gate(w.store(), "Cluster_01_Sector001_macro", sector));  // joined already
    w.save(x4::add_region(w.store(), sector, "rocks").files);
    CHECK_EQ(read().clusters[2].sectors[0].resources.size(), std::size_t(1));

    // told as cluster, sector and gate: no word of zones, index and defaults
    std::multiset<std::string> kinds;
    for (auto& c : w.store().project_changes(49)) kinds.insert(c.kind + " " + c.action);
    CHECK_EQ(kinds.count("cluster added"), std::size_t(1));
    CHECK_EQ(kinds.count("gate added"), std::size_t(1));
    CHECK_EQ(kinds.size(), std::size_t(2));

    w.save(x4::remove_place(w.store(), made.id));
    m = read();
    CHECK_EQ(m.clusters.size(), std::size_t(2));
    CHECK_EQ(m.links.size(), std::size_t(1));
    CHECK(w.store().project_changes(49).empty());
    std::size_t left = 0;
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod"))
        if (f.is_regular_file()) ++left;
    CHECK_EQ(left, std::size_t(1));  // content.xml
}

TEST(map_a_place_as_a_template) {
    World w;
    const std::string at = "ext/hh/", maps = at + "maps/xu_ep2_universe/";
    w.put(at + "content.xml", "<content id='hh' name='Two sectors' enabled='1'/>");
    w.put(maps + "galaxy.xml", "<diff><add sel=\"/macros/macro[@name='XU_EP2_universe_macro']/connections\"><connection name='Cluster_80_connection' ref='clusters'><offset><position x='30000000' y='0' z='0'/></offset>"
                               "<macro ref='Cluster_80_macro' connection='galaxy'/></connection></add></diff>");
    auto end = [](const char* kind, const char* sector, const char* zone) {
        return "<connection ref='" + std::string(kind) + "'><macro ref='" + zone + "_macro' path='../../Cluster_80_" + sector + "_connection/" + zone + "_connection' connection='x'/></connection>";
    };
    w.put(maps + "clusters.xml", "<diff><add sel='/macros'><macro name='Cluster_80_macro' class='cluster'><component ref='standardcluster'/><connections>"
                                 "<connection name='Cluster_80_Sector001_connection' ref='sectors'><macro ref='Cluster_80_Sector001_macro' connection='cluster'/></connection>"
                                 "<connection name='Cluster_80_Sector002_connection' ref='sectors'><offset><position x='5000' y='7' z='6000'/></offset><macro ref='Cluster_80_Sector002_macro' connection='cluster'/></connection>"
                                 "<connection name='C80_near' ref='regions'><macro name='C80_near_macro'><properties><region ref='rocks'/></properties></macro></connection>"
                                 "<connection name='C80_far' ref='regions'><offset><position x='5100' y='3' z='6200'/></offset><macro name='C80_far_macro'><properties><region ref='rocks'/></properties></macro></connection>"
                                 "<connection name='SuperHighway001_Cluster_80_connection' ref='sechighways'><macro ref='SuperHighway001_Cluster_80_macro' connection='cluster'><connections>" +
                                     end("entrypoint", "Sector001", "tzoneCluster_80_Sector001") + end("exitpoint", "Sector002", "tzoneCluster_80_Sector002") +
                                     "</connections></macro></connection></connections></macro></add></diff>");
    std::string parts = "<diff><add sel='/macros'><macro name='SuperHighway001_Cluster_80_macro' class='highway'/><macro name='Highway01_Cluster_80_Sector002_macro' class='highway'/>", index = "<diff><add sel='/index'>";
    for (std::string s : {"Cluster_80_Sector001", "Cluster_80_Sector002"}) {
        parts += "<macro name='" + s + "_macro' class='sector'><connections>";
        for (std::string z : {"Zone001_", "tzone"}) parts += "<connection name='" + z + s + "_connection' ref='zones'><macro ref='" + z + s + "_macro' connection='sector'/></connection>";
        if (s.ends_with("2"))
            parts += "<connection name='Highway01_" + s + "_connection' ref='zonehighways'><macro ref='Highway01_" + s + "_macro' connection='sector'><connections><connection ref='entrypoint'>"
                     "<macro path='../../Zone001_" + s + "_connection' connection='y'/></connection></connections></macro></connection>";
        parts += "</connections></macro><macro name='Zone001_" + s + "_macro' class='zone'><connections><connection name='g80' ref='gates'><macro ref='gate_macro'/></connection><connection name='rock' ref='asteroids'>"
                 "<macro ref='rock_macro'/></connection></connections></macro><macro name='tzone" + s + "_macro' class='zone'><connections><connection ref='SHCon5_gate'/></connections></macro>";
    }
    w.put(maps + "zones.xml", parts + "</add></diff>");
    for (const char* m : {"SuperHighway001_Cluster_80", "Highway01_Cluster_80_Sector002", "Cluster_80_Sector001", "Cluster_80_Sector002", "Zone001_Cluster_80_Sector001", "Zone001_Cluster_80_Sector002", "tzoneCluster_80_Sector001", "tzoneCluster_80_Sector002"})
        index += "<entry name='" + std::string(m) + "_macro' value='maps\\xu_ep2_universe\\zones'/>";
    w.put(at + "index/macros.xml", index + "</add></diff>");
    w.put(at + "libraries/mapdefaults.xml", "<diff><add sel='/defaults'><dataset macro='Cluster_80_macro'><properties><identification name='Two' description='Old story'/><area economy='0.9'/></properties></dataset>"
                                            "<dataset macro='Cluster_80_Sector002_macro'><properties><identification name='Second' description='Old story'/><resourceareas><resourcearea ref='sphere_small_ice_low_fast' amount='3'/></resourceareas>"
                                            "<area sunlight='0.7' tags='anarchy'/></properties></dataset></add></diff>");
    w.put(at + "libraries/god.xml", "<diff><add sel='/god/stations'><station id='mill' owner='argon'><location class='zone' macro='zone001_cluster_80_sector002_macro' matchextension='false'/><station><select tags='[factory]'/></station></station>"
                                    "<station id='mill2' owner='argon'><location class='sector' macro='cluster_80_sector001_macro'/><station><select tags='[factory]'/></station></station>"
                                    "<station id='palace' owner='argon'><location class='sector' macro='cluster_80_sector002_macro'/><station constructionplan='palace'/></station>"
                                    "<station id='later' owner='argon' startactive='false'><location class='sector' macro='cluster_80_sector002_macro'/><station><select tags='[factory]'/></station></station></add></diff>");
    w.put(at + "libraries/jobs.xml", "<diff><add sel='/jobs'><job id='guard'><location class='sector' macro='cluster_80_sector002_macro'/><orders><order order='Patrol'><param name='at' value='macro.cluster_80_sector002_macro'/></order></orders></job>"
                                     "<job id='roam'><location class='cluster' macro='cluster_80_macro'/></job><job id='guard_later' startactive='false'><location class='sector' macro='cluster_80_sector002_macro'/></job></add></diff>");
    w.reload();
    auto read = [&] {
        auto s = w.store();
        return x4::load_map(s.index(), [&](const std::string& p) { return s.document(p); }, [&](std::string_view raw) { return s.readable(raw, 49); });
    };
    const auto before = read();
    const auto t = x4::place_template(w.store(), "Cluster_80_macro", 49);
    CHECK(t.sectors == 2 && t.regions == 2 && t.areas == 3 && t.stations.size() == 2 && t.once.size() == 2 && t.jobs.size() == 2);
    CHECK_EQ(x4::place_template(w.store(), "cluster_80_sector001_macro", 49).stations.size(), std::size_t(1));

    x4::CopyPlace want{"Neuland", -15'000'000, x4::kClusterHeight};
    want.stations = want.jobs = true;
    const auto made = x4::copy_place(w.store(), "Cluster_80_macro", want, 49);
    w.save(made.files);
    auto m = read();
    CHECK_EQ(m.clusters.size(), before.clusters.size() + 1);
    CHECK_EQ(m.notes.size(), before.notes.size());
    const auto& c = m.clusters.back();
    CHECK(c.macro == made.id && c.name == "Neuland" && c.sectors.size() == 2 && c.sectors[0].macro == made.sector);
    CHECK(c.sectors[0].name == "Neuland I" && c.sectors[1].name == "Neuland II" && c.sectors[1].sunlight == 0.7 && c.sectors[1].economy == 0.9);
    CHECK(c.sectors[0].stations.size() == 1 && c.sectors[1].stations.size() == 1 && c.sectors[1].resources.size() == 2);
    CHECK_EQ(m.links.size(), before.links.size() + 1);  // (its superhighway, and no gate)
    CHECK(std::any_of(m.links.begin(), m.links.end(), [&](auto& l) { return l.highway && l.from == c.sectors[0].macro && l.to == c.sectors[1].macro; }));
    // nothing in the project's own files names the original any more
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod/maps")) {
        if (!f.is_regular_file() || f.path().filename() == "galaxy.xml") continue;
        std::ifstream in(f.path());
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        CHECK(text.find("luster_80") == std::string::npos && text.find("g80") == std::string::npos && text.find("Old story") == std::string::npos);
    }
    auto count = [&](const char* file, const std::string& path) { return w.store().document(file)->select_nodes(path.c_str()).size(); };
    const std::string base = made.id.substr(0, made.id.size() - 6), second = c.sectors[1].macro;
    CHECK_EQ(count("libraries/jobs.xml", "//job[location/@macro='" + second + "' and orders/order/param/@value='macro." + second + "']"), std::size_t(1));
    CHECK_EQ(count("libraries/god.xml", "//station[location/@macro='Zone001_" + base + "_Sector002_macro' and not(location/@matchextension)]"), std::size_t(1));
    CHECK_EQ(count("libraries/god.xml", "//station[@id='palace' or @id='later']"), std::size_t(2));  // (one of a kind stays one)
    CHECK_EQ(count("libraries/mapdefaults.xml", "//dataset[@macro='" + second + "']/properties[area/@tags='anarchy' and not(identification/@description)]"), std::size_t(1));

    // one sector goes: with it its jobs, stations and the superhighway with the end in the other
    w.save(x4::remove_place(w.store(), second));
    m = read();
    CHECK(m.clusters.back().sectors.size() == 1 && m.links.size() == before.links.size());
    CHECK_EQ(count("libraries/jobs.xml", "//job[@id='guard_" + x4::normalize_path(base) + "']"), std::size_t(0));
    CHECK(!w.store().index().macros.resolve("tzone" + base + "_Sector001_macro") && !w.store().index().macros.resolve("SuperHighway001_" + base + "_macro"));
    w.save(x4::remove_place(w.store(), made.id));
    std::size_t left = 0;
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod")) left += f.is_regular_file();
    CHECK_EQ(left, std::size_t(1));  // content.xml

    // a sector alone, bare: in the middle of a cluster of its own, its region beside it, no dead end of a superhighway
    want = {"Allein", -15'000'000, x4::kClusterHeight, "Cluster_02_macro"};
    want.conditions = false;
    const auto one = x4::copy_place(w.store(), "Cluster_80_Sector002_macro", want, 49);
    w.save(one.files);
    m = read();
    CHECK(m.clusters.back().sectors.size() == 1 && m.clusters.back().sectors[0].x == 0 && m.clusters.back().sectors[0].name == "Allein" && one.sector.ends_with("_Sector001_macro"));
    CHECK(m.clusters.back().sectors[0].sunlight == 1 && m.clusters.back().sectors[0].stations.empty() && m.clusters.back().sectors[0].resources.size() == 2);
    CHECK_EQ(x4::sky_of(w.store(), one.id), std::string("Cluster_02_macro"));
    const auto made_in = w.store().index().macros.resolve(one.id);
    CHECK_EQ(w.store().document(made_in->path)->select_nodes("//connection[@ref='regions']/offset/position[@x='100' and @y='3' and @z='200']").size(), std::size_t(1));
    CHECK(!w.store().index().macros.resolve("tzone" + one.sector) && w.store().index().macros.resolve("Zone001_" + one.sector));
    CHECK_THROWS(x4::copy_place(w.store(), "Cluster_80_macro", want, 49));  // the cell is taken
    CHECK_THROWS(x4::copy_place(w.store(), "Zone_A_macro", {"X", 0, 2 * x4::kClusterHeight}, 49));
}

TEST(map_clusters_as_one_star_system) {
    World w;
    auto count = [&](const char* file, const std::string& what) { return w.store().document(std::string(file))->select_nodes(what.c_str()).size(); };
    auto systems = [&] {
        std::map<std::string, int> out;
        auto s = w.store();
        const auto m = x4::load_map(s.index(), [&](const std::string& p) { return s.document(p); }, [&](std::string_view raw) { return s.readable(raw, 49); });
        for (auto& c : m.clusters) out[c.macro] = c.system;
        return out;
    };
    const auto own = x4::add_cluster(w.store(), {"Neuland", 0, 2 * x4::kClusterHeight, "Cluster_01_macro", 1.5}, 49);
    w.save(own.files);
    w.save(x4::add_gate(w.store(), own.sector.empty() ? own.id.substr(0, own.id.size() - 6) + "_Sector001_macro" : own.sector, "Cluster_01_Sector001_macro").files);
    auto gates = [&](const char* kind) {
        auto s = w.store();
        std::size_t n = 0;
        for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod/maps")) {
            pugi::xml_document d;
            if (f.is_regular_file() && d.load_file(f.path().c_str())) n += d.select_nodes(("//macro[@ref='props_gates_" + std::string(kind) + "_macro']").c_str()).size();
        }
        return n;
    };
    CHECK_EQ(gates("anc_gate"), std::size_t(2));

    // the other one starts the system; the one that joins takes its name, and the gates between are accelerators
    w.save(x4::set_system(w.store(), own.id, "Cluster_01_macro"));
    auto now = systems();
    CHECK(now[own.id] > 0 && now[own.id] == now["Cluster_01_macro"] && now["Cluster_02_macro"] == 0);
    CHECK_EQ(gates("anc_gate"), std::size_t(0));
    CHECK_EQ(gates("orb_accelerator_01"), std::size_t(2));
    CHECK_EQ(w.store().read(kind("cluster"), own.id, 49)->summary.name, w.store().read(kind("cluster"), "Cluster_01_macro", 49)->summary.name);
    CHECK_THROWS(x4::set_system(w.store(), own.id, "Cluster_01_macro"));  // it is in there
    CHECK_THROWS(x4::set_system(w.store(), own.id, own.id));
    CHECK_THROWS(x4::set_system(w.store(), "Cluster_77_macro", "Cluster_01_macro"));

    // a third one of the game, without a name of its own in its defaults, goes in and out without a trace
    w.save(x4::set_system(w.store(), "Cluster_02_macro", own.id));
    CHECK_EQ(systems()["Cluster_02_macro"], now[own.id]);
    w.save(x4::set_system(w.store(), "Cluster_02_macro", ""));
    CHECK_EQ(systems()["Cluster_02_macro"], 0);
    CHECK_EQ(count("libraries/mapdefaults.xml", "/defaults/dataset[@macro='Cluster_02_macro']/properties/identification[@system or @name]"), std::size_t(0));

    // a gate built inside a system is an accelerator at once; out of it, all are gates again
    w.save(x4::remove_gate(w.store(), w.store().document("maps/xu_ep2_universe/galaxy.xml")->select_node("//connection[@ref='destination'][last()]").node().attribute("name").value()));
    CHECK_EQ(gates("orb_accelerator_01"), std::size_t(0));
    w.save(x4::add_gate(w.store(), own.id.substr(0, own.id.size() - 6) + "_Sector001_macro", "Cluster_01_Sector001_macro").files);
    CHECK_EQ(gates("orb_accelerator_01"), std::size_t(2));
    w.save(x4::set_system(w.store(), own.id, ""));
    CHECK_EQ(gates("anc_gate"), std::size_t(2));
    CHECK_EQ(systems()["Cluster_01_macro"], 0);  // (left alone: no system any more)
    CHECK(x4::set_system(w.store(), own.id, "").empty());

    // a cluster of the game that joined tells it in the list of changes, and goes back with its name and gates
    const auto far = own.id.substr(0, own.id.size() - 6) + "_Sector001_macro";
    w.save(x4::add_gate(w.store(), far, "Cluster_02_Sector001_macro").files);
    w.save(x4::set_system(w.store(), "Cluster_02_macro", own.id));
    CHECK_EQ(gates("anc_gate"), std::size_t(2));
    CHECK_EQ(gates("orb_accelerator_01"), std::size_t(2));  // gates and accelerators in one sector, each by where it leads
    std::map<std::string, bool> ways;
    const auto plan = x4::sector_plan(w.store(), far, 49);
    for (auto& s : plan.spots) ways[s.to] = s.accelerator;
    CHECK_EQ(ways.size(), std::size_t(2));
    CHECK(plan.in_system == std::vector<std::string>{"Cluster_02_Sector001_macro"} && plan.beside == std::vector<std::string>{far});
    CHECK(x4::system_changed(w.store(), "Cluster_02_macro") && !x4::system_changed(w.store(), "Cluster_01_macro"));
    int told = 0;
    for (auto& c : w.store().project_changes(49)) told += c.id == "Cluster_02_macro" && c.field == "system" && c.before.empty() && c.after == "Neuland";
    CHECK_EQ(told, 1);
    w.save(x4::reset_system(w.store(), "Cluster_02_macro"));
    CHECK(systems()["Cluster_02_macro"] == 0 && systems()[own.id] == 0);
    CHECK_EQ(gates("anc_gate"), std::size_t(4));
    CHECK_EQ(count("libraries/mapdefaults.xml", "/defaults/dataset[@macro='Cluster_02_macro']/properties/identification"), std::size_t(0));

    // the mod's cluster goes: none of the game's stays behind in its system
    w.save(x4::set_system(w.store(), "Cluster_02_macro", own.id));
    w.save(x4::remove_place(w.store(), own.id));
    CHECK_EQ(systems()["Cluster_02_macro"], 0);
    CHECK(!x4::system_changed(w.store(), "Cluster_02_macro"));
}

TEST(map_superhighways_of_a_cluster) {
    World w;
    const auto own = x4::add_cluster(w.store(), {"Neuland", 0, 2 * x4::kClusterHeight, "Cluster_01_macro", 1.5}, 49);
    w.save(own.files);
    const auto first = own.sector;
    w.save(x4::add_sector(w.store(), {.cluster = own.id, .name = "Zwei"}, 49).files);
    auto plan = [&] { return x4::cluster_plan(w.store(), own.id, 49); };
    CHECK(plan().sectors.size() == 2 && plan().ways.empty());

    // a new sector comes with one, to the nearest; both ends lie in the sectors, one for each direction
    const auto third = x4::add_sector(w.store(), {.cluster = own.id, .name = "Drei", .highway = true}, 49);
    w.save(third.files);
    CHECK_EQ(plan().ways.size(), std::size_t(1));
    auto way = plan().ways.front();
    CHECK(way.own && way.straight && way.course.size() >= 2 && (way.from == third.sector || way.to == third.sector));
    auto ends = [&](const std::string& sector) {
        std::vector<x4::SectorPlan::Spot> out;
        for (auto& s : x4::sector_plan(w.store(), sector, 49).spots)
            if (s.kind == "highway") out.push_back(s);
        return out;
    };
    const std::string near = way.from == third.sector ? way.to : way.from, other = near == first ? plan().sectors[1].macro : first;
    CHECK(!ends(near).empty() && !ends(third.sector).empty() && ends(other).empty());
    CHECK_THROWS(x4::add_way(w.store(), near, third.sector));             // they are joined
    CHECK_THROWS(x4::add_way(w.store(), near, near));
    CHECK_THROWS(x4::add_way(w.store(), near, "Cluster_01_Sector001_macro"));  // another cluster
    CHECK_THROWS(x4::add_gate(w.store(), near, third.sector));

    // bent by hand and straight again
    x4::WayPoint a = way.course.front(), b = way.course.back(), middle;
    middle.x = (a.x + b.x) / 2 + 7'000'000, middle.z = (a.z + b.z) / 2;
    w.save(x4::arrange_ways(w.store(), own.id, {{.id = way.id, .way = std::vector<x4::WayPoint>{a, middle, b}}}));
    way = plan().ways.front();
    CHECK(!way.straight && way.course.size() == 3 && std::abs(way.course[1].x - middle.x) < 10'000);
    CHECK_THROWS(x4::arrange_ways(w.store(), own.id, {{.id = "nothing", .gone = true}}));
    w.save(x4::arrange_ways(w.store(), own.id, {{.id = way.id, .way = std::vector<x4::WayPoint>{}}}));
    CHECK(plan().ways.front().straight);

    // led elsewhere from its sector: the own end stays
    std::vector<x4::SpotPlace> spots;
    for (auto& s : x4::sector_plan(w.store(), third.sector, 49).spots)
        spots.push_back({.kind = s.kind, .id = s.id, .x = s.x, .y = s.y, .z = s.z, .lead = s.kind == "highway" ? other : ""});
    const double x = ends(third.sector).front().x;
    w.save(x4::arrange_spots(w.store(), third.sector, spots));
    way = plan().ways.front();
    CHECK(plan().ways.size() == 1 && (way.from == other || way.to == other) && ends(near).empty() && ends(third.sector).front().x == x);

    // it goes with both directions, and nothing of it stays; so with its sector, and with the cluster
    w.save(x4::arrange_ways(w.store(), own.id, {{.id = way.id, .gone = true}}));
    CHECK(plan().ways.empty() && ends(third.sector).empty() && ends(other).empty());
    w.save(x4::add_way(w.store(), first, third.sector).files);
    CHECK_EQ(plan().ways.size(), std::size_t(1));
    w.save(x4::remove_place(w.store(), third.sector));
    CHECK(plan().ways.empty() && ends(first).empty());
    w.save(x4::add_way(w.store(), plan().sectors[0].macro, plan().sectors[1].macro).files);
    w.save(x4::remove_place(w.store(), own.id));
    std::size_t left = 0;
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod")) left += f.is_regular_file();
    CHECK_EQ(left, std::size_t(1));  // content.xml
}

TEST(map_gates_lead_elsewhere_and_keep_a_chosen_model) {
    World w;
    w.put("ext/gg/content.xml", "<content id='gg' name='Gates' enabled='1'/>");
    for (std::string f : {"a", "b"}) w.put("ext/gg/gates/" + f + ".xml", "<macros/>");
    w.put("ext/gg/index/macros.xml", "<diff><add sel='/index'><entry name='props_gates_anc_gate_macro' value='extensions\\gg\\gates\\a'/><entry name='props_gates_orb_accelerator_01_macro' value='extensions\\gg\\gates\\b'/></add></diff>");
    w.reload();
    const auto own = x4::add_cluster(w.store(), {"Neuland", 0, 2 * x4::kClusterHeight, "Cluster_01_macro", 1.5}, 49);
    w.save(own.files);
    const std::string here = "Cluster_01_Sector001_macro";
    w.save(x4::add_gate(w.store(), own.sector, here).files);
    auto gate = [&](const std::string& sector, const std::string& to) {
        for (auto& s : x4::sector_plan(w.store(), sector, 49).spots)
            if (s.kind == "gate" && s.to == to) return s;
        return x4::SectorPlan::Spot{};
    };
    auto arrange = [&](const std::string& sector, const std::string& id, auto change) {
        std::vector<x4::SpotPlace> spots;
        for (auto& s : x4::sector_plan(w.store(), sector, 49).spots) {
            spots.push_back({.kind = s.kind, .id = s.id, .x = s.x, .y = s.y, .z = s.z});
            if (s.id == id) change(spots.back());
        }
        w.save(x4::arrange_spots(w.store(), sector, spots));
    };
    const std::string note = (w.root / "mod/.x4kit/gates.xml").string(), accelerator = "props_gates_orb_accelerator_01_macro", plain = "props_gates_anc_gate_macro";
    auto g = gate(own.sector, here);
    CHECK(!g.id.empty() && g.model == plain && !g.chosen);

    // chosen by hand it stays through a change of the systems, the other end follows it; automatic again, it fits
    arrange(own.sector, g.id, [&](x4::SpotPlace& p) { p.model = plain; });
    CHECK(gate(own.sector, here).chosen && std::filesystem::exists(note));
    w.save(x4::set_system(w.store(), own.id, "Cluster_01_macro"));
    CHECK_EQ(gate(own.sector, here).model, plain);
    CHECK(x4::gates_that_look_like(w.store(), "props_gates_anc_gate_MACRO", 49).size() >= 1 && x4::gates_that_look_like(w.store(), "other_macro", 49).empty());
    CHECK_EQ(gate(here, own.sector).model, accelerator);
    arrange(own.sector, g.id, [&](x4::SpotPlace& p) { p.model = ""; });
    CHECK(gate(own.sector, here).model == accelerator && !gate(own.sector, here).chosen);
    CHECK(!std::filesystem::exists(note));
    CHECK_THROWS(arrange(own.sector, g.id, [&](x4::SpotPlace& p) { p.model = "ship_x_macro"; }));

    // the note is X4Kit's own: no change of the mod
    arrange(own.sector, g.id, [&](x4::SpotPlace& p) { p.model = plain; });
    for (auto& c : w.store().project_changes(49)) CHECK(c.id.find(".x4kit") == std::string::npos);

    // to another sector: the own end stays, the old other end is gone, and out of the system it is a gate
    g = gate(own.sector, here);
    arrange(own.sector, g.id, [&](x4::SpotPlace& p) { p.lead = "Cluster_02_Sector001_macro"; p.model = ""; });
    CHECK(gate(own.sector, here).id.empty() && gate(here, own.sector).id.empty());
    const auto led = gate(own.sector, "Cluster_02_Sector001_macro");
    CHECK(led.x == g.x && led.z == g.z && led.model == plain && !gate("Cluster_02_Sector001_macro", own.sector).id.empty());
    CHECK_THROWS(arrange(own.sector, led.id, [&](x4::SpotPlace& p) { p.lead = own.sector; }));
    w.save(x4::set_system(w.store(), own.id, ""));
    w.save(x4::remove_place(w.store(), own.id));
    std::size_t left = 0;
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod")) left += f.is_regular_file();
    CHECK_EQ(left, std::size_t(1));  // content.xml
}

TEST(map_regions_and_the_games_gates) {
    World w;
    auto s = w.store();
    CHECK_THROWS(x4::remove_place(s, "Cluster_01_macro"));  // the game's own
    CHECK_THROWS(x4::add_gate(s, "Cluster_01_Sector001_macro", "Cluster_02_Sector001_macro"));
    auto own = x4::own_region(s, "Cluster_01_macro", "R", 49);
    w.save(own.files);
    auto r = w.store().read(kind("region"), own.id, 49);
    CHECK(r && r->summary.added);
    CHECK_EQ(r->summary.name, std::string("Eis"));  // named by what is there
    w.save(x4::remove_gate(w.store(), "Gate"));
    CHECK(!w.store().read(kind("gate"), "Gate", 49));
    w.save(w.store().put_back(kind("gate"), "Gate"));
    CHECK(w.store().read(kind("gate"), "Gate", 49).has_value());
    CHECK(!std::filesystem::exists(w.root / "mod/maps/xu_ep2_universe/galaxy.xml"));
}

TEST(map_gates_and_stations_of_a_sector_by_hand) {
    World w;
    w.put("mod/libraries/god.xml", "<diff><add sel='/god/stations'><station id='near' race='argon' owner='argon' type='factory'><quotas><quota galaxy='9'/></quotas><location class='zone' macro='zone_a_macro'/>"
                                   "<position x='5' y='1' z='6' yaw='90'/><station><select faction='argon' tags='[wharf]'/></station></station></add></diff>");
    w.reload();
    const std::string sector = "Cluster_01_Sector001_macro";
    auto spots = [&] {
        std::vector<x4::SpotPlace> out;
        for (auto& s : x4::sector_plan(w.store(), sector, 49).spots) out.push_back({s.kind, s.id, {}, s.x, s.y, s.z});
        return out;
    };
    auto all = spots();
    CHECK_EQ(all.size(), std::size_t(2));  // ('a' has no fixed place)
    CHECK_EQ(all[0].id, std::string("z/g"));
    const auto plan = x4::sector_plan(w.store(), sector, 49);
    CHECK(plan.loose == 1 && plan.designs.size() == 1 && plan.designs[0].type == "wharf" && plan.spots[0].link == "Gate" && !plan.spots[0].own && plan.spots[1].own);
    all[0].x = 1000, all[0].y = 50, all[0].z = -2000;
    all[1].x = 70;
    all.push_back({"station", "", "near", 300, 0, 400});
    w.save(x4::arrange_spots(w.store(), sector, all));
    all = spots();
    CHECK_EQ(all.size(), std::size_t(3));
    CHECK(all[0].x == 1000 && all[0].y == 50 && all[0].z == -2000);
    CHECK(all[1].x == 70 && all[1].z == 6 && all[2].x == 300 && all[2].z == 400);
    CHECK(x4::sector_plan(w.store(), sector, 49).spots[0].moved);
    const auto god = w.store().document("libraries/god.xml");
    const auto made = god->select_node("//station[@id!='near' and station/select/@tags='[wharf]']").node();
    CHECK(made && std::string(made.child("location").attribute("matchextension").value()) == "false" && made.child("position").attribute("yaw").empty());
    CHECK_EQ(std::string(made.child("quotas").child("quota").attribute("galaxy").value()), std::string("1"));
    // back to the game's place, and the stations out
    all[0].x = all[0].y = all[0].z = 0;
    all.resize(1);
    w.save(x4::arrange_spots(w.store(), sector, all));
    CHECK_EQ(spots().size(), std::size_t(1));
    CHECK(!x4::sector_plan(w.store(), sector, 49).spots[0].moved);
    CHECK_THROWS(x4::arrange_spots(w.store(), sector, {{"gate", "z/none", {}, 0, 0, 0}}));
    CHECK_THROWS(x4::arrange_spots(w.store(), sector, {all[0], all[0]}));
    CHECK_THROWS(x4::arrange_spots(w.store(), sector, {all[0], {"station", "", "a", 0, 0, 0}}));
    CHECK_THROWS(x4::arrange_spots(w.store(), sector, {{"gate", all[0].id, {}, 9e8, 0, 0}}));
    CHECK_THROWS(x4::arrange_spots(w.store(), sector, {all[0], {"gate", "", "Cluster_02_Sector001_macro", 5, 0, 5}}));  // (joined already)
    // the connection goes, and a new one is built at a place of one's own
    w.save(x4::arrange_spots(w.store(), sector, {}));
    CHECK(!w.store().read(kind("gate"), "Gate", 49));
    all = spots();
    all.push_back({"gate", "", "Cluster_02_Sector001_macro", 90000, 700, -5000});
    w.save(x4::arrange_spots(w.store(), sector, all));
    const auto built = x4::sector_plan(w.store(), sector, 49).spots.back();
    CHECK(built.own && !built.link.empty() && built.x == 90000 && built.y == 700 && built.z == -5000);
}

TEST(map_gates_turn_and_take_models) {
    World w;
    const std::string sector = "Cluster_01_Sector001_macro";
    auto at = [&] { return x4::sector_plan(w.store(), sector, 49).spots.at(0); };
    auto turn = [&](double yaw) {
        const auto s = at();
        w.save(x4::arrange_spots(w.store(), sector, {{.kind = "gate", .id = s.id, .x = s.x, .y = s.y, .z = s.z, .yaw = yaw}}));
    };
    CHECK(at().yaw == 0 && !at().was_yaw);
    turn(90);
    CHECK(std::abs(at().yaw - 90) < 0.01 && at().was_yaw && *at().was_yaw == 0 && at().x == 0);
    turn(-135);
    CHECK(std::abs(at().yaw + 135) < 0.01 || std::abs(at().yaw - 225) < 0.01);
    turn(0);  // (as the game has it: nothing of the mod is left)
    CHECK(!at().was_yaw && !std::filesystem::exists(w.root / "mod/maps/xu_ep2_universe/zones.xml"));

    w.put("ext/f/content.xml", "<content id='f' enabled='1'/>");
    w.put("ext/f/maps/xu_ep2_universe/zones.xml", "<diff><add sel=\"//connection[@name='g']\"><macro ref='props_gates_anc_gate_macro' connection='space'/></add></diff>");
    w.reload();
    CHECK_EQ(x4::gate_ends(w.store(), 49).size(), std::size_t(1));  // (the other sector has none)
    const auto end = x4::gate_ends(w.store(), 49).at(0);
    const std::string other = end.model == "props_ter_gate_01_macro" ? "props_gates_anc_gate_macro" : "props_ter_gate_01_macro";
    w.save(x4::choose_gate_models(w.store(), {{end.id, other}}));
    CHECK(x4::gate_ends(w.store(), 49).at(0).model == other && x4::gate_ends(w.store(), 49).at(0).chosen);
    w.save(x4::choose_gate_models(w.store(), {{end.id, ""}}));
    CHECK(x4::gate_ends(w.store(), 49).at(0).model == end.model && !std::filesystem::exists(w.root / "mod/maps/xu_ep2_universe/zones.xml"));
    CHECK(x4::choose_gate_models(w.store(), {{"none/none", other}}).empty());  // (one that is gone meanwhile)
    CHECK_THROWS(x4::choose_gate_models(w.store(), {{end.id, "ship_a_macro"}}));
}

TEST(map_highways_take_a_look) {
    World w;
    const std::string maps = "ext/roads/maps/xu_ep2_universe/", sector = "Cluster_01_Sector001_macro";
    w.put("ext/roads/content.xml", "<content id='roads' enabled='1'/>");
    auto road = [](const std::string& name) {
        return "<macro name='" + name + "' class='highway'><component ref='standardzonehighway'/><connections/><properties><boundaries><boundary class='splinetube'>"
               "<splineposition x='0' y='0' z='0' tx='0' ty='0' tz='1' inlength='0' outlength='9'/><splineposition x='0' y='0' z='90000' tx='0' ty='0' tz='1' inlength='9' outlength='0'/>"
               "</boundary></boundaries><configuration ref='ringlocal' ring='1'/></properties></macro>";
    };
    w.put(maps + "zonehighways.xml", "<macros>" + road("Road_1_macro") + road("Road_2_macro") + "</macros>");
    w.put("ext/roads/index/macros.xml", "<diff><add sel='/index'><entry name='Road_1_macro' value='extensions\\roads\\maps\\xu_ep2_universe\\zonehighways'/>"
                                        "<entry name='Road_2_macro' value='extensions\\roads\\maps\\xu_ep2_universe\\zonehighways'/></add></diff>");
    w.put(maps + "sectors.xml", "<diff><add sel=\"/macros/macro[@name='" + sector + "']/connections\"><connection name='H1' ref='zonehighways'><macro ref='Road_1_macro' connection='sector'/></connection>"
                                "<connection name='H2' ref='zonehighways'><macro ref='Road_2_macro' connection='sector'/></connection></add></diff>");
    w.reload();
    auto looks = [&] { return x4::highway_looks(w.store(), sector, 49); };
    CHECK_EQ(looks().size(), std::size_t(2));
    const auto one = looks().at(0).id, two = looks().at(1).id;
    CHECK(!looks()[0].super && looks()[0].was.sign == "adsign_gen_signholder_02_macro" && looks()[0].of == 2);
    const std::string mast = "adsign_gen_signholder_01_macro";
    w.save(x4::choose_highway_looks(w.store(), {{.id = one, .sign = mast}, {.id = two, .sign = mast}}));
    CHECK(looks()[0].now.sign == mast && looks()[1].now.sign == mast && looks()[0].now.entry == looks()[0].was.entry && looks()[0].was.sign != mast);
    int told = 0;
    for (auto& c : w.store().project_changes(49)) told += c.kind == "highway" && c.field == "sign" && c.target == sector;
    CHECK_EQ(told, 2);
    CHECK_EQ(x4::highways_that_look_like(w.store(), mast, 49).size(), std::size_t(2));
    // one back: the other keeps its look; both back: nothing of the mod is left
    w.save(x4::choose_highway_looks(w.store(), {{.id = one, .sign = ""}}));
    CHECK(looks()[0].now.sign == looks()[0].was.sign && looks()[1].now.sign == mast);
    w.save(x4::choose_highway_looks(w.store(), {{.id = two, .sign = ""}}));
    std::size_t left = 0;
    for (auto& f : std::filesystem::recursive_directory_iterator(w.root / "mod")) left += f.is_regular_file();
    CHECK_EQ(left, std::size_t(1));  // content.xml
    CHECK_THROWS(x4::choose_highway_looks(w.store(), {{.id = one, .sign = "he_gen_localhighway_exit_01_macro"}}));  // (an exit is no sign)
}

TEST(entity_names_no_longer_used_go) {
    World w;
    const auto t49 = w.root / "mod/t/0001-l049.xml";
    w.save(w.store().edit(kind("ware"), "cells", {{"name", val("Batterien")}}, 49));
    w.save(w.store().edit(kind("ware"), "ice", {{"name", val("Frost")}}, 49));
    CHECK(std::filesystem::exists(t49));
    auto d = w.store().read(kind("ware"), "cells", 49);
    w.save(w.store().edit(kind("ware"), "cells", {{"name", d->game_values.at("name")}}, 49));
    CHECK_EQ(w.store().read(kind("ware"), "ice", 49)->summary.name, std::string("Frost"));  // the other one stays
    CHECK(w.store().document("t/0001-l049.xml")->select_nodes("//t[text()='Batterien']").empty());
    d = w.store().read(kind("ware"), "ice", 49);
    w.save(w.store().edit(kind("ware"), "ice", {{"name", d->game_values.at("name")}}, 49));
    CHECK(!std::filesystem::exists(t49));
}

TEST(entity_changes_of_a_file_the_game_lacks_are_told) {
    // a mod made with a DLC the player does not have patches files that are not there: listed, not read
    World w;
    w.put("mod/extensions/ego_dlc_none/md/setup.xml", "<diff><add sel='/mdscript'/></diff>");
    w.reload();
    auto changes = w.store().project_changes(49);
    CHECK_EQ(changes.size(), std::size_t(1));
    CHECK_EQ(changes.at(0).action, std::string("missing"));
    CHECK(w.store().unused_texts({}).empty());
}

TEST(entity_save_adds_to_the_mods_own_patch) {
    // a mod's patch is its author's work: a new value is added to it, comments and order stay
    World w;
    // (blank lines, odd indents and trailing blanks are the author's too: every save keeps them)
    const std::string mine = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<diff>\n  <!-- author: no ice -->\n\n"
                             "     <replace sel=\"/wares/ware[@id='ice']/@transport\">container</replace>   \n\n</diff>\n";
    w.put("mod/libraries/wares.xml", mine);
    w.reload();
    auto read = [&] {
        std::ifstream in(w.root / "mod/libraries/wares.xml", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("20")}}, 49));
    auto once = read();
    CHECK(once.starts_with(mine.substr(0, mine.rfind("</diff>"))));  // the author's text, unchanged
    CHECK(once.find("price/@average\">20</replace>") != std::string::npos);
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("21")}}, 49));
    auto twice = read();
    CHECK(twice.find(">20<") == std::string::npos);  // the value it set is changed in place, not added again
    CHECK(twice.find("price/@average\">21</replace>") != std::string::npos);
    CHECK(twice.find("author: no ice") != std::string::npos);
    CHECK(twice.starts_with(mine.substr(0, mine.rfind("</diff>"))));  // a value changed in place: only its own bytes
    // set back: the patch is byte for byte the author's again
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", w.store().read(kind("ware"), "cells", 49)->game_values.at("price_average")}}, 49));
    CHECK(read() == mine);
    // the mod's own change, reverted in the form, makes its patch say so
    auto d = w.store().read(kind("ware"), "ice", 49);
    w.save(w.store().edit(kind("ware"), "ice", {{"transport", d->game_values.at("transport")}}, 49));
    CHECK_EQ(w.store().read(kind("ware"), "ice", 49)->values.at("transport").text, std::string("solid"));
}

TEST(entity_odd_patches_of_a_mod) {
    World w;
    auto read = [&] {
        std::ifstream in(w.root / "mod/libraries/wares.xml", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    auto set = [&](const char* volume) { return w.save(w.store().edit(kind("ware"), "cells", {{"volume", val(volume)}}, 49)); };
    // an empty one is filled
    w.put("mod/libraries/wares.xml", "<diff/>");
    w.reload();
    set("7");
    CHECK_EQ(w.store().read(kind("ware"), "cells", 49)->values.at("volume").text, std::string("7"));
    // a value changed in place keeps the author's silent, and is still one operation; new lines end as the others do
    w.put("mod/libraries/wares.xml", "<diff>\r\n  <replace sel=\"/wares/ware[@id='cells']/@volume\" silent=\"1\">5</replace>\r\n</diff>\r\n");
    w.reload();
    CHECK_EQ(set("8"), std::size_t(1));
    CHECK(read().find("silent=\"1\">8<") != std::string::npos);
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("20")}}, 49));
    for (std::size_t i = 0; (i = read().find('\n', i)) != std::string::npos; ++i) CHECK(read()[i - 1] == '\r');
    // one the game cannot load does nothing there: the rest of the file is as without it, and it is named, not written over
    for (const std::string bad : {"<diff><!-- a -- b --><replace sel=\"/wares/ware[@id='cells']/@volume\">9</replace></diff>", "<diff><add sel='/wares'>"}) {
        w.put("mod/libraries/wares.xml", bad);
        w.reload();
        CHECK_EQ(w.store().read(kind("ware"), "cells", 49)->values.at("volume").text, std::string("1"));
        CHECK_THROWS(set("2"));
        CHECK_EQ(read(), bad);
    }
}

TEST(entity_a_hand_written_patch_outlives_going_back) {
    // back at the game's values, the author's comments and sleeping operations are still theirs
    World w;
    const std::string head = "<diff>\n  <!-- mine -->\n  <add sel=\"/wares\" if=\"//ware[@id='of_a_dlc']\"><ware id='x'/></add>\n",
                      silent = "  <remove sel=\"/wares/ware[@id='nowhere']\" silent=\"1\"/>\n", tail = "</diff>\n",
                      op = "  <replace sel=\"/wares/ware[@id='cells']/@volume\">5</replace>\n";
    auto read = [&] {
        std::ifstream in(w.root / "mod/libraries/wares.xml", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    auto back = [&] { w.save(w.store().edit(kind("ware"), "cells", {{"volume", val("1")}}, 49)); };
    w.put("mod/libraries/wares.xml", head + op + silent + tail);
    w.reload();
    back();
    CHECK_EQ(read(), head + silent + tail);
    back();  // nothing to do: not touched
    CHECK_EQ(read(), head + silent + tail);
    // no operation left: the file goes
    w.put("mod/libraries/wares.xml", "<diff>\n" + op + tail);
    w.reload();
    back();
    CHECK(!std::filesystem::exists(w.root / "mod/libraries/wares.xml"));
}

TEST(entity_values_that_contradict_each_other_are_told) {
    World w;
    CHECK(w.store().contradictions(49).empty());
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("30")}}, 49));
    auto found = w.store().contradictions(49);
    CHECK_EQ(found.size(), std::size_t(1));
    CHECK(found.at(0).id == "cells" && found[0].name == "Energiezellen" && found[0].message.text.contains("average"));
    w.save(w.store().edit(kind("ware"), "cells", {{"price_min", val("40")}}, 49));
    found = w.store().contradictions(49);
    CHECK_EQ(found.size(), std::size_t(1));
    CHECK_EQ(found.at(0).message.str(), std::string("The minimum 40 lies above the maximum 22."));
    w.save(w.store().edit(kind("ware"), "cells", {{"price_max", val("50")}, {"price_average", val("45")}}, 49));
    CHECK(w.store().contradictions(49).empty());
}

TEST(entity_a_mods_paths_stay_in_its_folder) {
    World w;
    x4::EditedFiles files;
    files["extensions/my_mod/../../../evil.xml"] = x4::parse_xml(std::string_view("<a/>"), "a");
    CHECK_THROWS(x4::write_project_files(*w.base, w.root / "mod", files));
    CHECK(!std::filesystem::exists(w.root.parent_path() / "evil.xml"));
}

TEST(entity_tags_of_spaces_stay_as_written) {
    World w;
    w.save(w.store().edit(kind("ware"), "seta", {{"tags", val(" ")}}, 49));
    CHECK_EQ(w.store().read(kind("research"), "seta", 49)->values.at("tags").text, std::string(" "));
}

TEST(entity_descriptions_are_sound) {
    std::set<std::string> ids;
    for (auto& k : x4::entity_kinds()) {
        CHECK(ids.insert(k.id).second);
        std::set<std::string> keys;
        for (auto& key : k.compare) {
            auto f = x4::find_field(k, key);
            CHECK(f && f->type != x4::FieldType::Rows && f->type != x4::FieldType::Tags);
        }
        for (auto& s : k.sections)
            for (auto& f : s.fields) {
                CHECK(keys.insert(f.key).second);
                CHECK(!f.label.empty());
                CHECK(f.type != x4::FieldType::Rows || !f.columns.empty());
                CHECK(f.part == 0 || !k.macro_ref.empty());
                pugi::xml_document d;
                x4::get_path(d.append_child("x"), f.path);  // parses
            }
    }
}

TEST(entity_job_ships_follow_ships_and_groups) {
    // a job's <select faction tags size> -> ships.xml categories -> shipgroups.xml macros
    auto ships = x4::parse_xml(R"(<ships>
  <ship id="arg_trader_m" group="g_trader_m"><category tags="[trader, container, mission]" faction="[argon, hatikvah]" size="ship_m"/></ship>
  <ship id="arg_trader_l" group="g_trader_l"><category tags="[trader, container]" faction="[argon]" size="ship_l"/></ship>
  <ship id="par_trader_m" group="g_par_m"><category tags="[trader, container]" faction="[paranid]" size="ship_m"/></ship>
</ships>)", "ships");
    auto groups = x4::parse_xml(R"(<groups>
  <group name="g_trader_m"><select macro="ship_a_macro" weight="40"/><select macro="ship_b_macro" weight="10"/></group>
  <group name="g_trader_l"><select macro="ship_c_macro"/></group>
  <group name="g_par_m"><select macro="ship_d_macro"/></group>
</groups>)", "groups");
    auto found = x4::job_ships(*ships, *groups, "hatikvah", "[trader, container]", "ship_m");
    CHECK_EQ(found.size(), std::size_t(2));
    CHECK(found[0].macro == "ship_a_macro" && found[0].weight == 40 && found[0].entry == "arg_trader_m");
    CHECK_EQ(x4::job_ships(*ships, *groups, "argon", "trader", "").size(), std::size_t(3));  // any size
    CHECK(x4::job_ships(*ships, *groups, "argon", "[trader, mission]", "ship_l").empty());   // every tag must be there
}

TEST(entity_rows_with_the_same_key_stay_apart) {
    // a licence of its own and one of the same type granted by another faction: taking out or changing one leaves the other
    World w;
    auto rows = [&] { return w.store().read(kind("faction"), "antigone", 44)->values["licences"]; };
    auto left = [&] {
        std::string out;
        const auto doc = w.store().document("libraries/factions.xml");
        for (auto x : doc->select_nodes("//faction[@id='antigone']//licence"))
            out += std::string(x.node().attribute("type").value()) + ":" + x.node().attribute("minrelation").value() + ":" +
                   x.node().attribute("precursor").value() + ":" + x.node().attribute("factions").value() + " ";
        return out;
    };
    auto v = rows();
    CHECK_EQ(v.rows.size(), std::size_t(3));
    v.rows[0]["minrelation"] = val("0.32");
    w.save(w.store().edit(kind("faction"), "antigone", {{"licences", v}}, 44));
    CHECK_EQ(left(), std::string("capitalship:0.32:x: police:0.01:: capitalship:::argon "));
    v = rows();
    v.rows.erase(v.rows.begin());
    w.save(w.store().edit(kind("faction"), "antigone", {{"licences", v}}, 44));
    CHECK_EQ(left(), std::string("police:0.01:: capitalship:::argon "));
}

TEST(entity_colours_and_pictures_are_named_after_their_faction) {
    pugi::xml_document d;
    d.load_string("<colormap><colors><color id='blue' r='0' g='85' b='255'/></colors><mappings><mapping id='faction_argon' ref='mine'/>"
                  "<mapping id='mine' ref='blue'/><mapping id='faction_loop' ref='faction_loop'/><mapping id='button' ref='blue'/></mappings></colormap>");
    const auto& k = kind("factioncolor");
    const auto row = [&](const char* id) { return d.select_node((std::string("//mapping[@id='") + id + "']").c_str()).node(); };
    CHECK_EQ(k.icon_of(row("faction_argon")), std::string("#0055ff"));
    CHECK(k.icon_of(row("faction_loop")).empty());
    CHECK(k.accept(row("faction_argon")) && !k.accept(row("button")));
    CHECK_EQ(k.name_text(row("faction_argon"), [](const char* of, std::string_view id) { return std::string(of) + ":" + std::string(id); }), std::string("faction:argon"));
}

TEST(entity_places_of_the_interface_show_their_colour) {
    pugi::xml_document d;
    d.load_string("<colormap><colors><color id='blue' r='0' g='85' b='255'/></colors><mappings><mapping id='text_a' ref='blue'/>"
                  "<mapping id='faction_argon' ref='blue'/></mappings></colormap>");
    const auto row = [&](const char* id) { return d.select_node((std::string("//*[@id='") + id + "']").c_str()).node(); };
    CHECK_EQ(kind("uiplace").icon_of(row("text_a")), std::string("#0055ff"));
}

TEST(entity_text_a_script_still_reads_stays) {
    for (const char* way : {"readtext.{P}.{I}", "'x' + {P, I}", ""}) {
        World w;
        w.save(w.store().edit(kind("ware"), "cells", {{"name", val("Batteries")}}, 44));
        const auto texts = w.store().document("t/0001-l044.xml");
        auto t = texts->select_node("//t[text()='Batteries']").node();
        CHECK(t);
        std::string text = way;
        for (auto [mark, id] : {std::pair("P", t.parent()), std::pair("I", t)})
            if (auto at = text.find(mark); at != std::string::npos) text.replace(at, 1, id.attribute("id").value());
        w.put("mod/md/own.xml", "<mdscript name='Own'><cues><cue name='A' x=\"" + text + "\"/></cues></mdscript>");
        w.reload();
        auto d = w.store().read(kind("ware"), "cells", 44);
        w.save(w.store().edit(kind("ware"), "cells", {{"name", d->game_values.at("name")}}, 44));
        CHECK_EQ(!w.store().document("t/0001-l044.xml")->select_nodes("//t[text()='Batteries']").empty(), !text.empty());
    }
}

TEST(entity_angles_of_a_rotation) {
    // the frontend has the same pairs (frontend/src/angles.test.ts)
    const std::pair<const char*, std::array<float, 4>> pairs[] = {
        {"0 0 0", {0, 0, 0, 1}}, {"90 0 0", {0, 0.70710678f, 0, 0.70710678f}}, {"0 90 0", {-0.70710678f, 0, 0, 0.70710678f}},
        {"0 0 180", {0, 0, 1, 0}}, {"30 20 -50", {-0.259736f, 0.160120f, -0.361284f, 0.881120f}}};
    for (auto& [text, q] : pairs) {
        const auto r = x4::angles_rotation(text);
        for (std::size_t k = 0; k < 4; ++k) CHECK(std::abs(r[k] - q[k]) < 2e-3f);
        CHECK_EQ(x4::angles_text(r), std::string(text));
    }
    CHECK_EQ(x4::angles_text({0, 0, 0, -1}), std::string("0 0 0"));
    CHECK_EQ(x4::angles_text({0, 0, 0, 0}), std::string("0 0 0"));
    CHECK_EQ(x4::angles_text(x4::angles_rotation("-180 0 0")), std::string("180 0 0"));
    for (auto bad : {"", "1 2", "1 2 3 4", "a b c", "1 2 400", "1 2 nan", "1,2,3"}) CHECK_THROWS(x4::angles_rotation(bad));
    // any angles give a rotation that reads back as the same rotation
    for (int yaw = -180; yaw <= 180; yaw += 45)
        for (int pitch = -90; pitch <= 90; pitch += 30)
            for (int roll = -180; roll <= 180; roll += 45) {
                const auto a = x4::angles_rotation(std::to_string(yaw) + " " + std::to_string(pitch) + " " + std::to_string(roll));
                const auto b = x4::angles_rotation(x4::angles_text(a));
                CHECK(std::abs(std::abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]) - 1) < 1e-4f);
            }
}

static void add_turrets(World& w) {
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const char* text) {
        const auto src = "src/t" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/wares.xml", "<wares><ware id='ship_a' name='{20101,1}' transport='ship'><component ref='ship_a_macro'/></ware>"
                               "<ware id='turret_t' name='{20101,1}' transport='equipment'><component ref='turret_t_macro'/></ware></wares>");
    add("index/macros.xml", "<index><entry name='ship_a_macro' value='assets\\macros\\ship_a_macro'/><entry name='turret_t_macro' value='assets\\macros\\turret_t_macro'/></index>");
    add("index/components.xml", "<index><entry name='ship_hull' value='assets\\ship_hull'/><entry name='turret_t' value='assets\\turret_t'/></index>");
    add("assets/macros/ship_a_macro.xml", "<macros><macro name='ship_a_macro' class='ship_s'><component ref='ship_hull'/><properties><identification name='{20101,1}'/><hull max='3100'/></properties></macro></macros>");
    add("assets/macros/turret_t_macro.xml", "<macros><macro name='turret_t_macro' class='turret'><component ref='turret_t'/><properties><rotationspeed max='5'/></properties></macro></macros>");
    add("assets/ship_hull.xml", "<components><component name='ship_hull' class='ship_s'><connections>"
                                "<connection name='con_space' tags='part'/>"
                                "<connection name='con_turret_01' tags='component turret medium '><offset><position x='1' y='2' z='3'/></offset></connection>"
                                "<connection name='con_turret_02' tags='turret medium '><offset><position x='-1' y='2' z='3'/><quaternion qx='-2.3e-09' qy='0' qz='0.9999999' qw='1.1e-08'/></offset></connection>"
                                "</connections></component></components>");
    add("assets/turret_t.xml", "<components><component name='turret_t' class='turret'><connections>"
                               "<connection name='con_base' tags='part'><offset><position x='0' y='1' z='0'/></offset><restrictions><restriction type='rotation_y'/></restrictions><parts><part name='base'/></parts></connection>"
                               "<connection name='con_gun' parent='base' tags='part'><offset><position x='0' y='2' z='1'/></offset><restrictions><restriction type='rotation_x'><limits><min value='-10'/><max value='90'/></limits></restriction></restrictions></connection>"
                               "</connections></component></components>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
}

static x4::EntityValue turned(const x4::EntityStore& s, const char* ship, const char* place, const char* angles) {
    auto v = s.read(kind("ship"), ship, 44)->values.at("mounts");
    for (auto& r : v.rows)
        if (r.at("name").text == place) r["turn"] = val(angles);
    return v;
}

TEST(entity_ship_turns_its_mounts) {
    World w;
    add_turrets(w);
    auto d = w.store().read(kind("ship"), "ship_a", 44);
    CHECK_EQ(d->values.at("mounts").rows.size(), std::size_t(2));  // not the hull's own connection; a mod's place that says "component", too
    CHECK_EQ(d->values.at("mounts").rows[1].at("turn").text, std::string("0 0 180"));
    CHECK_EQ(w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", turned(w.store(), "ship_a", "con_turret_01", "0 0 90")}}, 44)), std::size_t(1));
    d = w.store().read(kind("ship"), "ship_a", 44);
    CHECK_EQ(d->values.at("mounts").rows[0].at("turn").text, std::string("0 0 90"));
    CHECK_EQ(d->game_values.at("mounts").rows[0].at("turn").text, std::string("0 0 0"));
    CHECK(d->summary.modified);
    auto c = w.store().project_changes(44);
    CHECK_EQ(c.size(), std::size_t(1));
    CHECK_EQ(c[0].kind + " " + c[0].id + " " + c[0].field + ": " + c[0].after, std::string("ship ship_a mounts: con_turret_01 1 2 3 0 0 90"));
    // moved, too
    auto moved = w.store().read(kind("ship"), "ship_a", 44)->values.at("mounts");
    moved.rows[0]["x"] = val("1.5");
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", moved}}, 44));
    d = w.store().read(kind("ship"), "ship_a", 44);
    CHECK_EQ(d->values.at("mounts").rows[0].at("x").text + " " + d->game_values.at("mounts").rows[0].at("x").text, std::string("1.5 1"));
    CHECK_EQ(w.store().project_changes(44)[0].after, std::string("con_turret_01 1.5 2 3 0 0 90"));
    // only the one given is touched, and the game's own spelling comes back: nothing is left
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", turned(w.store(), "ship_a", "con_turret_02", "10 0 0")}}, 44));
    x4::EntityValue back = w.store().read(kind("ship"), "ship_a", 44)->game_values.at("mounts");
    auto undone = w.store().edit(kind("ship"), "ship_a", {{"mounts", back}}, 44);
    CHECK_EQ(w.save(undone), std::size_t(0));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/ship_hull.xml"));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"mounts", turned(w.store(), "ship_a", "con_turret_02", "10 0")}}, 44));
}

TEST(entity_ship_gets_new_places) {
    World w;
    add_turrets(w);
    auto rows = [&](const char* ship) { return w.store().read(kind("ship"), ship, 44)->values.at("mounts"); };
    auto with = [&](const char* ship, const char* name, const char* tags, const char* group) {
        auto v = rows(ship);
        v.rows.push_back({{"name", val(name)}, {"tags", val(tags)}, {"group", val(group)}, {"x", val("4")}, {"y", val("5.5")}, {"z", val("-6")}, {"turn", val("0 90 0")}});
        return v;
    };
    auto save = [&](const char* ship, const x4::EntityValue& v) { return w.save(w.store().edit(kind("ship"), ship, {{"mounts", v}}, 44)); };
    CHECK_EQ(save("ship_a", with("ship_a", "con_x4kit_turret_01", "turret medium combat", "group_a")), std::size_t(1));
    auto v = rows("ship_a");
    CHECK_EQ(v.rows.size(), std::size_t(3));
    CHECK_EQ(v.rows[2].at("tags").text + "/" + v.rows[2].at("group").text + "/" + v.rows[2].at("y").text + "/" + v.rows[2].at("turn").text, std::string("turret medium combat/group_a/5.5/0 90 0"));
    CHECK_EQ(v.rows[1].at("turn").text, std::string("0 0 180"));  // the game's stay as they are
    auto c = w.store().project_changes(44);
    CHECK_EQ(c.size(), std::size_t(1));
    CHECK_EQ(c[0].after, std::string("+ con_x4kit_turret_01"));
    // moved, and then gone: nothing is left
    v.rows[2]["x"] = val("7");
    v.rows[2]["turn"] = val("0 0 0");
    save("ship_a", v);
    CHECK_EQ(rows("ship_a").rows[2].at("x").text + " " + rows("ship_a").rows[2].at("turn").text, std::string("7 0 0 0"));
    v.rows.pop_back();
    CHECK_EQ(save("ship_a", v), std::size_t(0));
    CHECK_EQ(rows("ship_a").rows.size(), std::size_t(2));
    // the game's own go only where that is said, and get no other words; nor does anything else pass for a place
    v.rows.pop_back();
    save("ship_a", v);
    CHECK_EQ(rows("ship_a").rows.size(), std::size_t(2));
    v = rows("ship_a");
    v.rows[0]["tags"] = val("weapon large");
    save("ship_a", v);
    CHECK_EQ(rows("ship_a").rows[0].at("tags").text, std::string("component turret medium "));
    CHECK_THROWS(save("ship_a", with("ship_a", "con_other", "turret medium", "")));
    CHECK_THROWS(save("ship_a", with("ship_a", "con_x4kit_a", "medium", "")));
    CHECK_THROWS(save("ship_a", with("ship_a", "con_x4kit_a'", "turret", "")));
    CHECK_THROWS(save("ship_a", with("ship_a", "con_x4kit_a", "turret <", "")));
    // a copy gets it alone
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    save("ship_b", with("ship_b", "con_x4kit_weapon_01", "weapon small", ""));
    CHECK_EQ(rows("ship_b").rows.size(), std::size_t(3));
    CHECK_EQ(rows("ship_a").rows.size(), std::size_t(2));
}

// The game's places can be taken out, for all variants of the hull, and come back as they were
TEST(entity_ship_loses_places_of_the_game) {
    World w;
    add_turrets(w);
    auto rows = [&](const char* ship) { return w.store().read(kind("ship"), ship, 44)->values.at("mounts"); };
    auto names = [&](const char* ship) {
        std::string out;
        for (auto& r : rows(ship).rows) out += r.at("name").text + " ";
        return out;
    };
    auto save = [&](const char* ship, const x4::EntityValue& v, const std::optional<x4::EntityValue>& from) { return w.save(w.store().edit(kind("ship"), ship, {{"mounts", v, from}}, 44)); };
    const auto all = rows("ship_a");
    for (std::size_t i : {std::size_t(0), std::size_t(1)}) {  // the first and the last: the order comes back, too
        auto less = all;
        less.rows.erase(less.rows.begin() + static_cast<std::ptrdiff_t>(i));
        CHECK_EQ(save("ship_a", less, all), std::size_t(1));
        CHECK_EQ(names("ship_a"), less.rows[0].at("name").text + " ");
        const auto c = w.store().project_changes(44);
        CHECK(c.size() == 1 && c[0].after == "- " + all.rows[i].at("name").text);
        CHECK_EQ(save("ship_a", all, less), std::size_t(0));
        CHECK(rows("ship_a") == all && w.store().project_changes(44).empty());
    }
    // by a word in the row, for one who sends no base; and all of it goes back with the game's list
    auto said = all;
    said.rows[1]["gone"] = val("1");
    save("ship_a", said, {});
    CHECK_EQ(names("ship_a"), all.rows[0].at("name").text + " ");
    CHECK_EQ(save("ship_a", w.store().read(kind("ship"), "ship_a", 44)->game_values.at("mounts"), {}), std::size_t(0));
    CHECK(rows("ship_a") == all);
    // a copy's: there is no file of the game to ask, the page's own list brings it back
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    const auto copy = rows("ship_b");
    auto less = copy;
    less.rows.erase(less.rows.begin());
    save("ship_b", less, copy);
    CHECK(names("ship_b") == less.rows[0].at("name").text + " " && rows("ship_a") == all);
    save("ship_b", copy, less);
    CHECK(rows("ship_b") == copy);
}

// Another mod that patches a ship of this one: without the project there is that patch and no file it is for
TEST(entity_ship_of_the_mod_patched_by_another_opens) {
    World w;
    add_turrets(w);
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    w.save(w.store().edit(kind("ship"), "ship_b", {{"mounts", turned(w.store(), "ship_b", "con_turret_01", "0 0 90")}}, 44));  // (its component is a file of its own now)
    const auto before = w.store().read(kind("ship"), "ship_b", 44);
    w.put("ext/f/content.xml", "<content id='f' enabled='1'/>");
    w.put("ext/f/" + before->macro_path, "<diff><replace sel='/macros/macro/properties/hull/@max'>7</replace></diff>");
    w.put("ext/f/" + before->component_path, "<diff><add sel='/components/component' type='@class'>x</add></diff>");
    w.reload();
    const auto changes = w.store().project_changes(44).size();
    const auto now = w.store().read(kind("ship"), "ship_b", 44);
    CHECK(now && now->values.at("hull").text == "3100" && now->values.at("mounts") == before->values.at("mounts"));  // (the mod's own words)
    w.save(w.store().edit(kind("ship"), "ship_b", {{"hull", val("5000")}, {"mounts", turned(w.store(), "ship_b", "con_turret_01", "0 0 45")}}, 44));
    CHECK_EQ(w.store().read(kind("ship"), "ship_b", 44)->values.at("hull").text, std::string("5000"));
    CHECK_EQ(w.store().project_changes(44).size(), changes);
    w.save(w.store().duplicate(kind("ship"), "ship_b", "ship_c", "Nova III", 44));
    CHECK_EQ(w.store().read(kind("ship"), "ship_c", 44)->values.at("hull").text, std::string("5000"));
    w.save(w.store().remove(kind("ship"), "ship_b"));
    CHECK(!w.store().read(kind("ship"), "ship_b", 44));
}

// What the X4 Sector Creator writes: whole files, and every name in one t/0001.xml. A file for one language beside it would hide it from the
// game (14ce190), and all its names with it
TEST(entity_mod_with_one_text_file_keeps_its_names) {
    World w;
    const std::string texts = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<language>\n  <page id=\"67890023\" title=\"Mine T Files\" descr=\"\" voice=\"yes\">\n"
                              "    <t id=\"1\">Heretic's Rest</t>\n    <t id=\"2\">Far Gate</t>\n  </page>\n</language>";
    const std::string index = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<index>\n  <!-- mine -->\n  <entry name=\"PRE_CL_*\" value=\"extensions\\my_mod\\maps\\x\\pre_clusters\" />\n</index>";
    w.put("mod/t/0001.xml", texts);
    w.put("mod/index/macros.xml", index);
    w.put("mod/libraries/wares.xml", "<diff><add sel=\"/wares\"><ware id=\"w1\" name=\"{67890023,1}\" group=\"energy\" transport=\"container\" volume=\"1\"/>"
                                     "<ware id=\"w2\" name=\"{67890023,2}\" group=\"energy\" transport=\"container\" volume=\"1\"/></add></diff>");
    w.reload();
    auto file = [&](const char* name) {
        std::ifstream in(w.root / "mod" / name, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), {});
    };
    auto name = [&](const char* id, int lang) { return w.store().read(kind("ware"), id, lang)->values.at("name").display; };
    auto alone = [&] { return !std::filesystem::exists(w.root / "mod/t/0001-l044.xml") && !std::filesystem::exists(w.root / "mod/t/0001-l049.xml"); };
    CHECK(name("w1", 44) == "Heretic's Rest" && name("w2", 49) == "Far Gate");
    // a name of the mod, and a new one of a copy: into that file, the others stay
    w.save(w.store().edit(kind("ware"), "w1", {{"name", val("New Hope")}}, 44));
    CHECK(alone());
    CHECK(name("w1", 44) == "New Hope" && name("w2", 44) == "Far Gate" && name("w1", 49) == "New Hope");
    w.save(w.store().duplicate(kind("ware"), "w1", "w3", "Third", 44));
    CHECK(alone());
    CHECK(name("w3", 44) == "Third" && name("w1", 44) == "New Hope" && name("w2", 49) == "Far Gate" && name("w3", 49) == "Third");
    // a new name given in German is every language's, a changed one German only: that file then has all texts
    w.save(w.store().duplicate(kind("ware"), "w1", "w4", "Vierte", 49));
    CHECK(alone());
    CHECK(name("w4", 49) == "Vierte" && name("w4", 44) == "Vierte");
    w.save(w.store().edit(kind("ware"), "w2", {{"name", val("Fernes Tor")}}, 49));
    CHECK(!std::filesystem::exists(w.root / "mod/t/0001-l044.xml") && file("t/0001-l049.xml").contains("New Hope"));
    CHECK(name("w2", 49) == "Fernes Tor" && name("w2", 44) == "Far Gate" && name("w1", 49) == "New Hope" && name("w4", 49) == "Vierte");
    // a text of the game's in English: its own file, with all of the mod's texts
    w.save(w.store().edit(kind("ware"), "ice", {{"name", val("Snow")}}, 44));
    CHECK(name("ice", 44) == "Snow" && name("w1", 44) == "New Hope" && name("w2", 44) == "Far Gate" && name("w2", 49) == "Fernes Tor");
    // the whole index becomes a patch that says the same, the author's words in it
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    CHECK(file("index/macros.xml").contains("<diff><add sel=\"/index\">") && file("index/macros.xml").contains("<!-- mine -->"));
    CHECK(file("index/macros.xml").contains("PRE_CL_*") && file("index/macros.xml").contains("ship_b_macro"));
    CHECK(w.store().read(kind("ship"), "ship_b", 44)->values.at("hull").text == "3100" && name("w1", 44) == "New Hope");
}

// A mod to which an earlier X4Kit added a language file that hid the rest: it reads whole again, and the next name puts the texts in
TEST(entity_mod_whose_texts_were_hidden_heals) {
    World w;
    w.put("mod/t/0001.xml", "<language><page id=\"67890023\"><t id=\"1\">Rest</t><t id=\"2\">Gate</t></page></language>");
    w.put("mod/t/0001-l044.xml", "<diff><add sel=\"/language\"><page id=\"67890023\"><t id=\"2\">Door</t></page></add></diff>");
    w.put("mod/libraries/wares.xml", "<diff><add sel=\"/wares\"><ware id=\"w1\" name=\"{67890023,1}\" transport=\"container\"/><ware id=\"w2\" name=\"{67890023,2}\" transport=\"container\"/></add></diff>");
    w.reload();
    auto name = [&](const char* id, int lang) { return w.store().read(kind("ware"), id, lang)->values.at("name").display; };
    CHECK(name("w1", 44) == "Rest" && name("w2", 44) == "Door" && name("w2", 49) == "Gate");
    w.save(w.store().edit(kind("ware"), "w2", {{"name", val("Portal")}}, 44));
    CHECK(name("w1", 44) == "Rest" && name("w2", 44) == "Portal");
    std::ifstream in(w.root / "mod/t/0001-l044.xml", std::ios::binary);
    CHECK(std::string((std::istreambuf_iterator<char>(in)), {}).contains("Rest"));
}

// a small ship has no defence officer of its class, and without one its turrets get no targets
TEST(entity_a_small_ship_with_a_turret_gets_an_officer) {
    World w;
    add_turrets(w);
    auto defaults = [&](const char* more) {
        w.put("src/defaults", std::string("<defaults><dataset class='ship_s'><connections><connection name='trade' tags='tradecomputer'/>") + more + "</connections></dataset></defaults>");
        x4::write_catalog(w.root / "03.cat", {{"libraries/defaults.xml", w.root / "src/defaults"}});
        w.reload();
    };
    defaults("");
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    auto officers = [&](const char* ship) {
        const auto path = w.store().index().components.resolve(w.store().document(w.store().index().macros.resolve(std::string(ship) + "_macro")->path)->select_node("//component/@ref").attribute().value())->path;
        return w.store().document(path)->select_nodes("//connection[@tags='defence'][@value='-1'][@name='con_x4kit_defence']").size();
    };
    auto told = [&] {
        for (auto& g : x4::find_gaps(w.store(), 49))
            if (g.id == "ship_b" && g.message.text.starts_with("Its turrets never fire")) return true;
        return false;
    };
    CHECK(told());
    auto rows = w.store().read(kind("ship"), "ship_b", 44)->values.at("mounts");
    rows.rows.push_back({{"name", val("con_x4kit_turret_01")}, {"tags", val("turret medium combat")}, {"group", val("")}, {"x", val("4")}, {"y", val("5")}, {"z", val("6")}, {"turn", val("0 0 0")}});
    for (const char* x : {"4", "7"}) {  // once, however often it is saved
        rows.rows.back()["x"] = val(x);
        w.save(w.store().edit(kind("ship"), "ship_b", {{"mounts", rows}}, 44));
        CHECK_EQ(officers("ship_b"), std::size_t(1));
        CHECK_EQ(w.store().read(kind("ship"), "ship_b", 44)->values.at("mounts").rows.size(), std::size_t(3));
        CHECK(!told());
    }
    // a class that brings one needs none; and the ship of the game was left alone
    defaults("<connection name='defencenpc' tags='defence'/>");
    rows.rows.back()["x"] = val("8");
    w.save(w.store().edit(kind("ship"), "ship_b", {{"mounts", rows}}, 44));
    CHECK_EQ(officers("ship_b"), std::size_t(0));
    CHECK_EQ(officers("ship_a"), std::size_t(0));
}

TEST(entity_duplicated_ship_turns_its_own_mounts) {
    World w;
    add_turrets(w);
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    w.save(w.store().edit(kind("ship"), "ship_b", {{"mounts", turned(w.store(), "ship_b", "con_turret_01", "0 0 90")}}, 44));
    CHECK(std::filesystem::exists(w.root / "mod/assets/ship_b.xml"));
    CHECK_EQ(w.store().read(kind("ship"), "ship_b", 44)->values.at("mounts").rows[0].at("turn").text, std::string("0 0 90"));
    CHECK_EQ(w.store().read(kind("ship"), "ship_a", 44)->values.at("mounts").rows[0].at("turn").text, std::string("0 0 0"));
    // a second change stays in the same file
    w.save(w.store().edit(kind("ship"), "ship_b", {{"mounts", turned(w.store(), "ship_b", "con_turret_01", "0 0 45")}}, 44));
    CHECK_EQ(w.store().read(kind("ship"), "ship_b", 44)->values.at("mounts").rows[0].at("turn").text, std::string("0 0 45"));
    auto c = w.store().project_changes(44);
    CHECK_EQ(c.size(), std::size_t(1));
    w.save(w.store().remove(kind("ship"), "ship_b"));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/ship_b.xml"));
    CHECK(!std::filesystem::exists(w.root / "mod/index/components.xml"));
}

// changed first and copied then: the copy is a ship of its own, whatever becomes of the original afterwards
TEST(entity_copy_of_a_changed_ship_keeps_its_places) {
    World w;
    add_turrets(w);
    auto rows = [&](const char* id) { return w.store().read(kind("ship"), id, 44)->values.at("mounts"); };
    const auto as_in_the_game = rows("ship_a");
    auto v = turned(w.store(), "ship_a", "con_turret_01", "0 0 90");
    v.rows.push_back({{"name", val("con_x4kit_weapon_01")}, {"tags", val("weapon small")}, {"group", val("")}, {"x", val("4")}, {"y", val("5")}, {"z", val("6")}, {"turn", val("0 0 0")}});
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", v}}, 44));
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", as_in_the_game}}, 44));
    CHECK_EQ(rows("ship_a").rows.size(), as_in_the_game.rows.size());
    CHECK_EQ(rows("ship_b").rows.size(), as_in_the_game.rows.size() + 1);
    CHECK_EQ(rows("ship_b").rows[0].at("turn").text, std::string("0 0 90"));
    w.save(w.store().remove(kind("ship"), "ship_b"));
    CHECK(w.store().project_changes(44).empty());
    CHECK(!std::filesystem::exists(w.root / "mod/index/components.xml"));
    // an unchanged one is copied as before: the copy shares the model file until it is changed
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_c", "Nova III", 44));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/ship_c.xml"));
}

TEST(entity_weapon_firing_angle) {
    World w;
    add_turrets(w);
    auto d = w.store().read(kind("weapon"), "turret_t", 44);
    CHECK_EQ(d->values.at("tilt_min").text + " " + d->values.at("tilt_max").text, std::string("-10 90"));
    CHECK(d->values.at("turns").present);
    CHECK(d->values.at("yaw_min").text.empty());
    auto save = [&](std::vector<x4::EntityChange> c) { return w.save(w.store().edit(kind("weapon"), "turret_t", c, 44)); };
    CHECK_EQ(save({{"tilt_max", val("45")}}), std::size_t(1));
    save({{"yaw_max", val("60")}});  // one end alone: its mirror goes with it
    d = w.store().read(kind("weapon"), "turret_t", 44);
    CHECK_EQ(d->values.at("yaw_min").text + " " + d->values.at("yaw_max").text, std::string("-60 60"));
    const auto doc = w.store().document("assets/turret_t.xml");
    const auto r = x4::turning_range(doc->select_node("//component").node());
    CHECK(r.turns && r.tilts && r.yaw && (*r.yaw)[0] == -60 && r.tilt && (*r.tilt)[1] == 45);
    CHECK(r.at[1] == 3 && r.at[2] == 0);  // as high as the gun, over the middle of the base
    CHECK_EQ(r.tilt_at[1], 3.0f);
    pugi::xml_document two;  // its muzzles hang on the part that tilts, which stands on the one that turns
    two.load_string("<component><connections><connection name='a'><offset><position y='1'/></offset><parts><part name='base'/></parts><restrictions><restriction type='rotation_y'/></restrictions></connection>"
                    "<connection name='b' parent='base'><offset><position y='2' z='1'/></offset><parts><part name='gun'/></parts><restrictions><restriction type='rotation_x'/></restrictions></connection>"
                    "<connection name='c' parent='gun' tags='laser '><offset><position x='-1' z='5'/></offset></connection><connection name='d' parent='gun' tags='laser'><offset><position x='1' z='5'/></offset></connection>"
                    "<connection name='e' parent='gun' tags='laserless'/></connections></component>");
    const auto g = x4::turning_range(two.first_child());
    CHECK_EQ(g.muzzles.size(), std::size_t(2));
    CHECK(g.muzzles[0] == (std::array<float, 3>{-1, 3, 6}) && g.tilt_at == (std::array<float, 3>{0, 3, 1}) && g.at == (std::array<float, 3>{0, 3, 0}));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(3));
    CHECK_THROWS(save({{"yaw_min", val("70")}}));  // above its other end
    CHECK_THROWS(save({{"yaw_min", val("700")}}));
    // all around again, and the game's own: nothing is left
    save({{"yaw_min", val("")}, {"yaw_max", val("")}});
    CHECK_EQ(save({{"tilt_max", val("90")}}), std::size_t(0));
}

// two guns with one bullet, and a launcher
static void add_guns(World& w) {
    std::vector<x4::CatalogInput> in;
    const std::string effects = "<effects><effect name='impact_b'/><effect name='impact_a'/><effect name='rocket_flash'/></effects>";
    auto add = [&](const std::string& path, const std::string& text) {
        const auto src = "src/g" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/effects.xml", effects);
    std::string wares, index;
    auto macro = [&](const std::string& name, const std::string& text) {
        index += "<entry name='" + name + "' value='assets\\macros\\" + name + "'/>";
        add("assets/macros/" + name + ".xml", "<macros><macro name='" + name + "' " + text + "</macro></macros>");
    };
    for (auto [id, shot] : {std::pair("weapon_a", "bullet_a_macro"), std::pair("weapon_b", "bullet_a_macro"), std::pair("weapon_m", "missile_a_macro")}) {
        wares += std::string("<ware id='") + id + "' name='{20101,1}' transport='equipment'><component ref='" + id + "_macro'/></ware>";
        macro(std::string(id) + "_macro", std::string("class='weapon'><properties><bullet class='") + shot + "'/></properties>");
    }
    macro("bullet_a_macro", "class='bullet'><properties><bullet speed='100' lifetime='2'/><reload rate='4'/><damage value='10'/></properties>");
    macro("missile_a_macro", "class='missile'><properties><missile range='5000'/><explosiondamage value='300'/><reload time='2'/></properties>");
    add("libraries/wares.xml", "<wares>" + wares + "</wares>");
    add("index/macros.xml", "<index>" + index + "</index>");
    add("index/components.xml", "<index/>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
}

TEST(entity_weapon_projectile) {
    World w;
    add_guns(w);
    auto of = [&](const char* id, const char* key) { return w.store().read(kind("weapon"), id, 44)->values.at(key).text; };
    auto save = [&](const char* id, std::vector<x4::EntityChange> c) { return w.save(w.store().edit(kind("weapon"), id, c, 44)); };
    CHECK_EQ(of("weapon_a", "shot_damage") + " " + of("weapon_a", "shot_rate") + " " + of("weapon_m", "missile_damage"), std::string("10 4 300"));
    auto same = w.store().same_shot(kind("weapon"), "weapon_a", 44);
    CHECK(same.size() == 1 && same[0].id == "weapon_b");
    CHECK(w.store().same_shot(kind("weapon"), "weapon_m", 44).empty());
    CHECK_EQ(save("weapon_a", {{"shot_damage", val("25")}, {"shot_shield", val("5")}}), std::size_t(2));
    CHECK_EQ(of("weapon_b", "shot_damage"), std::string("25"));  // the same file
    CHECK(w.store().read(kind("weapon"), "weapon_a", 44)->summary.modified);
    auto changes = w.store().project_changes(44);
    CHECK_EQ(changes.size(), std::size_t(4));  // two values, each of both guns
    CHECK_EQ(changes[0].field + " " + changes[0].before + " " + changes[0].after, std::string("shot_damage 10 25"));
    const auto table = w.store().table(kind("weapon"), {"shot_damage"}, 44);
    CHECK(table.rows[0].values[0].text == "25" && table.rows[0].game[0].text == "10" && table.rows[0].summary.modified);
    // what the other sort of projectile has
    CHECK_THROWS(save("weapon_m", {{"shot_speed", val("5")}}));
    CHECK_THROWS(save("weapon_a", {{"missile_range", val("5")}}));
    CHECK_THROWS(save("weapon_a", {{"shot_damage", val("-5")}}));
    // the game's own again: nothing is left
    CHECK_EQ(save("weapon_a", {{"shot_damage", val("10")}, {"shot_shield", val("")}}), std::size_t(0));
    CHECK(w.store().project_changes(44).empty());
}

TEST(entity_duplicated_weapon_gets_its_own_projectile) {
    World w;
    add_guns(w);
    auto of = [&](const char* id, const char* key) { return w.store().read(kind("weapon"), id, 44)->values.at(key).text; };
    w.save(w.store().duplicate(kind("weapon"), "weapon_a", "weapon_own", "Mine", 44));
    CHECK(w.store().same_shot(kind("weapon"), "weapon_own", 44).empty());
    w.save(w.store().edit(kind("weapon"), "weapon_own", {{"shot_damage", val("99")}, {"shot_rate", val("8")}}, 44));
    w.save(w.store().edit(kind("weapon"), "weapon_own", {{"shot_damage", val("98")}}, 44));  // (stays in that file)
    CHECK_EQ(of("weapon_own", "shot_damage") + " " + of("weapon_own", "shot_rate") + " " + of("weapon_a", "shot_damage"), std::string("98 8 10"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(1));  // it is new, that says it all
    CHECK(std::filesystem::exists(w.root / "mod/assets/macros/bullet_weapon_own_macro.xml"));
    w.save(w.store().remove(kind("weapon"), "weapon_own"));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/macros/bullet_weapon_own_macro.xml"));
    CHECK(!std::filesystem::exists(w.root / "mod/index/macros.xml"));
    // a missile is a ware of its own: it stays the game's
    w.save(w.store().duplicate(kind("weapon"), "weapon_m", "weapon_n", "Mine", 44));
    CHECK_EQ(w.store().same_shot(kind("weapon"), "weapon_n", 44).size(), std::size_t(1));
    w.save(w.store().edit(kind("weapon"), "weapon_n", {{"missile_damage", val("400")}}, 44));
    CHECK_EQ(of("weapon_m", "missile_damage"), std::string("400"));
}

// a changed gun, copied: the copy keeps the projectile as it was then
TEST(entity_copy_of_a_changed_weapon_keeps_its_projectile) {
    World w;
    add_guns(w);
    auto of = [&](const char* id) { return w.store().read(kind("weapon"), id, 44)->values.at("shot_damage").text; };
    w.save(w.store().edit(kind("weapon"), "weapon_a", {{"shot_damage", val("99")}}, 44));
    w.save(w.store().duplicate(kind("weapon"), "weapon_a", "weapon_own", "Mine", 44));
    w.save(w.store().edit(kind("weapon"), "weapon_a", {{"shot_damage", val("10")}}, 44));
    CHECK_EQ(of("weapon_a") + " " + of("weapon_own"), std::string("10 99"));
}

TEST(entity_a_store_takes_over_what_a_save_did_not_touch) {
    World w;
    const auto base = w.base;
    auto view = [&] {
        x4::GameFsOptions o;
        o.game = w.root;
        o.extension_folders = {w.root / "mod"};
        return std::shared_ptr<const x4::GameFs>(x4::GameFs::open(o, base.get()));
    };
    auto store = [&](std::shared_ptr<const x4::GameFs> g) {
        return std::make_unique<x4::EntityStore>(g, base, std::make_shared<const x4::AssetIndex>(x4::AssetIndex::load(*g)), "my_mod",
                                                 [g](int l) { return std::make_shared<const x4::TextDb>(x4::TextDb::load(*g, l)); });
    };
    auto before = store(view());
    const auto wares = before->document("libraries/wares.xml"), old = before->document("libraries/wares.xml", false), icons = before->document("libraries/icons.xml");
    w.put("mod/libraries/wares.xml", "<diff><add sel=\"/wares\"><ware id='fresh'/></add></diff>");
    auto after = store(view());
    after->take_over(*before);
    CHECK(after->document("libraries/icons.xml") == icons);
    CHECK(after->document("libraries/wares.xml", false) == old);
    CHECK(after->document("libraries/wares.xml") != wares);
    CHECK(bool(after->document("libraries/wares.xml")->select_node("//ware[@id='fresh']")));
    // and back: the patched one is not carried on when the patch goes
    std::filesystem::remove(w.root / "mod/libraries/wares.xml");
    auto last = store(view());
    last->take_over(*after);
    CHECK(!last->document("libraries/wares.xml")->select_node("//ware[@id='fresh']"));
}

// --- reports, and clusters two mods put in one place

namespace {
// a mod by somebody else with one cluster (a sector, a zone, a gate in it) and a gate from Cluster_01 to it, whose near end
// stands in the game's zone; `own_gate`: it uses the game's gate there instead of one of its own
void other_mod(World& w, const std::string& dir, const std::string& cluster, const char* x, const char* z, bool own_gate = true) {
    const std::string at = "ext/" + dir + "/", maps = at + "maps/xu_ep2_universe/", near = own_gate ? dir + "_g" : "g", sector = cluster + "_" + dir, zone = "Zone_" + sector;
    w.put(at + "content.xml", "<content id='" + dir + "' name='Mod " + dir + "' enabled='1'/>");
    w.put(maps + "galaxy.xml",
          "<diff><add sel=\"/macros/macro[@name='XU_EP2_universe_macro']/connections\"><connection name='" + cluster + "_connection' ref='clusters'><offset><position x='" + x +
              "' y='0' z='" + z + "'/></offset><macro ref='" + cluster + "_macro' connection='galaxy'/></connection>"
              "<connection name='" + dir + "_gate' ref='destination' path='../Cluster_01_connection/S1_connection/z/" + near + "'><macro connection='destination' path='../../../" + cluster +
              "_connection/" + dir + "_connection/Z/g'/></connection></add></diff>");
    w.put(maps + "clusters.xml", "<diff><add sel='/macros'><macro name='" + cluster + "_macro' class='cluster'><connections><connection name='" + dir +
                                     "_connection' ref='sectors'><macro ref='" + sector + "_macro'/></connection></connections></macro></add></diff>");
    w.put(maps + "zones.xml", "<diff><add sel='/macros'><macro name='" + sector + "_macro' class='sector'><connections><connection name='Z' ref='zones'><macro ref='" + zone +
                                  "_macro'/></connection></connections></macro><macro name='" + zone + "_macro' class='zone'><connections><connection name='g' ref='gates'/></connections></macro></add>" +
                                  (own_gate ? "<add sel=\"/macros/macro[@name='Zone_A_macro']/connections\"><connection name='" + near + "' ref='gates'/></add>" : "") + "</diff>");
    w.put(at + "index/macros.xml", "<diff><add sel='/index'><entry name='" + sector + "_macro' value='maps\\xu_ep2_universe\\zones'/></add></diff>");
}
// the gates in the game's zone, the near ends
int near_gates(const World& w, const std::string& name) {
    return static_cast<int>(w.store().document("maps/xu_ep2_universe/zones.xml")->select_nodes(("//macro[@name='Zone_A_macro']/connections/connection[@name='" + name + "']").c_str()).size());
}
int connections(const World& w, const std::string& name) {
    return static_cast<int>(w.store().document("maps/xu_ep2_universe/galaxy.xml")->select_nodes(("//connection[@name='" + name + "']").c_str()).size());
}
}  // namespace

TEST(report_clusters_of_two_mods_in_one_place) {
    World w;
    CHECK(x4::cluster_clashes(w.store(), 44).empty());
    other_mod(w, "aa", "Cluster_70", "30000000", "0");
    other_mod(w, "bb", "Cluster_71", "30000100", "10");  // (nobody places them to the metre)
    other_mod(w, "cc", "Cluster_72", "45000000", "8660000");  // a neighbour
    w.reload();
    const auto found = x4::cluster_clashes(w.store(), 44);
    CHECK_EQ(found.size(), std::size_t(1));
    CHECK_EQ(found[0].a.owner + " " + found[0].b.owner, std::string("aa bb"));
    CHECK(!found[0].same_macro && found[0].a.removable && found[0].b.removable);

    w.save(x4::take_out_cluster(w.store(), "Cluster_70_connection", 0).files);
    CHECK(x4::cluster_clashes(w.store(), 44).empty());
    CHECK_EQ(connections(w, "Cluster_70_connection") + connections(w, "aa_gate"), 0);
    CHECK_EQ(connections(w, "Cluster_71_connection") + connections(w, "bb_gate") + connections(w, "Gate"), 3);
    CHECK_EQ(near_gates(w, "aa_g"), 0);  // (it would stand there dead)
    CHECK_EQ(near_gates(w, "bb_g") + near_gates(w, "g"), 2);
    CHECK_THROWS(x4::take_out_cluster(w.store(), "Cluster_70_connection", 0));  // it is gone

    CHECK(x4::load_after(w.root / "mod", "aa"));
    CHECK(!x4::load_after(w.root / "mod", "aa"));  // said once
    pugi::xml_document content;
    CHECK(static_cast<bool>(content.load_file((w.root / "mod/content.xml").c_str())));
    CHECK_EQ(std::string(content.select_node("/content/dependency[@id='aa']").node().attribute("optional").value()), std::string("true"));
}

TEST(report_the_same_cluster_from_two_mods) {
    for (int nth : {0, 1}) {
        World w;
        other_mod(w, "aa", "Cluster_70", "30000000", "0");
        other_mod(w, "bb", "Cluster_70", "60000000", "0");
        w.reload();
        const auto found = x4::cluster_clashes(w.store(), 44);
        CHECK_EQ(found.size(), std::size_t(1));
        CHECK(found[0].same_macro);
        CHECK_EQ(found[0].a.owner + " " + found[0].b.owner, std::string("aa bb"));
        w.save(x4::take_out_cluster(w.store(), "Cluster_70_connection", nth).files);
        CHECK(x4::cluster_clashes(w.store(), 44).empty());
        CHECK_EQ(connections(w, "Cluster_70_connection"), 1);
        CHECK_EQ(connections(w, "aa_gate") + connections(w, "bb_gate"), 2);  // both still lead somewhere
        const auto galaxy = w.store().document("maps/xu_ep2_universe/galaxy.xml");
        const auto left = galaxy->select_node("//connection[@name='Cluster_70_connection']/offset/position").node();
        CHECK_EQ(std::string(left.attribute("x").value()), std::string(nth ? "30000000" : "60000000"));
    }
}

TEST(report_a_cluster_goes_and_the_games_gate_stays) {
    World w;
    other_mod(w, "aa", "Cluster_70", "30000000", "0", false);
    other_mod(w, "bb", "Cluster_71", "30000000", "0");
    // a third mod's gate to the cluster, in that mod's own file
    w.put("ext/cc/content.xml", "<content id='cc' enabled='1'/>");
    w.put("ext/cc/maps/xu_ep2_universe/galaxy.xml", "<diff><add sel=\"/macros/macro/connections\"><connection name='cc_gate' ref='destination' path='../Cluster_70_connection/aa_connection/Z/g'>"
          "<macro connection='destination' path='../../../Cluster_01_connection/S1_connection/z/cc_g'/></connection></add></diff>");
    w.put("ext/cc/maps/xu_ep2_universe/zones.xml", "<diff><add sel=\"/macros/macro[@name='Zone_A_macro']/connections\"><connection name='cc_g' ref='gates'/></add></diff>");
    w.reload();
    auto out = x4::take_out_cluster(w.store(), "Cluster_70_connection", 0);
    CHECK_EQ(out.after.size(), std::size_t(2));
    CHECK_EQ(out.after.back(), std::string("cc"));
    w.save(std::move(out.files));
    CHECK_EQ(connections(w, "aa_gate") + connections(w, "cc_gate") + near_gates(w, "cc_g"), 0);
    CHECK_EQ(near_gates(w, "g") + near_gates(w, "bb_g"), 2);
    // "My mod" tells the cluster and the two gates, not the map files, and puts a gate back with its near end
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(3));
    w.save(w.store().put_back(kind("clusterposition"), "Cluster_70_connection"));
    CHECK_EQ(connections(w, "cc_gate") + near_gates(w, "cc_g") + connections(w, "aa_gate"), 3);  // all at once
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(0));
}

TEST(map_delete_a_cluster_of_the_game_and_put_it_back) {
    World w;
    w.put("mod/libraries/god.xml", "<diff><add sel='/god/stations'><station id='mine'><location class='sector' macro='cluster_01_sector001_macro'/></station></add></diff>");
    w.reload();
    const auto u = x4::cluster_uses(w.store(), "cluster_01_macro", 44);
    CHECK_EQ(u.connection, std::string("Cluster_01_connection"));
    CHECK_EQ(u.owner, std::string());
    CHECK_EQ(u.gates, 1);
    CHECK_EQ(u.own.size(), 1u);
    CHECK_EQ(u.stations.size(), std::size_t(2));
    CHECK_EQ(u.cut_off.size(), std::size_t(1));
    CHECK_EQ(u.keys.size(), std::size_t(3));
    CHECK_THROWS(x4::cluster_uses(w.store(), "nowhere", 44));
    auto out = x4::take_out_cluster(w.store(), "Cluster_01_connection", 0);
    CHECK(out.after.empty());
    w.save(std::move(out.files));
    CHECK_EQ(connections(w, "Cluster_01_connection") + connections(w, "Gate"), 0);
    CHECK(!w.store().document("libraries/god.xml")->select_node("//station[@id='a' or @id='mine']"));
    w.save(w.store().put_back(kind("clusterposition"), "Cluster_01_connection"));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(0));
    // of two neighbours the gate comes with the second
    w.save(x4::take_out_cluster(w.store(), "Cluster_01_connection", 0).files);
    w.save(x4::take_out_cluster(w.store(), "Cluster_02_connection", 0).files);
    w.save(w.store().put_back(kind("clusterposition"), "Cluster_01_connection"));
    CHECK_EQ(connections(w, "Gate"), 0);
    w.save(w.store().put_back(kind("clusterposition"), "Cluster_02_connection"));
    CHECK_EQ(connections(w, "Gate"), 1);
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(0));
}

TEST(report_a_mod_on_a_place_of_the_game) {
    World w;
    other_mod(w, "aa", "Cluster_70", "15000000", "8660000");
    w.reload();
    const auto found = x4::cluster_clashes(w.store(), 44);
    CHECK_EQ(found.size(), std::size_t(1));
    CHECK(found[0].a.owner.empty() && !found[0].a.removable && found[0].b.removable);
}

TEST(report_tables) {
    World w;
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("20")}}, 49));
    const auto s = w.store();
    for (auto& id : x4::report_ids()) {
        const auto r = x4::make_report(s, id, 49);
        CHECK(!r.columns.empty());
        for (auto& row : r.rows) CHECK_EQ(row.cells.size(), r.columns.size());
    }
    CHECK_THROWS(x4::make_report(s, "nothing", 49));
    auto cell = [&](const x4::Report& r, const std::string& row, const char* column) {
        for (auto& x : r.rows)
            if (x.id == row)
                for (std::size_t i = 0; i < r.columns.size(); ++i)
                    if (r.columns[i].key == column) return x.cells[i];
        CHECK(false);
        return x4::ReportCell{};
    };
    const auto economy = x4::make_report(s, "economy", 49);
    for (auto& row : economy.rows) CHECK_EQ(row.mine, row.id == "cells");
    CHECK(cell(economy, "cells", "price").number == 20);
    const auto factions = x4::make_report(s, "factions", 49);
    CHECK_EQ(factions.galaxy, std::string(x4::kGalaxyMacro));
    CHECK(cell(factions, "argon", "sectors").number == 1);
    CHECK(cell(x4::make_report(s, "balance:ship", 49), "ship_a", "hull").number == 3100);
}

TEST(report_reckons_beams_as_the_page_does) {
    World w;
    add_guns(w);
    auto of = [&](const char* id, std::size_t cell) {
        for (auto& r : x4::make_report(w.store(), "balance:weapon", 44).rows)
            if (r.id == id) return r.cells.at(cell).number.value_or(-1);
        return -2.0;
    };
    CHECK_EQ(of("weapon_a", 2), 40.0);
    CHECK_EQ(of("weapon_a", 4), 200.0);
    // a beam burns its two seconds without a break, and what counts without a shield is part of the total
    w.put("mod/assets/macros/bullet_a_macro.xml", "<diff><add sel='//bullet' type='@attach'>1</add><add sel='//bullet' type='@range'>500</add><add sel='//damage' type='@noshield'>30</add></diff>");
    w.reload();
    CHECK_EQ(of("weapon_a", 3), 80.0);
    CHECK_EQ(of("weapon_a", 2), 40.0);
    CHECK_EQ(of("weapon_a", 4), 500.0);
}

TEST(entity_equipment_is_told_by_more_than_its_id) {
    pugi::xml_document d;
    d.load_string("<w><ware id='sg_railgun' tags='equipment weapon'><component ref='a'/></ware><ware id='sg_staff' group='turrets'><component ref='a'/></ware>"
                  "<ware id='sg_bubble' tags='equipment'><component ref='shield_sg_macro'/></ware><ware id='sg_drive' tags='engine equipment'><component ref='a'/></ware>"
                  "<ware id='shield_x'/><ware id='weaponcomponents' tags='container economy' group='hightech'><component ref='a'/></ware><ware id='mod_weapon' tags='weapon weaponmod'/></w>");
    std::string got;
    for (auto w : d.first_child()) {
        for (auto k : {"weapon", "shield", "engine"})
            if (x4::find_entity_kind(k)->accept(w)) got += std::string(k) + " ";
        got += "|";
    }
    CHECK_EQ(got, std::string("weapon |weapon |shield |engine |shield |||"));
}

// what the game tells by a name of its own, a mod may call anything (the whole range on the game's data: x4kit-strangers)
TEST(entity_of_a_mod_needs_no_name_of_the_games) {
    pugi::xml_document d;
    d.load_string("<w><ware id='zq1' group='software' transport='equipment'/><ware id='zq2' transport='software'/><ware id='zq3' tags='crafting equipmentmod' transport='inventory'/>"
                  "<ware id='mod_ship_x' tags='crafting equipmentmod'/><ware id='zq4' tags='container economy'/></w>");
    std::string got;
    for (auto w : d.first_child()) {
        for (auto k : {"software", "shipmod", "enginemod"})
            if (const auto& kind = *x4::find_entity_kind(k); kind.accept(w) || (kind.of_mod && kind.of_mod(w))) got += std::string(k) + " ";
        got += "|";
    }
    CHECK_EQ(got, std::string("software |software |shipmod enginemod |shipmod ||"));

    pugi::xml_document s;
    s.load_string("<macros><macro class='ship_l'><connections><connection ref='con_dock'><macro ref='dock_a'/></connection><connection ref='con_cockpit'><macro ref='zq5' connection='c'/></connection>"
                  "<connection ref='con_cockpit_02'><macro ref='cockpit_x'/></connection></connections></macro><macro class='ship_s'><connections><connection ref='con_cockpit'><macro ref='zq5'/></connection></connections></macro></macros>");
    got.clear();
    for (auto& c : s.select_nodes("//connection")) got += x4::holds_bridge(c.node()) ? "1" : "0";
    CHECK_EQ(got, std::string("0100"));

    // a file of a mod outside of "macros", with two of them in it: found, and each keeps to itself
    x4::IndexTable t;
    t.add("zq6", "extensions\\other\\stuff\\things", "other");
    t.add("zq*", "assets\\any\\*", "");
    CHECK(t.leads_to("extensions/other/stuff/things.xml") && !t.leads_to("extensions/other/stuff/else.xml"));
}

// what a modification of a mod is for says equipmentmods.xml; one that stands nowhere there may be for anything
TEST(entity_modification_of_a_mod_is_for_what_names_it) {
    World w;
    w.put("mod/libraries/wares.xml", "<diff><add sel='/wares'><ware id='mod_zq_agility' tags='crafting equipmentmod' transport='inventory'/><ware id='mod_zq_new' tags='crafting equipmentmod' transport='inventory'/></add></diff>");
    w.put("mod/libraries/equipmentmods.xml", "<diff><add sel='/equipmentmods'><engine><rotationthrust ware='mod_zq_agility' quality='1'/></engine></add></diff>");
    w.reload();
    std::string got;
    for (auto k : {"shipmod", "enginemod", "shieldmod", "weaponmod"}) {
        for (auto& s : w.store().list(*x4::find_entity_kind(k), 44))
            if (s.id.starts_with("mod_zq")) got += s.id.substr(7) + " ";
        got += "|";
    }
    CHECK_EQ(got, std::string("new |agility new |new |new |"));
}

// thousands of effects of a mod: those a gun has come first, then the game's, then the rest
TEST(entity_effects_in_use_come_first) {
    World w;
    add_guns(w);
    w.put("mod/libraries/effects.xml", "<diff><add sel='/effects' pos='prepend'><effect name='zq_shield_1'/><effect name='zq_flash'/></add></diff>");
    w.put("mod/assets/macros/bullet_a_macro.xml", "<diff><add sel='//macro/properties'><effects><launch ref='zq_flash'/></effects></add></diff>");
    w.reload();
    std::string got;
    for (auto& s : w.store().list(*x4::find_entity_kind("shoteffect"), 44)) got += s.id + " ";
    CHECK_EQ(got, std::string("zq_flash impact_b impact_a zq_shield_1 "));  // (no gun has the game's "rocket_flash")

    // one of the game's called in another way is there to pick as soon as a gun has it, as those of its missile launchers
    w.put("mod/assets/macros/bullet_a_macro.xml", "<diff><add sel='//macro/properties'><effects><launch ref='rocket_flash'/></effects></add></diff>");
    w.reload();
    CHECK_EQ(w.store().list(*x4::find_entity_kind("shoteffect"), 44).front().id, std::string("rocket_flash"));
}

// a mod names its zones as it likes: the sector is told by the map, and one that no map has stays unknown
TEST(entity_finds_the_sector_of_a_zone_on_the_map) {
    World w;
    w.put("mod/libraries/mapdefaults.xml", "<diff><add sel='/defaults'><dataset macro='zq_clusterfar_sector001_macro'><properties><identification name='Far'/></properties></dataset></add></diff>");
    w.put("mod/index/macros.xml", "<diff><add sel='/index'><entry name='zq_clusterfar_sector*' value='extensions\\my_mod\\maps\\zq\\sectors'/></add></diff>");
    w.put("mod/maps/zq/sectors.xml", "<macros><macro name='zq_clusterfar_sector001_macro' class='sector'><connections><connection name='a' ref='zones'><macro ref='ZQ_harbour_macro' connection='sector'/></connection>"
                                     "</connections></macro></macros>");
    w.reload();
    const auto& kind = *x4::find_entity_kind("sector");
    const auto found = w.store().read(kind, "zq_harbour_macro", 44);
    CHECK(found && found->summary.name == "Far");
    CHECK(!w.store().read(kind, "zq_elsewhere_macro", 44));
}

// another mod made with X4Kit: its imported ship is a ship like any other, no cockpit borrowed from an import
TEST(entity_ship_imported_by_another_mod_shows_its_places) {
    World w;
    const std::string at = "ext/other/";
    w.put(at + "content.xml", "<content id='other' version='100' name='Other' enabled='1' save='0'/>");
    w.put(at + "libraries/wares.xml", "<diff><add sel='/wares'><ware id='ship_own_m_far' name='Far' transport='ship' tags='ship'><component ref='ship_own_m_far_macro'/></ware></add></diff>");
    w.put(at + "index/macros.xml", "<diff><add sel='/index'><entry name='ship_own_m_far_macro' value='extensions\\other\\far_macro'/></add></diff>");
    w.put(at + "index/components.xml", "<diff><add sel='/index'><entry name='ship_own_m_far' value='extensions\\other\\far'/></add></diff>");
    w.put(at + "far_macro.xml", "<macros><macro name='ship_own_m_far_macro' class='ship_m'><component ref='ship_own_m_far'/><properties><hull max='5'/></properties></macro></macros>");
    w.put(at + "far.xml", "<components><component name='ship_own_m_far' class='ship_m'><connections><connection name='con_engine_01' tags='engine medium'><offset><position x='1' y='2' z='3'/></offset></connection>"
                          "</connections></component></components>");
    w.reload();
    const auto& kind = *x4::find_entity_kind("ship");
    const auto d = w.store().read(kind, "ship_own_m_far", 44);
    CHECK(d && d->values.contains("mounts"));
    if (!d || !d->values.contains("mounts")) return;
    auto mounts = d->values.at("mounts");
    CHECK_EQ(mounts.rows.size(), std::size_t(1));
    mounts.rows.at(0)["x"].text = "7";
    CHECK(!w.store().edit(kind, "ship_own_m_far", {{"mounts", mounts}}, 44).empty());
}

// the list and the page of a thing name the same size, whatever a mod calls it
TEST(entity_page_and_list_agree_on_the_size) {
    World w;
    w.put("mod/libraries/wares.xml", "<diff><add sel='/wares'><ware id='zq_bc304' name='Mine' transport='ship' tags='ship'><component ref='zq_bc304_macro'/></ware></add></diff>");
    w.put("mod/index/macros.xml", "<diff><add sel='/index'><entry name='zq_bc304_macro' value='extensions\\my_mod\\stuff\\zq'/></add></diff>");
    w.put("mod/stuff/zq.xml", "<macros><macro name='zq_bc304_macro' class='ship_l'><properties><hull max='5'/></properties></macro></macros>");
    w.reload();
    const auto& kind = *x4::find_entity_kind("ship");
    std::string listed;
    for (auto& s : w.store().list(kind, 44))
        if (s.id == "zq_bc304") listed = s.group;
    CHECK_EQ(listed, std::string("Large (L)"));
    CHECK_EQ(w.store().read(kind, "zq_bc304", 44)->summary.group, listed);
}

TEST(report_counts_no_more_barrels_than_muzzles) {
    World w;
    add_guns(w);
    auto damage = [&] {
        w.reload();
        for (auto& r : x4::make_report(w.store(), "balance:weapon", 44).rows)
            if (r.id == "weapon_a") return r.cells.at(3).number.value_or(-1);
        return -2.0;
    };
    w.put("mod/assets/macros/bullet_a_macro.xml", "<diff><add sel='//bullet' type='@amount'>8</add><add sel='//bullet' type='@barrelamount'>2</add></diff>");
    CHECK_EQ(damage(), 160.0);  // a model that cannot be read says nothing
    w.put("mod/assets/macros/weapon_a_macro.xml", "<diff><add sel='//macro' pos='prepend'><component ref='gun_a'/></add></diff>");
    w.put("mod/index/components.xml", "<diff><add sel='/index'><entry name='gun_a' value='extensions\\my_mod\\assets\\gun_a'/></add></diff>");
    w.put("mod/assets/gun_a.xml", "<components><component name='gun_a'><connections><connection name='a' tags='laser '/><connection name='b' tags='part laserless'/></connections></component></components>");
    CHECK_EQ(damage(), 80.0);
    w.put("mod/assets/gun_a.xml", "<components><component name='gun_a'><connections><connection name='a' tags='laser '/><connection name='b' tags='part laser'/></connections></component></components>");
    CHECK_EQ(damage(), 160.0);
    // a gun asks for `laser` alone, a missile launcher for `rocket` alone; without any one barrel fires
    w.put("mod/assets/gun_a.xml", "<components><component name='gun_a'><connections><connection name='a' tags='laser '/><connection name='b' tags='rocket'/></connections></component></components>");
    CHECK_EQ(damage(), 80.0);
    CHECK_EQ(x4::count_muzzles(w.store().game(), w.store().index(), "weapon_a_macro").value_or(-1), 1);
    w.put("mod/assets/gun_a.xml", "<components><component name='gun_a'><connections><connection name='b' tags='rocket'/><connection name='c' tags='rocket'/></connections></component></components>");
    CHECK_EQ(damage(), 80.0);
    CHECK_EQ(x4::count_muzzles(w.store().game(), w.store().index(), "weapon_a_macro").value_or(-1), 0);
    w.put("mod/assets/macros/weapon_a_macro.xml", "<diff><replace sel='//macro/@class'>missilelauncher</replace><add sel='//macro' pos='prepend'><component ref='gun_a'/></add></diff>");
    w.reload();
    CHECK_EQ(x4::count_muzzles(w.store().game(), w.store().index(), "weapon_a_macro").value_or(-1), 2);
}

TEST(report_counts_imported_ships) {
    World w;
    w.put("mod/libraries/wares.xml", "<diff><add sel='/wares'><ware id='ship_own_s_mine' name='Mine' transport='ship'><component ref='ship_a_macro'/></ware></add></diff>");
    w.reload();
    CHECK(!w.store().read(kind("ship"), "ship_own_s_mine", 44)->values.contains("pads"));  // (a missing column once broke the whole table)
    CHECK_EQ(x4::make_report(w.store(), "balance:ship", 44).rows.size(), std::size_t(2));
}

TEST(galaxy_remembered_from_another_mod) {
    const std::string main(x4::kGalaxyMacro);
    CHECK_EQ(x4::chosen_galaxy({{"swi_galaxy_macro", 6}}, main), std::string("swi_galaxy_macro"));  // no start uses the game's own any more
    CHECK_EQ(x4::chosen_galaxy({{"swi_galaxy_macro", 6}, {main, 1}}, "XU_EP2_Universe_Macro"), main);
    CHECK_EQ(x4::chosen_galaxy({{"swi_galaxy_macro", 6}, {main, 1}}, ""), std::string("swi_galaxy_macro"));
    CHECK_EQ(x4::chosen_galaxy({}, "gone_macro"), main);
}

TEST(report_modules_are_no_wares) {
    World w;
    w.put("mod/libraries/wares.xml", "<diff><add sel='/wares'><ware id='struct_own_01' transport='container' tags='module'><component ref='ship_a_macro'/></ware></add></diff>");
    w.reload();
    for (auto& e : w.store().list(kind("ware"), 49)) CHECK(e.id != "struct_own_01");
}

TEST(report_what_a_mod_leaves_open) {
    World w;
    CHECK(x4::find_gaps(w.store(), 49).empty());  // the game's own are no business of the mod
    x4::EntityValue recipe = w.store().read(kind("ware"), "cells", 49)->values["production"];
    recipe.rows.at(0)["ingredients"].rows.at(0)["ware"] = val("gone");
    w.save(w.store().edit(kind("ware"), "cells", {{"production", recipe}}, 49));
    const auto gaps = x4::find_gaps(w.store(), 49);
    bool gone = false;
    for (auto& g : gaps) gone |= g.serious && g.id == "cells" && g.message.text == "%1 does not exist." && g.message.args.at(0) == "gone";
    CHECK(gone);
    CHECK_EQ(gaps.size(), std::size_t(2));  // (and the method's name, which this small game does not have either)
}

// who names an entity, and what of that a removal breaks
TEST(uses_of_entities) {
    World w;
    auto told = [&](const char* k, const char* id) {
        std::string out;
        const auto all = w.store().uses(k, id, 44);
        for (auto& u : all.uses) out += (out.empty() ? "" : " ") + (u.kind.empty() ? "?" : u.kind) + ":" + u.id + (u.by_macro && all.macro_stays ? "~" : "");
        return out;
    };
    // a recipe's ingredient, what a module goes with, a region's resource; not the ware itself
    CHECK_EQ(told("ware", "ice"), std::string("ware:cells moduleplan:prod_a region:rocks"));
    CHECK_EQ(told("ware", "cells"), std::string("research:seta"));
    CHECK_EQ(told("research", "seta"), std::string());  // (the modification of that id is the ware itself)
    // a faction by its own word only: the race of the same name is another thing
    const auto argon = told("faction", "argon");
    for (auto who : {"ware:cells", "job:patrol", "moduleplan:prod_a", "startstation:a", "faction:antigone"}) CHECK(argon.find(who) != argon.npos);
    CHECK(argon.find("faction:argon") == argon.npos);
    CHECK_EQ(told("race", "argon"), std::string());
    CHECK_EQ(told("race", "boron"), std::string("moduleplan:prod_b"));
    CHECK_EQ(told("colour", "blue"), std::string("uiplace:f"));
    // the game's ship leaves its macro behind, one of the mod's own does not
    CHECK_EQ(told("ship", "ship_a"), std::string("?:prod_a~"));
    CHECK(w.store().uses("ship", "ship_a", 44).macro_stays);
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Mine", 44));
    CHECK(!w.store().uses("ship", "ship_b", 44).macro_stays);
    // a cluster by its sectors and zones, too
    const auto cluster = told("cluster", "Cluster_01_macro");
    CHECK_EQ(cluster, std::string("startstation:a"));
    CHECK_EQ(told("nothing", "x"), std::string());

    // the mod check tells what is named after it is gone, once, and nothing of what stays usable
    w.save(w.store().remove(kind("ware"), "ice"));
    w.save(w.store().remove(kind("ship"), "ship_a"));
    CHECK_EQ(told("ware", "ice"), std::string("ware:cells moduleplan:prod_a region:rocks"));
    std::size_t left = 0, ships = 0;
    for (auto& g : x4::find_gaps(w.store(), 44, [](auto& k, auto& id) { return std::size_t(k == "ware" && id == "ice" ? 2 : 0); }))
        if (g.uses) (g.id == "ice" ? left : ships) += g.uses;
    CHECK_EQ(left, std::size_t(5));
    CHECK_EQ(ships, std::size_t(0));

    // what is taken over after a save is as if read anew
    auto before = w.store();
    before.uses("ware", "ice", 44);
    w.save(w.store().put_back(kind("ware"), "ice"));
    auto recipe = w.store().read(kind("ware"), "cells", 44)->values["production"];
    recipe.rows.at(0)["ingredients"].rows.clear();
    w.save(w.store().edit(kind("ware"), "cells", {{"production", recipe}}, 44));
    CHECK_EQ(told("ware", "ice"), std::string("moduleplan:prod_a region:rocks"));
}

// rows of any name (`*`), whose name is itself a column: what an equipment modification may bring along
TEST(entity_effects_of_a_modification) {
    World w;
    auto rows = w.store().read(kind("equipmentmod"), "seta", 49)->values.at("bonus");
    // the page offers the effects of the piece's group only: every one belongs to a group the kind has
    const std::set<std::string> groups{"Weapons", "Engines", "Shields", "Ships"};
    CHECK(groups.contains(w.store().read(kind("equipmentmod"), "seta", 49)->summary.group));
    for (auto& s : kind("equipmentmod").sections)
        for (auto& f : s.fields)
            for (auto& c : f.columns)
                for (auto& choice : c.choices) CHECK(groups.contains(choice.group));
    CHECK_EQ(rows.rows.size(), std::size_t(2));
    CHECK_EQ(rows.rows[1]["effect"].text + rows.rows[1]["weight"].text, std::string("reload3"));
    rows.rows[0]["max"] = val("0.85");
    rows.rows[1] = {{"effect", val("mining")}, {"min", val("2")}};
    CHECK_EQ(w.save(w.store().edit(kind("equipmentmod"), "seta", {{"bonus", rows}}, 49)) > 0, true);
    auto s = w.store();
    const auto doc = s.document("libraries/equipmentmods.xml");
    const auto bonus = doc->select_node("//bonus").node();
    CHECK(bonus.child("mining").attribute("min").as_int() == 2 && !bonus.child("reload"));
    CHECK(bonus.child("cooling").attribute("max").as_float() == 0.85f && bonus.attribute("chance"));
    rows.rows[1]["effect"] = val("a b");
    CHECK_THROWS(s.edit(kind("equipmentmod"), "seta", {{"bonus", rows}}, 49));
}

// a mod's own job would fly in the mod's own sectors only
TEST(entity_a_copied_job_reaches_the_games_sectors) {
    World w;
    auto jobs = [&] { return w.store().document("libraries/jobs.xml"); };
    w.save(w.store().edit(kind("job"), "patrol", {{"location_class", val("galaxy")}}, 49));
    w.save(w.store().duplicate(kind("job"), "patrol", "patrol_own", "", 49, {}));
    CHECK_EQ(std::string(jobs()->select_node("//job[@id='patrol_own']/location/@matchextension").attribute().value()), std::string("false"));
    CHECK(!jobs()->select_node("//job[@id='patrol']/location/@matchextension"));
    auto told = [&] {
        for (auto& g : x4::find_gaps(w.store(), 49))
            if (g.id == "patrol_own" && g.label == "Only where its own mod or DLC is") return true;
        return false;
    };
    CHECK(!told());
    w.save(w.store().edit(kind("job"), "patrol_own", {{"match_extension", val("")}}, 49));
    CHECK(told());
}

TEST(report_versions_of_the_game) {
    World w;
    const auto before = x4::take_snapshot(w.store());
    auto after = x4::read_snapshot(x4::write_snapshot(before));
    CHECK_EQ(after.version, before.version);
    CHECK(x4::compare_versions(before, after, {}).empty());

    auto& wares = after.kinds.at("ware");
    wares.at("cells").values["price_average"] = "17";
    wares.at("cells").values["volume"] = "2";
    wares["new\tone"].name = "New\nline \\ and tab";
    wares.erase("ice");
    after = x4::read_snapshot(x4::write_snapshot(after));
    CHECK_EQ(after.kinds.at("ware").at("new\tone").name, std::string("New\nline \\ and tab"));

    x4::ProjectChange mine;
    mine.kind = "ware", mine.id = "cells", mine.field = "price_average";
    const auto changes = x4::compare_versions(before, after, {mine});
    CHECK_EQ(changes.size(), std::size_t(4));
    int same = 0, touched = 0;
    std::string actions;
    for (auto& c : changes) {
        same += c.same_field, touched += c.mine;
        if (c.same_field) CHECK_EQ(c.before + " -> " + c.after, std::string("16 -> 17"));
        actions += c.action[0];
    }
    std::ranges::sort(actions);
    CHECK_EQ(actions, std::string("accr"));
    CHECK_EQ(same, 1);
    CHECK_EQ(touched, 2);
    for (const char* bad : {"", "x4kit snapshot 1\t900\nv\ta\tb\n", "x4kit snapshot 1\t900\nq\n"}) CHECK_THROWS(x4::read_snapshot(bad));
}

TEST(entity_changes_survive_a_file_that_cannot_be_read) {
    World w;
    w.save(w.store().edit(kind("ware"), "cells", {{"price_average", val("20")}}, 49));
    w.put("mod/libraries/jobs.xml", "<diff><add sel='/jobs'><job id='x'></add></diff>");
    w.reload();
    bool told = false, kept = false;
    for (auto& c : w.store().project_changes(49)) told |= c.action == "broken", kept |= c.id == "cells" && c.after == "20";
    CHECK(told && kept);
}

TEST(percentages_and_sliders_are_whole) {
    std::string wrong;
    const std::function<void(const std::string&, const std::vector<x4::Field>&)> look = [&](const std::string& where, const std::vector<x4::Field>& fields) {
        for (auto& f : fields) {
            const bool number = f.type == x4::FieldType::Number || f.type == x4::FieldType::Integer;
            if (f.percent && (f.type != x4::FieldType::Number || !f.unit.empty() || f.standing)) wrong += " " + where + f.key;
            if (f.bar && (!number || f.readonly || !std::isfinite(f.min) || !std::isfinite(f.max) || f.min >= f.max)) wrong += " " + where + f.key;
            if (f.min > f.max) wrong += " " + where + f.key;
            look(where + f.key + "/", f.columns);
        }
    };
    for (auto& k : x4::entity_kinds())
        for (auto& s : k.sections) look(k.id + ".", s.fields);
    for (auto& b : x4::mission_blocks()) look("mission." + std::string(b.id) + ".", b.fields);
    look("mission.new.", x4::new_mission_fields());
    CHECK_EQ(wrong, std::string());
}
TEST(every_field_says_what_it_does) {
    std::string without;
    const std::function<void(const std::string&, const std::vector<x4::Field>&)> look = [&](const std::string& where, const std::vector<x4::Field>& fields) {
        for (auto& f : fields) {
            if (f.help.empty()) without += " " + where + f.key;
            look(where + f.key + "/", f.columns);
        }
    };
    for (auto& k : x4::entity_kinds())
        for (auto& s : k.sections) look(k.id + ".", s.fields);
    for (auto& b : x4::mission_blocks()) look("mission." + std::string(b.id) + ".", b.fields);
    look("mission.new.", x4::new_mission_fields());
    CHECK_EQ(without, std::string());
}

// what a mod adds must not hang on an entry of a DLC or another mod: a player without that one would not get it
TEST(entity_copies_do_not_hang_on_another_mods_entries) {
    World w;
    // one loaded before the mod and one after it: then the copies stand in the middle, beside an entry of the first
    for (std::string m : {"a_dlc", "zz_mod"}) {
        w.put("ext/" + m + "/content.xml", "<content id='" + m + "'/>");
        w.put("ext/" + m + "/libraries/wares.xml", "<diff><add sel='/wares'><ware id='theirs_" + m + "'/></add></diff>");
        w.put("ext/" + m + "/index/macros.xml", "<diff><add sel='/index'><entry name='their_" + m + "' value='x'/></add></diff>");
        w.put("ext/" + m + "/libraries/icons.xml", "<diff><add sel='/icons'><icon name='theirs_" + m + "' texture='x.tga'/></add></diff>");
        w.put("ext/" + m + "/t/0001-l044.xml", "<diff><add sel='/language'><page id='" + std::string(m == "a_dlc" ? "700000" : "700001") + "'><t id='1'>x</t></page></add></diff>");
    }
    w.reload();
    const char* files[] = {"mod/libraries/wares.xml", "mod/index/macros.xml", "mod/libraries/icons.xml", "mod/t/0001-l044.xml"};
    auto text = [&](const char* f) {
        std::ifstream in(w.root / f, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(in)), {});
    };
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_c", "Nova III", 44));
    for (auto f : files) CHECK(text(f).find("pos=") == std::string::npos && text(f).find("their") == std::string::npos);
    // as X4Kit wrote it up to 0.9.15: the next save puts it right
    for (auto f : files) {
        const std::string path = std::string(f).substr(4);
        auto o = x4::project_diff_options(path);
        o.append_new = false;
        w.put(f, x4::to_string(*x4::make_diff(*w.base->merge_xml(path).doc, *w.game->merge_xml(path).doc, o).diff));
    }
    CHECK(text(files[0]).find("theirs") != std::string::npos);
    CHECK(text(files[1]).find("their_a_dlc") != std::string::npos);
    w.reload();
    // the check of the mod tells it, once for each ship, unless the mod requires the other one
    auto told = [&] {
        std::size_t n = 0;
        for (auto& f : x4::find_gaps(w.store(), 44)) n += f.serious && f.message.str().find("beside an entry of a_dlc") != std::string::npos;
        return n;
    };
    CHECK(told() > 0);
    w.put("mod/content.xml", "<content id='my_mod'><dependency id='a_dlc'/></content>");
    w.reload();
    CHECK_EQ(told(), std::size_t(0));
    w.put("mod/content.xml", "<content id='my_mod'/>");
    w.reload();
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_d", "Nova IV", 44));
    for (auto f : files) CHECK(text(f).find("pos=") == std::string::npos && text(f).find("their") == std::string::npos);
    // the other mods go: all three are there, named
    std::filesystem::remove_all(w.root / "ext");
    w.reload();
    for (auto id : {"ship_b", "ship_c", "ship_d"}) {
        auto d = w.store().read(kind("ship"), id, 44);
        CHECK(d && d->macro == std::string(id) + "_macro" && !d->macro_path.empty() && d->summary.name.starts_with("Nova I"));
    }
}

// ---- the map and its skies: what a change left behind ----

// a sky in the game's files whose numbers the game writes in its own way
void add_sky_01(World& w) {
    std::vector<x4::CatalogInput> in;
    auto add = [&](const std::string& path, std::string_view text) {
        const auto src = "src/n" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("assets/environments/cluster/sky_01.xml", "<components><component name='sky_01' class='celestialbody'><source geometry='assets\\environments\\cluster\\sky_01_data'/>"
        "<layers><layer><lights><omni name='sun' r='255' g='200' b='100' intensity='1.50' lenseffect='sun_a'><offset><position x='-313192512.0' y='2.0' z='3.0'/></offset></omni><ambient name='all' intensity='1.0'/></lights></layer></layers>"
        "<connections><connection name='space' tags='celestialbody'/><connection name='C1' tags='part'><offset><position x='500.0' y='0.0' z='-313192512.0'/><quaternion qx='0' qy='0.7071068' qz='0' qw='0.7071068'/></offset>"
        "<parts><part name='globe'><size><max x='1' y='1' z='1'/><center x='0' y='0' z='0'/></size></part></parts></connection>"
        "<connection name='C2' tags='part' parent='globe'><offset><position x='70000.0' y='0.0' z='0.0'/></offset><parts><part name='moon'><size><max x='1' y='1' z='1'/><center x='0' y='0' z='0'/></size></part></parts></connection></connections></component></components>");
    add("index/components.xml", "<index><entry name='sky_01' value='assets\\environments\\cluster\\sky_01'/></index>");
    add("libraries/material_library.xml", "<materiallibrary/>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
}
std::size_t mod_files(const World& w) {
    std::size_t n = 0;
    for (auto& e : std::filesystem::recursive_directory_iterator(w.root / "mod")) n += e.is_regular_file() && e.path().filename() != "content.xml";
    return n;
}

TEST(map_a_new_clusters_sector_has_a_name_of_its_own) {
    World w;
    const auto made = x4::add_cluster(w.store(), {"Neuland", 0, 2 * x4::kClusterHeight, "Cluster_01_macro", 1}, 49);
    w.save(made.files);
    std::set<std::string> names;
    const auto defaults = w.store().document("libraries/mapdefaults.xml");
    for (auto n : defaults->select_nodes("/defaults/dataset/properties/identification/@name"))
        if (std::string_view(n.parent().parent().parent().attribute("macro").value()).starts_with(made.id.substr(0, made.id.size() - 6))) names.insert(n.attribute().value());
    CHECK_EQ(names.size(), std::size_t(2));
    for (auto& n : names) CHECK_EQ(w.store().readable(n, 49), std::string("Neuland"));
}

TEST(map_free_cell_is_asked_for_by_name) {
    World w;
    const auto doc = w.store().document("maps/xu_ep2_universe/galaxy.xml");
    const auto list = doc->select_node("//connections").node();
    CHECK_THROWS(x4::check_free_cell(list, 15000000, 8660000));
    x4::check_free_cell(list, 15000000, 8660000, "cluster_02_connection");  // (it lies there itself)
    CHECK_THROWS(x4::check_free_cell(list, 0, 0, "cluster_02_connection"));
    x4::check_free_cell(list, 0, 2 * x4::kClusterHeight);
}

TEST(map_a_station_moved_into_a_cluster_is_not_lost_with_it) {
    World w;
    w.put("mod/libraries/god.xml", "<diff><replace sel=\"//station[@id='b']/location/@macro\">cluster_01_sector001_macro</replace></diff>");
    w.reload();
    CHECK_THROWS(x4::take_out_cluster(w.store(), "Cluster_01_connection", 0));
    std::filesystem::remove(w.root / "mod/libraries/god.xml");
    w.reload();
    w.save(x4::take_out_cluster(w.store(), "Cluster_01_connection", 0).files);
    CHECK(!w.store().document("libraries/god.xml")->select_node("//station[@id='a']"));
}

TEST(map_the_picture_of_a_sky_goes_with_it) {
    World w;
    const std::string data = "/defaults/dataset[@macro='";
    w.put("ext/other/content.xml", "<content id='other'/>");
    w.put("ext/other/libraries/mapdefaults.xml", "<diff><add sel=\"" + data + "Cluster_01_macro']/properties/identification\" type='@image'>enc_1</add>"
        "<add sel=\"" + data + "Cluster_02_macro']/properties\"><identification image='enc_2'/></add>"
        "<add sel='/defaults'><dataset macro='Cluster_03_macro'><properties/></dataset></add></diff>");
    w.put("ext/other/maps/xu_ep2_universe/galaxy.xml", "<diff><add sel='/macros/macro/connections'><connection name='Cluster_03_connection' ref='clusters'><offset><position x='0' y='0' z='34640000'/></offset>"
        "<macro ref='Cluster_03_macro' connection='galaxy'/></connection></add></diff>");
    w.put("ext/other/maps/xu_ep2_universe/clusters.xml", "<diff><add sel='/macros'><macro name='Cluster_03_macro' class='cluster'><connections><connection ref='content'><macro><component connection='space' ref='sky_03'/></macro></connection></connections></macro></add></diff>");
    w.reload();
    auto image = [&] { return std::string(w.store().document("libraries/mapdefaults.xml")->select_node((data + "Cluster_01_macro']/properties/identification/@image").c_str()).attribute().value()); };
    w.save(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_02_macro"));
    CHECK_EQ(image(), std::string("enc_2"));
    w.save(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_03_macro"));  // (that one has none)
    CHECK_EQ(image(), std::string("enc_1"));
    w.save(x4::set_sky(w.store(), "Cluster_01_macro", "Cluster_01_macro"));
    CHECK_EQ(mod_files(w), std::size_t(0));
}

TEST(map_defaults_of_a_place_that_is_nowhere_can_go) {
    World w;
    w.put("mod/libraries/mapdefaults.xml", "<diff><add sel='/defaults'><dataset macro='my_copy_macro'><properties/></dataset></add></diff>");
    w.reload();
    CHECK_THROWS(x4::remove_place(w.store(), "demo_Cluster_01_macro"));  // the game's
    w.save(x4::remove_place(w.store(), "my_copy_macro"));
    CHECK_EQ(mod_files(w), std::size_t(0));
}

TEST(map_places_in_files_of_any_name_go_whole) {
    World w;
    w.put("mod/maps/xu_ep2_universe/bits.xml", "<macros><macro name='mine_macro' class='cluster'><connections><connection name='s_connection' ref='sectors'><macro ref='mine_s_macro'/></connection></connections></macro>"
        "<macro name='mine_s_macro' class='sector'><connections><connection name='z_connection' ref='zones'><macro ref='mine_z_macro'/></connection></connections></macro><macro name='mine_z_macro' class='zone'/></macros>");
    w.put("mod/index/macros.xml", "<diff><add sel='/index'><entry name='mine_*' value='extensions\\my_mod\\maps\\xu_ep2_universe\\bits'/></add></diff>");
    w.put("mod/maps/xu_ep2_universe/galaxy.xml", "<diff><add sel='/macros/macro/connections'><connection name='mine_connection' ref='clusters'><offset><position x='0' y='0' z='17320000'/></offset><macro ref='mine_macro' connection='galaxy'/></connection></add></diff>");
    w.reload();
    w.save(x4::remove_place(w.store(), "mine_macro"));
    CHECK(!std::filesystem::exists(w.root / "mod/maps/xu_ep2_universe/bits.xml") && !std::filesystem::exists(w.root / "mod/index/macros.xml"));
    CHECK_EQ(connections(w, "mine_connection"), 0);  // (by a line more in the author's own patch)
}

TEST(sky_moved_and_moved_back_leaves_nothing) {
    World w;
    add_sky_01(w);
    auto edit = [&](const char* id, const x4::SkyChanges& c) { x4::write_sky(*w.base, w.root / "mod", x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), id, c)), w.reload(); };
    const auto was = x4::read_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_01");
    x4::SkyChanges there, back;
    back.places["C1"].place = there.places["C1"].place = was.parts.at(0).place;
    back.places["C2"].place = there.places["C2"].place = was.parts.at(1).place;
    there.places["C1"].place.pos[0] += 1000, there.places["C2"].place.pos[0] += 9000;
    for (auto& l : was.lights) back.lights[l.name] = there.lights[l.name] = l, there.lights[l.name].at[1] += 50, there.lights[l.name].color[0] = 7, there.lights[l.name].intensity = 3;
    edit("sky_01", back);  // (nothing is another)
    CHECK_EQ(mod_files(w), std::size_t(0));
    const auto planned = x4::edit_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_01", there);
    const auto said = x4::preview_sky(w.store(), "sky_01", &planned);  // (shows it, writes nothing)
    CHECK(mod_files(w) == 0 && said.size() == 1 && said[0].path == "assets/environments/cluster/sky_01.xml" && said[0].shown == said[0].path && said[0].mine.empty() && said[0].added.find("<replace") != std::string::npos);
    edit("sky_01", there);
    const auto mine = x4::preview_sky(w.store(), "sky_01", nullptr);
    CHECK(mine.size() == 1 && !mine[0].mine.empty() && mine[0].added.empty() && mine[0].diff.empty());
    const auto moved = x4::read_sky(w.store(), x4::MaterialLibrary::load(*w.game), "sky_01");
    CHECK(moved.parts.at(0).place.pos[0] == was.parts.at(0).place.pos[0] + 1000 && moved.lights.at(0).color[0] == 7 && moved.lights.at(1).at[1] == 50);
    edit("sky_01", back);
    CHECK_EQ(mod_files(w), std::size_t(0));
}

TEST(sky_that_a_cluster_off_the_map_has_is_removed_from_it) {
    World w;
    add_sky_01(w);
    auto put = [&](const x4::SkyFiles& f) { x4::write_sky(*w.base, w.root / "mod", f), w.reload(); };
    put(x4::copy_sky(w.store(), "Cluster_01_macro", "mine", "Mine"));
    w.save(x4::set_sky(w.store(), "Cluster_02_macro", "sky_own_mine"));
    CHECK_THROWS(x4::remove_sky(w.store(), "sky_own_mine"));
    w.save(x4::take_out_cluster(w.store(), "Cluster_02_connection", 0).files);
    put(x4::remove_sky(w.store(), "sky_own_mine"));
    w.save(w.store().put_back(kind("clusterposition"), "Cluster_02_connection"));
    CHECK_EQ(x4::sky_of(w.store(), "Cluster_02_macro"), std::string("Cluster_02_macro"));
    CHECK_EQ(mod_files(w), std::size_t(0));
}

TEST(sky_copied_from_a_cluster_of_the_mod_names_one_of_the_game) {
    World w;
    add_sky_01(w);
    const auto made = x4::add_cluster(w.store(), {"Neuland", 0, 2 * x4::kClusterHeight, "Cluster_01_macro", 1}, 49);
    w.save(made.files);
    CHECK_EQ(x4::copy_sky(w.store(), made.id, "mine", "Mine").like, std::string("Cluster_01_macro"));
}

namespace {
std::string text_of(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
}  // namespace

// A mod whose folder comes later in the game's order changes the same places: its values are none of this mod's
TEST(entity_what_a_later_mod_changes_does_not_become_this_mods) {
    World w;
    w.put("ext/zz_b/content.xml", "<content id='zz_b' enabled='1'/>");
    w.put("ext/zz_b/libraries/wares.xml", "<diff><replace sel=\"/wares/ware[@id='cells']/price/@max\">99</replace><add sel=\"/wares/ware[@id='cells']\"><use threshold='1'/></add></diff>");
    w.reload();
    CHECK(w.game->load_order().back().id == "zz_b");
    w.save(w.store().edit(kind("ware"), "cells", {{"price_max", val("40")}}, 44));
    w.save(w.store().edit(kind("ware"), "cells", {{"price_min", val("9")}}, 44));
    const auto patch = text_of(w.root / "mod/libraries/wares.xml");
    CHECK(patch.find(">40<") != patch.npos && patch.find(">9<") != patch.npos);
    CHECK(patch.find("99") == patch.npos && patch.find("<use") == patch.npos);
}

// ... and what it brings is only there after it: this mod then loads after it
TEST(entity_of_a_later_mod_is_changed_after_it) {
    World w;
    w.put("ext/zz_b/content.xml", "<content id='zz_b' enabled='1'/>");
    w.put("ext/zz_b/libraries/wares.xml", "<diff><add sel='/wares'><ware id='theirs' name='Theirs' transport='container' volume='1'><price min='1' average='2' max='3'/></ware></add></diff>");
    w.reload();
    w.save(w.store().edit(kind("ware"), "cells", {{"price_max", val("40")}}, 44));
    CHECK(text_of(w.root / "mod/content.xml").find("zz_b") == std::string::npos);  // (nothing of it is touched)
    w.save(w.store().edit(kind("ware"), "theirs", {{"price_max", val("5")}}, 44));
    CHECK(text_of(w.root / "mod/content.xml").find("zz_b") != std::string::npos);
    CHECK_EQ(w.game->load_order().back().id, std::string("my_mod"));
    CHECK_EQ(w.game->merge_xml("libraries/wares.xml").errors(), std::size_t(0));
    CHECK(text_of(w.root / "mod/libraries/wares.xml").find(">40<") != std::string::npos);
}

TEST(entity_two_changes_of_an_authors_patch_go_together) {
    World w;
    w.put("mod/libraries/wares.xml", "<diff>\n  <!-- cheaper -->\n  <replace sel=\"/wares/ware[@id='cells']/price/@max\">33</replace>\n  <replace sel=\"/wares/ware[@id='cells']/@volume\">7</replace>\n</diff>\n");
    w.reload();
    const auto game = w.store().read(kind("ware"), "cells", 44)->game_values;
    w.save(w.store().edit(kind("ware"), "cells", {{"price_max", game.at("price_max")}, {"volume", game.at("volume")}}, 44));
    CHECK(w.store().project_changes(44).empty());
    CHECK_EQ(text_of(w.root / "mod/libraries/wares.xml"), std::string("<diff>\n  <!-- cheaper -->\n</diff>\n"));  // what the author noted stays
}

TEST(entity_an_added_value_goes_without_a_trace) {
    World w;
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mass", val("12")}}, 44));
    CHECK(std::filesystem::exists(w.root / "mod/assets/ship_a_macro.xml"));
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mass", val("")}}, 44));
    CHECK(!std::filesystem::exists(w.root / "mod/assets/ship_a_macro.xml"));
}

// A copy of a copy has a model of its own too, and nothing stays when both are gone
TEST(entity_copies_of_copies_do_not_share) {
    World w;
    add_turrets(w);
    auto turn = [&](const char* id) { return w.store().read(kind("ship"), id, 44)->values.at("mounts").rows[0].at("turn").text; };
    w.save(w.store().duplicate(kind("ship"), "ship_a", "ship_b", "Nova II", 44));
    w.save(w.store().edit(kind("ship"), "ship_b", {{"mounts", turned(w.store(), "ship_b", "con_turret_01", "0 0 90")}}, 44));
    w.save(w.store().duplicate(kind("ship"), "ship_b", "ship_c", "Nova III", 44));
    w.save(w.store().edit(kind("ship"), "ship_c", {{"mounts", turned(w.store(), "ship_c", "con_turret_01", "0 0 45")}}, 44));
    CHECK_EQ(turn("ship_b") + " | " + turn("ship_c"), std::string("0 0 90 | 0 0 45"));
    w.save(w.store().remove(kind("ship"), "ship_b"));
    CHECK_EQ(turn("ship_c"), std::string("0 0 45"));
    w.save(w.store().remove(kind("ship"), "ship_c"));
    CHECK_EQ(mod_files(w), std::size_t(0));
}

// Two forms of ships with one model, both begun from the same state: the second save keeps what the first one wrote
TEST(entity_lists_of_two_forms_come_together) {
    World w;
    add_turrets(w);
    const auto from = w.store().read(kind("ship"), "ship_a", 44)->values.at("mounts");
    const auto turned_one = turned(w.store(), "ship_a", "con_turret_01", "0 0 90");
    auto added = from;
    added.rows.push_back({{"name", val("con_x4kit_weapon_01")}, {"tags", val("weapon small")}, {"group", val("")}, {"x", val("4")}, {"y", val("5")}, {"z", val("6")}, {"turn", val("0 0 0")}});
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", added, from}}, 44));
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", turned_one, from}}, 44));
    const auto now = w.store().read(kind("ship"), "ship_a", 44)->values.at("mounts");
    CHECK_EQ(now.rows.size(), from.rows.size() + 1);
    CHECK_EQ(now.rows[0].at("turn").text, std::string("0 0 90"));
    CHECK_THROWS(w.store().edit(kind("ship"), "ship_a", {{"mounts", added, from}}, 44));  // a second place of that name
    w.save(w.store().edit(kind("ship"), "ship_a", {{"mounts", from, now}}, 44));
    CHECK_EQ(w.store().read(kind("ship"), "ship_a", 44)->values.at("mounts").rows.size(), from.rows.size());
}

TEST(entity_places_of_the_map_are_not_copied) {
    World w;
    for (auto id : {"cluster", "sector", "clusterposition", "gate", "uiplace"}) CHECK(kind(id).no_copy);
    CHECK_THROWS(w.store().duplicate(kind("clusterposition"), "C1_connection", "another", "", 44));
}

TEST(map_a_cluster_comes_back_to_a_free_cell_only) {
    World w;
    const auto& at = kind("clusterposition");
    const auto was = w.store().read(at, "Cluster_01_connection", 44)->values, other = w.store().read(at, "Cluster_02_connection", 44)->values;
    CHECK_THROWS(w.store().edit(at, "Cluster_01_connection", {{"x", other.at("x")}, {"z", other.at("z")}}, 44));
    // the two change places
    w.save(w.store().edit(std::vector<x4::EntityEdit>{{&at, "Cluster_01_connection", {{"x", other.at("x")}, {"z", other.at("z")}}}, {&at, "Cluster_02_connection", {{"x", was.at("x")}, {"z", was.at("z")}}}}, 44));
    CHECK_THROWS(w.store().edit(at, "Cluster_01_connection", {{"x", was.at("x")}, {"z", was.at("z")}}, 44));
    w.save(w.store().edit(at, "Cluster_01_connection", {{"y", val("5")}}, 44));
}

// A copy names the same description as what it was made from: a new one for the first leaves the second alone, and the other way round
TEST(entity_a_copys_description_is_its_own) {
    World w;
    const auto& ware = kind("ware");
    auto said = [&](const char* id) { return w.store().read(ware, id, 44)->values["description"]; };
    w.save(w.store().edit(ware, "cells", {{"description", val("Power")}}, 44));
    w.save(w.store().duplicate(ware, "cells", "cells_two", "Two", 44));
    CHECK_EQ(said("cells_two").text, said("cells").text);
    w.save(w.store().edit(ware, "cells_two", {{"description", val("More power")}}, 44));
    CHECK_EQ(said("cells").display, std::string("Power"));
    CHECK_EQ(said("cells_two").display, std::string("More power"));
    const auto alone = said("cells").text;
    w.save(w.store().edit(ware, "cells", {{"description", val("Less power")}}, 44));
    CHECK_EQ(said("cells").text, alone);  // (nobody else has it any more: changed in place)
    CHECK_EQ(said("cells").display, std::string("Less power"));
}

// ... and a text a script of the mod names stays when the last entity with it goes
TEST(entity_a_text_named_in_a_lua_file_stays) {
    World w;
    const auto& ware = kind("ware");
    w.save(w.store().duplicate(ware, "cells", "cells_two", "Two", 44));
    const auto ref = x4::parse_text_ref(w.store().read(ware, "cells_two", 44)->values["name"].text);
    CHECK(ref.has_value());
    CHECK(!w.store().unused_texts(w.store().remove(ware, "cells_two")).empty());
    w.put("mod/ui/words.lua", "local name = ReadText(" + std::to_string(ref->page) + ", " + std::to_string(ref->id) + ")");
    w.reload();
    CHECK(w.store().unused_texts(w.store().remove(ware, "cells_two")).empty());
}

// Renamed, taken out and put back: the name in the ship's macro (what is shown in space) is the game's again
TEST(entity_a_renamed_ship_comes_back_with_its_name) {
    World w;
    const auto& ship = kind("ship");
    w.save(w.store().edit(ship, "ship_a", {{"name", val("Mine")}}, 44));
    w.save(w.store().remove(ship, "ship_a"));
    auto files = w.store().put_back(ship, "ship_a");
    for (auto& [path, doc] : w.store().unused_texts(files)) files[path] = std::move(doc);
    w.save(std::move(files));
    CHECK_EQ(w.store().project_changes(44).size(), std::size_t(0));
    CHECK_EQ(mod_files(w), std::size_t(0));
}

// The extra effects of an equipment modification are elements of their own names: "Reset to game" takes a change of one back
TEST(entity_effects_of_a_modification_go_back) {
    World w;
    const auto& mod = kind("equipmentmod");
    const auto was = w.store().read(mod, "seta", 44)->values.at("bonus");
    auto rows = was;
    rows.rows.at(0).at("min") = val("0.5");
    rows.rows.pop_back();
    w.save(w.store().edit(mod, "seta", {{"bonus", rows}}, 44));
    CHECK_EQ(w.store().read(mod, "seta", 44)->values.at("bonus").rows.size(), std::size_t(1));
    w.save(w.store().edit(mod, "seta", {{"bonus", w.store().read(mod, "seta", 44)->game_values.at("bonus")}}, 44));
    CHECK(w.store().read(mod, "seta", 44)->values.at("bonus") == was);
    CHECK_EQ(mod_files(w), std::size_t(0));
}

// ... and one that was taken out comes back into its own group, not into the first
TEST(entity_a_modification_comes_back_into_its_group) {
    World w;
    w.put("src/mods.xml", "<equipmentmods><weapon><damage ware='seta' quality='1' min='1.1' max='1.2'/></weapon><engine><forwardthrust ware='cells' quality='1' min='1' max='2'/></engine></equipmentmods>");
    std::vector<x4::CatalogInput> in;
    in.push_back({"libraries/equipmentmods.xml", w.root / "src/mods.xml"});
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    const auto& mod = kind("equipmentmod");
    CHECK(w.store().read(mod, "cells", 44).has_value());
    w.save(w.store().remove(mod, "cells"));
    CHECK(!w.store().read(mod, "cells", 44));
    w.save(w.store().put_back(mod, "cells"));
    CHECK(w.store().read(mod, "cells", 44).has_value());
    CHECK_EQ(mod_files(w), std::size_t(0));
}

// mods write "0.75 " and "class.ship_s": the game takes both, so the form shows the value and saves nothing for it
TEST(entity_values_are_read_like_the_game_reads_them) {
    World w;
    w.put("src/jobs.xml", "<jobs><job id='odd' name='{20201,1}'><category faction='argon' tags='[military]' size=' class.ship_s '/>"
                          "<quota galaxy=' 3 '/><ship><select faction='argon' tags='[military]' size='class.ship_s'/></ship></job></jobs>");
    std::vector<x4::CatalogInput> in;
    in.push_back({"libraries/jobs.xml", w.root / "src/jobs.xml"});
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    const auto& job = kind("job");
    auto d = w.store().read(job, "odd", 44);
    CHECK(d.has_value());
    std::size_t sizes = 0;
    std::vector<x4::EntityChange> same;
    for (auto& s : job.sections)
        for (auto& f : s.fields) {
            const auto& v = d->values.at(f.key);
            if (f.type == x4::FieldType::Choice && v.text == "ship_s") ++sizes;
            if (f.type == x4::FieldType::Integer && !v.text.empty()) CHECK_EQ(v.text, std::string("3"));
            if (f.type == x4::FieldType::Choice || f.type == x4::FieldType::Integer) same.push_back({f.key, v});
        }
    CHECK(sizes >= 1);
    CHECK_EQ(w.save(w.store().edit(job, "odd", same, 44)), std::size_t(0));
    // a copy, which has nothing of the game's to go back to, keeps the words as well
    w.save(w.store().duplicate(job, "odd", "odd2", "Odd", 44));
    const auto file = w.root / "mod/libraries/jobs.xml";
    auto words = [&] { std::ifstream in(file, std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), {}); };
    const auto before = words();
    CHECK(before.contains("\" 3 \""));
    w.save(w.store().edit(job, "odd2", same, 44));
    CHECK(words() == before);
}

// the list of a choice also offers what a mod brought, called as its own file calls it
TEST(entity_choices_know_the_licences_of_a_mod) {
    World w;
    w.put("ext/other/content.xml", "<content id='other'/>");
    w.put("ext/other/libraries/factions.xml", "<diff><add sel=\"/factions/faction[@id='antigone']/licences\"><licence type='smugglerpass' name='{20201,1}'/></add></diff>");
    w.reload();
    auto s = w.store();
    for (auto& section : kind("ware").sections)
        for (auto& f : section.fields)
            if (f.key == "restriction") {
                auto offered = s.choices(f, 44);
                CHECK_EQ(offered.size(), f.choices.size() + 1);
                CHECK_EQ(offered.back().value, std::string("smugglerpass"));
                CHECK_EQ(offered.back().label, std::string("Energy Cells"));
            }
}

// a field has the measures of its shape: a cylinder a height, a box three sides
TEST(entity_region_shows_the_size_of_its_shape) {
    World w;
    w.put("src/r.xml", "<regions><region name='box'><boundary class='box'><size x='600' y='25' z='400'/></boundary><resources><resource ware='ice' yield='low'/></resources></region>"
                       "<region name='disc'><boundary class='cylinder'><size r='100' linear='30'/></boundary><resources><resource ware='ice' yield='low'/></resources></region></regions>");
    std::vector<x4::CatalogInput> in;
    in.push_back({"libraries/region_definitions.xml", w.root / "src/r.xml"});
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    auto box = w.store().read(kind("region"), "box", 44), disc = w.store().read(kind("region"), "disc", 44);
    CHECK_EQ(box->values.at("box_z").text, std::string("400"));
    CHECK(!box->values.at("radius").present);
    CHECK_EQ(disc->values.at("height").text, std::string("30"));
    CHECK_EQ(w.save(w.store().edit(kind("region"), "disc", {{"height", val("50")}}, 44)), std::size_t(1));
    CHECK_EQ(w.store().read(kind("region"), "disc", 44)->values.at("height").text, std::string("50"));
}

// clusters and sectors by the names of the game and of the X4 Sector Creator, and what tells them where the name does not
TEST(entity_places_of_every_making_are_known) {
    auto place = [](const std::string& macro, const std::string& in = "") {
        pugi::xml_document d;
        d.load_string(("<dataset macro='" + macro + "'><properties>" + in + "</properties></dataset>").c_str());
        return x4::map_place_of(d.document_element());
    };
    using Place = x4::MapPlace;
    CHECK(place("Cluster_14_macro") == Place::Cluster && place("Cluster_14_Sector001_macro") == Place::Sector);
    CHECK(place("dg_CL_c001_macro") == Place::Cluster && place("dg_SE_c001_s002_macro") == Place::Sector);
    CHECK(place("dg_SE_Cluster_01_s001_macro") == Place::Sector);  // its own sector in a cluster of the game
    CHECK(place("demo_cluster_01_macro") == Place::None && place("xu_ep2_universe_macro") == Place::None);
    CHECK(place("tatooine_macro", "<identification image='x'/><area factionlogic='true'/>") == Place::Cluster);
    CHECK(place("mos_eisley_macro", "<identification image='x'/><area sunlight='1'/>") == Place::Sector);
    CHECK_EQ(x4::cluster_of_sector("Cluster_14_Sector001_macro"), std::string("Cluster_14_macro"));
    CHECK_EQ(x4::cluster_of_sector("dg_SE_c001_s002_macro"), std::string("dg_CL_c001_macro"));
    CHECK_EQ(x4::cluster_of_sector("dg_SE_Cluster_01_s001_macro"), std::string());
    auto alias = x4::find_entity_kind("sector")->alias;
    CHECK_EQ(alias("Zone002_Cluster_37_Sector001_macro"), std::string("cluster_37_sector001_macro"));
    CHECK_EQ(alias("dg_ZO_c001_s002_z001_macro"), std::string("dg_se_c001_s002_macro"));
    CHECK_EQ(alias("dg_SE_Cluster_01_s001_macro"), std::string("dg_se_cluster_01_s001_macro"));
}

TEST(entity_makes_a_job_and_takes_it_out_again) {
    World w;
    std::vector<x4::CatalogInput> in;
    auto add = [&](const char* path, const char* text) {
        const auto src = "more/" + std::to_string(in.size());
        w.put(src, text);
        in.push_back({path, w.root / src});
    };
    add("libraries/factions.xml", "<factions><faction id='argon' name='{20203,1}'/><faction id='teladi' name='{20203,1}'/></factions>");
    add("libraries/ships.xml", "<ships><ship id='argon_fighter' group='g'><category faction='argon' tags='[fighter]' size='ship_s'/><pilot/></ship></ships>");
    add("libraries/shipgroups.xml", "<groups><group name='g'><select macro='ship_a_macro'/></group></groups>");
    add("libraries/jobs.xml",
        "<jobs><job id='argon_guard' friendgroup='x'><orders><order order='Patrol'><param name='range' value='class.zone'/></order></orders><category faction='argon' tags='[factionlogic, military, fleetphase_1]' size='ship_s'/>"
        "<quota galaxy='10'/><location class='galaxy' macro='the_galaxy' faction='argon'/><ship><select faction='argon' tags='[fighter]' size='ship_s'/><loadout><quality exact='0.7'/></loadout><owner exact='argon'/></ship></job></jobs>");
    x4::write_catalog(w.root / "02.cat", in);
    w.reload();
    {
        auto s = w.store();
        x4::NewJob what{"my_guard", "Watch", "argon", "Patrol", "ship_s", "", "", 7};
        auto wrong = [&](auto change) {
            auto bad = what;
            change(bad);
            CHECK_THROWS(x4::add_job(s, bad, 44));
        };
        wrong([](auto& j) { j.id = "a b"; });
        wrong([](auto& j) { j.id = "argon_guard"; });
        wrong([](auto& j) { j.name = ""; });
        wrong([](auto& j) { j.task = "Dance"; });
        wrong([](auto& j) { j.size = "ship_xl"; });
        wrong([](auto& j) { j.faction = "nobody"; });
        wrong([](auto& j) { j.faction = "teladi"; });  // (has no such ship)
        wrong([](auto& j) { j.count = 0; });
        wrong([](auto& j) { j.sector = "nowhere"; });
        wrong([](auto& j) { j.ship = "no_ship"; });
        w.save(x4::add_job(s, what, 44));
        // one certain ship: an entry under a tag only this job asks for, and it goes with the job
        auto certain = what;
        certain.id = "my_own", certain.size = "", certain.ship = "ship_a";
        w.save(x4::add_job(w.store(), certain, 44));
        auto with = w.store();
        const auto found = x4::job_ships(*with.document("libraries/ships.xml"), *with.document("libraries/shipgroups.xml"), "argon", "[x4kit_my_own]", "ship_s");
        CHECK(found.size() == 1 && found[0].macro == "ship_a_macro");
        CHECK(with.document("libraries/jobs.xml")->select_node("//job[@id='my_own']/ship/select[@tags='[x4kit_my_own]']"));
        w.save(with.remove(kind("job"), "my_own"));
        const auto after = w.store();
        CHECK(!after.document("libraries/ships.xml")->select_node("//ship[@id='x4kit_my_own']") && !after.document("libraries/shipgroups.xml")->select_node("//group[@name='x4kit_my_own']"));
    }
    auto s = w.store();
    const auto doc = s.document("libraries/jobs.xml");
    const auto job = doc->select_node("//job[@id='my_guard']").node();
    auto value = [&](const char* path) { return std::string(job.select_node(path).attribute().value()); };
    CHECK(!job.attribute("friendgroup") && value("category/@tags") == "[military]" && value("quota/@galaxy") == "7");
    CHECK(value("location/@macro") == "the_galaxy" && value("location/@relation") == "self" && value("location/@matchextension") == "false");
    CHECK(value("ship/select/@faction") == "argon" && value("ship/loadout/quality/@exact") == "0.7" && value("orders/order/param/@value") == "class.sector");
    CHECK_EQ(s.read(kind("job"), "my_guard", 44)->summary.name, std::string("Watch"));
    w.save(s.remove(kind("job"), "my_guard"));
    CHECK(!w.store().document("libraries/jobs.xml")->select_node("//job[@id='my_guard']"));
}

TEST(entity_rows_of_one_type_leave_the_others_alone) {
    x4::EntityKind k;
    k.id = "probe", k.file = "libraries/probe.xml", k.rows = "/all/one";
    k.sections = {{"s", "S", "", {{.key = "list", .label = "List", .type = x4::FieldType::Rows, .path = "known/entry[@type='basket']", .columns = {{.key = "ref", .label = "R", .path = "@ref"}}}}}};
    World w;
    w.put("probe", "<all><one id='a'><known><entry type='basket' ref='x'/><entry type='ware' ref='y'/></known></one></all>");
    x4::write_catalog(w.root / "02.cat", {{"libraries/probe.xml", w.root / "probe"}});
    w.reload();
    auto s = w.store();
    CHECK_EQ(s.read(k, "a", 44)->values.at("list").rows.size(), std::size_t(1));
    x4::EntityValue v;
    v.rows = {{{"ref", val("z")}}};
    const auto files = s.edit(k, "a", {{"list", v}}, 44);
    const auto known = files.at("libraries/probe.xml")->select_node("//known").node();
    CHECK(known.select_node("entry[@type='basket'][@ref='z']") && known.select_node("entry[@type='ware'][@ref='y']") && !known.select_node("entry[@ref='x']"));
}

TEST(entity_lists_say_which_mod_brings_a_row) {
    World w;
    w.save(w.store().duplicate(kind("ware"), "cells", "my_cells", "Mine", 44));
    const auto all = w.store().list(kind("ware"), 44);
    for (auto& s : all) CHECK_EQ(s.source.empty(), s.id != "my_cells");
    CHECK(std::ranges::any_of(all, [](auto& s) { return s.id == "my_cells" && !s.source.empty(); }));
}

TEST(entity_makes_a_world_to_terraform_and_takes_it_out_again) {
    World w;
    w.put("tf", "<mdscript name='Terraforming'><cues><cue name='Start'><cues><cue name='Signal_Terraforming_Cues'/><cue name='Terraforming_A'><actions><do_if value='not $A_Completed?'>"
                "<find_cluster name='$C_A' macro='macro.cluster_01_macro'/><initialise_terraforming cluster='$C_A' partname=\"'planet'\"/><set_terraforming_stat cluster='$C_A' id=\"'temperature'\" value='6'/>"
                "<set_terraforming_stat cluster='$C_AB' id=\"'oxygen'\" value='6'/><run_actions ref='SetupGeneralProjects'><param name='Cluster' value='$C_A'/><param name='GlobalWarmingLimit' value='6'/></run_actions>"
                "<add_terraforming_project cluster='$C_A' id=\"'zoo'\"/></do_if></actions><cues><cue><actions><create_offer faction='faction.argon' name='x'/></actions></cue></cues></cue></cues></cue></cues></mdscript>");
    w.put("lib", "<terraforming><projects><project id='zoo'/><project id='wheat'/></projects></terraforming>");
    w.put("map", "<defaults><dataset macro='Cluster_01_macro'><properties><system><planets><planet name='One' part='planet'/></planets></system></properties></dataset>"
                 "<dataset macro='Cluster_02_macro'><properties><identification name='Two'/><system><planets><planet name='Big'><moons><moon name='Small' part='moon1'><shaderparams><shaderparam/></shaderparams></moon></moons></planet>"
                 "</planets></system></properties></dataset></defaults>");
    x4::write_catalog(w.root / "02.cat", {{"md/terraforming.xml", w.root / "tf"}, {"libraries/terraforming.xml", w.root / "lib"}, {"libraries/mapdefaults.xml", w.root / "map"}});
    w.reload();
    const auto places = x4::world_places(w.store(), 44);
    CHECK_EQ(places.size(), 1u);  // (the first is a world already)
    if (places.empty()) return;
    CHECK(places[0].cluster == "Cluster_02_macro" && places[0].planets.size() == 1 && places[0].planets[0].part == "moon1" && places[0].planets[0].changes);
    const x4::NewWorld what{"Mine", "Wake up", "", "Cluster_02_macro", "moon1", "Terraforming_A", "wheat", 1000, 5};
    auto wrong = [&](auto change) {
        auto bad = what;
        change(bad);
        CHECK_THROWS(x4::add_world(w.store(), bad, 44));
    };
    wrong([](auto& b) { b.id = "1x"; });
    wrong([](auto& b) { b.id = "terraforming_a"; });
    wrong([](auto& b) { b.name = ""; });
    wrong([](auto& b) { b.cluster = "Cluster_01_macro"; });
    wrong([](auto& b) { b.part = "planet"; });
    wrong([](auto& b) { b.like = "Other"; });
    wrong([](auto& b) { b.goal = "none"; });
    wrong([](auto& b) { b.reward = -1; });
    w.save(x4::add_world(w.store(), what, 44));
    const auto made = w.store().document("md/terraforming.xml");
    auto there = [&](const char* path) { return static_cast<bool>(made->select_node(path)); };
    CHECK(there("//cue[@name='Mine']//set_terraforming_stat[@cluster='$Cluster_Mine'][@id=\"'temperature'\"]") && !there("//cue[@name='Mine']//set_terraforming_stat[@id=\"'oxygen'\"]"));
    CHECK(there("//cue[@name='Mine']//set_value[@name='$GlobalWarmingLimitTable.{$Cluster_Mine}'][@exact='6']") && there("//cue[@name='Mine_CreateOffer']//create_offer[@faction='faction.argon']"));
    std::string text;
    for (auto& x : made->select_nodes("//cue[@name='Mine']//@*")) text += x.attribute().value();
    CHECK(text.find('%') == text.npos);  // every place is filled in
    auto s = w.store();
    const auto read = s.read(kind("terraformingworld"), "Mine", 44);
    CHECK(read && read->values.at("goal").text == "'wheat'" && read->values.at("people").text == "1000" && read->values.at("reward").text == "5" && s.readable(read->values.at("mission").text, 44) == "Wake up");
    CHECK_THROWS(s.edit(kind("terraformingworld"), "Mine", {{"goal", val("zoo")}}, 44));  // (a script's text stands between ')
    CHECK_THROWS(s.edit(kind("terraformingworld"), "Mine", {{"reward", val("")}}, 44));
    CHECK(s.read(kind("terraformingworld"), "Terraforming_A", 44)->values.at("goal").nowhere);
    // the limit of warming stands in two places
    w.save(s.edit(kind("terraformingworld"), "Mine", {{"warming", val("")}, {"goal", val("'zoo'")}}, 44));
    const auto cool = w.store().document("md/terraforming.xml");
    CHECK(!cool->select_node("//cue[@name='Mine']//set_value[contains(@name,'Warming')]") && cool->select_node("//cue[@name='Mine']//set_value[@name='$Mine_Goal'][@exact=\"'zoo'\"]"));
    CHECK(x4::world_places(w.store(), 44).empty());
    w.save(w.store().remove(kind("terraformingworld"), "Mine"));
    CHECK(!w.store().document("md/terraforming.xml")->select_node("//cue[@name='Mine']"));
}

TEST(entity_makes_diplomatic_events_and_answers) {
    World w;
    w.put("lib", "<diplomacy><events>"
                 "<event id='ally_x' name='{20101,1}' duration='5'><options><option id='ally_x_statusquo' name='{20101,1}' menuposition='0'><cost money='7'/><conclusion text='a'/><relation value='0.75'/><success weight='80' selectionweightbonus='guaranteed'/></option>"
                 "<option id='ally_x_escalation' name='{20101,1}' menuposition='1'><success weight='20'/></option></options></event>"
                 "<event id='war_y' name='{20101,1}'><options><option id='other_cooperation' menuposition='-1'/><option id='other_statusquo' menuposition='0'/><option id='other_escalation' menuposition='1'/></options></event>"
                 "<event id='loose' name='{20101,1}'><options><option id='loose_statusquo'/></options></event></events></diplomacy>");
    w.put("md", "<mdscript name='Diplomacy'><cues><library name='L'><actions><do_any><set_value name='$EventAlly' exact=\"'ally_x'\"/><set_value name='$EventAlly' exact=\"'ally_z'\"/></do_any>"
                "<do_any><set_value name='$EventHostile' exact=\"'war_y'\"/></do_any></actions></library></cues></mdscript>");
    x4::write_catalog(w.root / "02.cat", {{"libraries/diplomacy.xml", w.root / "lib"}, {"md/diplomacy.xml", w.root / "md"}});
    w.reload();
    const auto moods = x4::event_moods(w.store());
    CHECK(moods.at("ally_x") == "ally" && moods.at("war_y") == "hostile" && !moods.contains("loose"));
    for (const x4::NewEvent& bad : {x4::NewEvent{"1x", "N", "", "ally_x"}, {"mine", "", "", "ally_x"}, {"mine", "N", "", "none"}, {"mine", "N", "", "loose"}, {"ally", "N", "", "ally_x"}, {"war_y", "N", "", "ally_x"}})
        CHECK_THROWS(x4::add_event(w.store(), bad, 44));
    w.save(x4::add_event(w.store(), {"mine", "Feast", "A feast", "war_y"}, 44));
    CHECK_EQ(x4::event_moods(w.store()).at("mine"), std::string("hostile"));
    auto ids = [&](const char* event) {
        std::string out;
        for (auto& r : w.store().read(kind("diplomacyevent"), event, 44)->values.at("answers").rows) out += r.at("id").text + " ";
        return out;
    };
    CHECK_EQ(ids("mine"), std::string("mine_cooperation mine_statusquo mine_escalation "));
    CHECK_EQ(w.store().readable(w.store().read(kind("diplomacyevent"), "mine", 44)->values.at("name").text, 44), std::string("Feast"));
    CHECK_THROWS(x4::add_answer(w.store(), {"mine", "More", ""}, 44));  // (three is all the menu has room for)
    // the answers begin with the game's words: another one is only the copy's
    w.save(w.store().edit(kind("diplomacyevent"), "ally_x", {{"duration", val("9")}}, 44));
    std::string made;
    w.save(x4::add_answer(w.store(), {"ally_x", "Mend it", ""}, 44, &made));
    CHECK_EQ(made, std::string("ally_x_cooperation"));
    CHECK_EQ(ids("ally_x"), std::string("ally_x_statusquo ally_x_escalation ally_x_cooperation "));
    const auto answer = w.store().read(kind("diplomacyoption"), made, 44);
    CHECK(answer->summary.added && answer->values.at("money").text == "7" && answer->values.at("weight").text == "20" && answer->values.at("bonus").text == "80");
    CHECK_EQ(w.store().readable(answer->values.at("conclusion").text, 44), std::string("Mend it"));
    w.save(w.store().remove(kind("diplomacyoption"), made));
    w.save(w.store().remove(kind("diplomacyevent"), "mine"));
    CHECK(!x4::event_moods(w.store()).contains("mine"));
    // the game's own: the script no longer draws it, and does again once it is back
    CHECK_THROWS(w.store().remove(kind("diplomacyevent"), "war_y"));  // (nothing else to draw)
    w.save(w.store().remove(kind("diplomacyevent"), "ally_x"));
    CHECK(!x4::event_moods(w.store()).contains("ally_x"));
    w.save(w.store().put_back(kind("diplomacyevent"), "ally_x"));
    CHECK(x4::event_moods(w.store()).contains("ally_x"));
    CHECK_EQ(std::string(w.store().document("md/diplomacy.xml")->select_node("//do_any[1]/set_value[1]/@exact").attribute().value()), std::string("'ally_x'"));  // (where it stood)
    // an answer goes back to its own event, also when it was the first there; the last one stays
    w.save(w.store().remove(kind("diplomacyoption"), "war_y/other_cooperation"));
    w.save(w.store().put_back(kind("diplomacyoption"), "war_y/other_cooperation"));
    CHECK_EQ(ids("war_y"), std::string("other_cooperation other_statusquo other_escalation "));
    CHECK_THROWS(w.store().remove(kind("diplomacyoption"), "loose_statusquo"));
}

TEST(entity_worlds_to_terraform_are_steps_of_a_script) {
    World w;
    w.put("tf", "<mdscript name='Terraforming'><cues><cue name='Start'><cues><cue name='Other'/><cue name='Terraforming_A'><actions><do_if value='not $A_Completed?'>"
                "<find_cluster name='$A' macro='macro.cluster_01_macro'/><initialise_terraforming cluster='$A' partname=\"'planet'\"/><set_terraforming_stat cluster='$A' id=\"'temperature'\" value='6'/>"
                "<run_actions ref='SetupGeneralProjects'><param name='Cluster' value='$A'/><param name='GlobalWarmingLimit' value='6'/></run_actions>"
                "<add_terraforming_project cluster='$A' id=\"'zoo'\"><predecessors><predecessor id=\"'x'\"/></predecessors></add_terraforming_project></do_if></actions></cue></cues></cue></cues></mdscript>");
    x4::write_catalog(w.root / "02.cat", {{"md/terraforming.xml", w.root / "tf"}});
    w.reload();
    auto s = w.store();
    const auto all = s.list(kind("terraformingworld"), 44);
    CHECK(all.size() == 1 && all[0].id == "Terraforming_A");
    const auto d = s.read(kind("terraformingworld"), "Terraforming_A", 44);
    CHECK(d->values.at("stats").rows.size() == 1 && d->values.at("warming").text == "6" && d->values.at("projects").rows[0].at("project").text == "'zoo'");
    x4::EntityValue stats, projects;
    stats.rows = {{{"stat", val("'temperature'")}, {"value", val("4")}}, {{"stat", val("'oxygen'")}, {"value", val("2")}}};
    projects.rows = {d->values.at("projects").rows[0], {{"project", val("'park'")}}};
    w.save(s.edit(kind("terraformingworld"), "Terraforming_A", {{"stats", stats}, {"projects", projects}, {"warming", val("7")}}, 44));
    const auto after = w.store().document("md/terraforming.xml");
    auto there = [&](const char* path) { return static_cast<bool>(after->select_node(path)); };
    CHECK(there("//set_terraforming_stat[@id=\"'temperature'\"][@value='4'][@cluster='$A']") && there("//set_terraforming_stat[@id=\"'oxygen'\"][@value='2'][@cluster='$A']"));
    CHECK(there("//add_terraforming_project[@id=\"'park'\"][@cluster='$A']") && there("//add_terraforming_project[@id=\"'zoo'\"]/predecessors/predecessor"));
    CHECK(there("//run_actions/param[@name='GlobalWarmingLimit'][@value='7']") && there("//run_actions/param[@name='Cluster'][@value='$A']"));
    CHECK_THROWS(w.store().remove(kind("terraformingworld"), "Terraforming_A"));
    // a switch of the packet that the world does not name yet, and back again
    auto s2 = w.store();
    CHECK(!s2.read(kind("terraformingworld"), "Terraforming_A", 44)->values.at("biosphere").nowhere);
    w.save(s2.edit(kind("terraformingworld"), "Terraforming_A", {{"biosphere", val("false")}}, 44));
    const auto off = w.store().document("md/terraforming.xml");
    CHECK(off->select_node("//run_actions[@ref='SetupGeneralProjects']/param[@name='Biosphere'][@value='false']"));
    w.save(w.store().edit(kind("terraformingworld"), "Terraforming_A", {{"biosphere", val("")}}, 44));
    const auto on = w.store().document("md/terraforming.xml");
    CHECK(!on->select_node("//param[@name='Biosphere']"));
}

// each kind has its answer: a new one is decided, not left to "not certain" by accident
TEST(in_save_knows_every_kind_and_the_fields_a_savegame_holds) {
    for (auto& k : x4::entity_kinds())
        if (x4::in_save(k.id).why.empty()) throw std::runtime_error("no answer for " + k.id);
    CHECK(x4::in_save("ship", "hull").reach == x4::InSave::Now && x4::in_save("ship", "cargo").reach == x4::InSave::Later);
    CHECK(x4::in_save("faction", "relations/faction").reach == x4::InSave::NewGame && x4::in_save("faction", "color").reach == x4::InSave::Now);
    CHECK(x4::in_save("startstation", "x").reach == x4::InSave::NewGame && x4::in_save("ware", "", "removed").reach == x4::InSave::Unsure);
    CHECK(x4::in_save("nonsense").reach == x4::InSave::Unsure && x4::in_save("").reach == x4::InSave::Unsure);
}

TEST(effect_tells_its_models_with_those_of_the_effects_it_names) {
    World w;
    w.put("fx", "<effects><effect name='flash'><references><reference effect='more' delay='0.2'/></references><elements><element ref='a_macro' duration='0.1' fadeout='0.05' minscale='1' maxscale='3'/></elements></effect>"
                "<effect name='more'><references><reference effect='flash'/></references><elements><element ref='b_macro' delay='0.3'/></elements></effect></effects>");
    x4::write_catalog(w.root / "02.cat", {{"libraries/effects.xml", w.root / "fx"}});
    w.reload();
    const auto layers = x4::effect_layers(*w.game, "flash");
    CHECK(layers.size() > 1 && layers.size() <= 64 && layers.back().macro == "a_macro" && layers.back().delay == 0 && std::abs(layers.back().fadeout - 0.05) < 1e-6 && layers.back().scale == 2);
    CHECK(std::ranges::any_of(layers, [](auto& l) { return l.macro == "b_macro" && std::abs(l.delay - 0.5) < 1e-6 && l.duration > 1; }));  // (without an end: a while)
    CHECK(x4::effect_layers(*w.game, "none").empty());
    auto edited = w.game->merge_xml("libraries/effects.xml");  // (as a page shows it before it is saved)
    edited.doc->document_element().child("effect").child("elements").child("element").attribute("duration") = 4;
    CHECK(x4::effect_layers(edited.doc->document_element(), "flash").back().duration == 4);
}

// The areas whose side bar lists its kinds (frontend: EntityNavigator, in "NPCs" and "Interface" behind a tab): a kind anywhere else could only be searched for
TEST(every_kind_with_a_page_stands_in_a_side_bar) {
    const std::set<std::string> listed{"economy", "ships", "stations", "universe", "factions", "jobs", "characters", "gamestarts", "interface", "looks", "missions"};
    for (auto& k : x4::entity_kinds()) {
        if (!k.area.empty() && !listed.contains(k.area)) throw std::runtime_error(k.id + " is in no side bar: " + k.area);
        if (!k.under.empty() && std::ranges::none_of(x4::entity_kinds(), [&](auto& o) { return o.id == k.under && o.area == k.area && o.under.empty(); })) throw std::runtime_error(k.id + " stands below nothing");
    }
}

// Signs, places of finds and target points show a model that is another thing's: making or changing one leaves that model alone
TEST(what_only_shows_a_model_leaves_it_alone) {
    World w;
    w.put("lib", "<objectspawnpoints><space macro='storage_tel_s_solid_01_macro'><spawnpoint id='1' macro='box'><position x='1' y='2' z='3'/></spawnpoint>"
                 "<spawnpoint id='2' macro='box'><position x='4' y='5' z='6'/></spawnpoint></space></objectspawnpoints>");
    w.put("signs", "<adsigns><type ref='station'><adsign ware='water' macro='sign_a'/><adsign waregroup='food' macro='sign_b'/></type>"
                   "<type ref='highway'><adsign ware='water' macro='sign_a'/></type></adsigns>");
    x4::write_catalog(w.root / "02.cat", {{"libraries/objectspawnpoints.xml", w.root / "lib"}, {"libraries/adsigns.xml", w.root / "signs"}});
    w.reload();
    const auto& place = kind("findplace");
    auto made = w.store().create(place, "pier_macro", "pier_macro", 44);
    CHECK_EQ(made.size(), std::size_t(1));  // (no macro file, no index entry)
    w.save(made);
    auto d = w.store().read(place, "pier_macro", 44);
    CHECK(d && d->macro == "pier_macro" && d->macro_path.empty());
    CHECK_EQ(d->values.at("places").rows.size(), std::size_t(1));
    w.save(w.store().remove(place, "pier_macro"));
    CHECK(!w.store().read(place, "pier_macro", 44));

    const auto& sign = kind("sign");
    CHECK_EQ(w.store().list(sign, 44).size(), std::size_t(3));
    CHECK_EQ(w.store().list(sign, 44)[0].group_name, std::string("Signs at stations"));
    w.save(w.store().edit(sign, "station_water", {{"macro", val("sign_b")}}, 44));
    w.save(w.store().edit(sign, "station_group_food", {{"macro", val("sign_a")}}, 44));
    auto signs = w.store().document("libraries/adsigns.xml");
    auto macro = [&](const char* at) { return std::string(signs->select_node((std::string("/adsigns/type") + at + "/@macro").c_str()).attribute().value()); };
    CHECK_EQ(macro("[@ref='station']/adsign[@ware]"), std::string("sign_b"));
    CHECK_EQ(macro("[@ref='station']/adsign[@waregroup]"), std::string("sign_a"));
    CHECK_EQ(macro("[@ref='highway']/adsign"), std::string("sign_a"));

    // the page of the place keeps both lists apart; a new one goes into its own
    const auto& of = kind("adsign");
    auto rows = w.store().read(of, "station", 44)->values.at("groups");
    CHECK_EQ(rows.rows.size(), std::size_t(1));
    rows.rows.push_back({{"group", val("drinks")}, {"macro", val("sign_b")}});
    w.save(w.store().edit(of, "station", {{"groups", rows}}, 44));
    signs = w.store().document("libraries/adsigns.xml");
    CHECK_EQ(signs->select_nodes("/adsigns/type[@ref='station']/adsign").size(), std::size_t(3));
    CHECK_EQ(macro("[@ref='station']/adsign[@waregroup='drinks']"), std::string("sign_b"));
    CHECK_EQ(signs->select_nodes("//adsign[@ware='']").size(), std::size_t(0));
}

TEST(diplomatic_action_copy_does_what_its_original_does) {
    World w;
    w.put("lib", "<diplomacy><actions><action id='bribe' category='negotiation' name='{20101,1}' hidden='true'><cost money='7'/></action><action id='enable_x' hidden='true'/></actions></diplomacy>");
    w.put("md", "<mdscript name='Diplomacy'><cues><cue name='A' instantiate='true'><conditions><check_value value=\"event.param.action.id == 'bribe'\"/></conditions>"
                "<actions><do_if value=\"$Operation.action.id == 'bribe' and $a\"/><do_if value=\"diplomacy.action.{'bribe'}.exists\"/></actions></cue></cues></mdscript>");
    x4::write_catalog(w.root / "02.cat", {{"libraries/diplomacy.xml", w.root / "lib"}, {"md/diplomacy.xml", w.root / "md"}});
    w.reload();
    const auto& action = kind("diplomacyaction");
    CHECK_THROWS(w.store().duplicate(action, "enable_x", "mine", "Mine", 44));  // (the game's story shows and hides it)
    w.save(w.store().duplicate(action, "bribe", "mine", "Mine", 44));
    auto at = [&](const char* path) { return std::string(w.store().document("md/diplomacy.xml")->select_node(path).attribute().value()); };
    CHECK_EQ(at("//check_value/@value"), std::string("(event.param.action.id == 'bribe' or event.param.action.id == 'mine')"));
    CHECK_EQ(at("//do_if[1]/@value"), std::string("($Operation.action.id == 'bribe' or $Operation.action.id == 'mine') and $a"));
    CHECK_EQ(at("//do_if[2]/@value"), std::string("diplomacy.action.{'bribe'}.exists"));
    CHECK_EQ(std::string(w.store().document("libraries/diplomacy.xml")->select_node("//action[@id='mine']/@hidden").attribute().value()), std::string("false"));
    w.save(w.store().remove(action, "mine"));
    CHECK(!std::filesystem::exists(w.root / "mod/md/diplomacy.xml"));
}

TEST(film_of_the_mods_own) {
    World w;
    const auto box = [](const std::string& name, const std::string& inner) {
        const auto n = static_cast<std::uint32_t>(inner.size() + 8);
        return std::string{char(n >> 24), char(n >> 16), char(n >> 8), char(n)} + name + inner;
    };
    const std::string zero(80, '\0');
    const auto track = [&](const char* type, const std::string& entry) {
        return box("trak", box("mdia", box("hdlr", zero.substr(0, 8) + type + zero.substr(0, 12)) + box("minf", box("stbl", box("stsd", zero.substr(0, 8) + entry)))));
    };
    const auto picture = [&](const char* codec, char profile) { return track("vide", box(codec, zero.substr(0, 24) + "\5" + zero.substr(0, 1) + "\2\xD0" + zero.substr(0, 50) + box("avcC", std::string("\1") + profile + "\3\x1f"))); };
    const auto bytes = [](const std::string& s) { return std::vector<std::uint8_t>(s.begin(), s.end()); };
    const auto mp4 = [&](const std::string& tracks) { return bytes(box("ftyp", "isom0000") + box("moov", tracks)); };
    const auto good = mp4(picture("avc1", 100) + track("soun", box("mp4a", zero.substr(0, 28))));
    const auto facts = x4::read_film(good);
    CHECK(facts.mp4 && facts.picture == "h264" && facts.sound == "aac" && facts.width == 1280 && facts.height == 720 && facts.profile == 100);
    const std::string mkv("\x1A\x45\xDF\xA3\x80\x18\x53\x80\x67\xA5\x16\x54\xAE\x6B\xA0\xAE\x9E\x83\x81\x01\x86\x8FV_MPEG4/ISO/AVC\xE0\x88\xB0\x82\x05\x00\xBA\x82\x02\xD0", 47);
    const auto other = x4::read_film(bytes(mkv));
    CHECK(!other.mp4 && other.picture == "h264" && other.sound.empty() && other.width == 1280 && other.height == 720);
    // what the game's video library cannot show stays out
    CHECK_THROWS(x4::add_film(w.store(), "mine", mp4(picture("hvc1", 1))));
    CHECK_THROWS(x4::add_film(w.store(), "mine", mp4(picture("avc1", 110))));
    CHECK_THROWS(x4::add_film(w.store(), "mine", mp4(picture("avc1", 100) + track("soun", box("Opus", zero.substr(0, 28))))));
    CHECK_THROWS(x4::add_film(w.store(), "../mine", good));
    CHECK_THROWS(x4::read_film(bytes("no video at all")));

    const auto put = [&](const x4::UiPictureFiles& f) { x4::write_picture(*w.base, w.root / "mod", f), w.reload(); };
    put(x4::add_film(w.store(), "mine", good));
    CHECK(std::filesystem::exists(w.root / "mod/videos/mine.mkv") && std::filesystem::exists(w.root / "mod/cutscenes/mine.xml"));
    const auto films = w.store().document(std::string(x4::kFilmLibrary));
    const auto film = films->document_element().find_child_by_attribute("film", "id", "mine");
    CHECK(film && !x4::film_file(w.store().game(), film.attribute("video").value()).empty());
    CHECK_THROWS(x4::add_film(w.store(), "mine", good));
    CHECK(x4::own_film(w.store(), "videos/mine.mkv") && !x4::own_film(w.store(), "videos/other.mkv"));
    // the video library opens a file: packed, it stays beside the catalog
    const auto packed = x4::pack_project(w.root / "mod", w.root / "out", 0);
    CHECK(std::filesystem::exists(packed.folder / "videos/mine.mkv"));
    put(x4::remove_film(w.store(), "videos/mine.mkv"));
    CHECK(!std::filesystem::exists(w.root / "mod/videos") && !std::filesystem::exists(w.root / "mod/cutscenes/mine.xml"));
}
