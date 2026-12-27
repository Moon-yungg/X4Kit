#include <set>
#include <string>

#include "check.h"
#include "x4/index.h"
#include "x4/text.h"
#include "x4/xml.h"

namespace {

// shaped like the merged index/macros.xml of game 8.00: base entries, patterns (specific ones after general ones),
// a DLC's appended entries, case-only and doubled-backslash duplicates, values with a leading '\', '.xml' and '*'
const char* kMacros = R"~(<?xml version="1.0" encoding="utf-8"?>
<index>
  <entry name="character_*" value="libraries\character_macros" />
  <entry name="basegame_map_*" value="maps\basegame_map_*" />
  <entry name="basegame_map_tutorial_two*" value="maps\basegame_map_tutorial_two_galaxy_macro.xml" />
  <entry name="tzonecluster*" value="maps\XU_ep2_universe\zones" />
  <entry name="cluster_*" value="maps\XU_ep2_universe\clusters" />
  <entry name="ship_arg_s_fighter_01_a_macro" value="assets\units\size_s\macros\ship_arg_s_fighter_01_a_macro" />
  <entry name="pier_arg_harbor_02_macro" value="assets\structures\dock\macros\pier_arg_harbor_02_macro" />
  <entry name="cluster_sm3_background_macro" value="assets\environments\cluster\macros\cluster_sm3_background_macro" />
  <entry name="lead_macro" value="\maps\lead_macro" />
  <entry value="no_name" />
  <entry name="no_value" />
  <!-- appended by a DLC -->
  <entry name="pier_arg_harbor_02_macro" value="assets\\structures\\dock\\macros\\pier_arg_harbor_02_macro" />
  <entry name="cluster_sm3_background_macro" value="extensions\ego_dlc_split\assets\environments\cluster\macros\cluster_sm3_background_macro" />
  <entry name="tzonecluster_408_*" value="extensions\ego_dlc_split\maps\XU_ep2_universe\dlc4_zones" />
  <entry name="Ship_Bor_M_Corvette_01_A_macro" value="extensions\ego_dlc_boron\assets\units\size_m\macros\ship_bor_m_corvette_01_a_macro" />
</index>
)~";

x4::IndexTable sample_table(std::set<std::string> files) {
    auto doc = x4::parse_xml(std::string_view(kMacros), "macros");
    x4::IndexTable t;
    t.add(doc->document_element(), "");
    t.set_file_check([files](std::string_view p) { return files.contains(std::string(p)); },
                     [files](std::string_view pat) {
                         for (auto& f : files)
                             if (x4::index_glob(pat, f)) return true;
                         return false;
                     });
    return t;
}

}  // namespace

TEST(index_glob_rules) {
    std::string s;
    CHECK(x4::index_glob("cluster_*", "cluster_01_macro", &s));
    CHECK_EQ(s, std::string("01_macro"));
    CHECK(x4::index_glob("TZONECLUSTER*", "tzoneCluster_408_Sector001_macro", &s));
    CHECK_EQ(s, std::string("_408_Sector001_macro"));
    CHECK(x4::index_glob("a*b*c", "axxbyyc", &s));
    CHECK_EQ(s, std::string("xx"));
    CHECK(x4::index_glob("exact", "EXACT"));
    CHECK(!x4::index_glob("exact", "exactly"));
    CHECK(!x4::index_glob("cluster_*", "clust"));
    CHECK(x4::index_glob("*", ""));
    // a pathological pattern stays fast and long input is refused, not scanned
    CHECK(!x4::index_glob("*a*a*a*a*a*a*a*b", std::string(1000, 'a')));
    CHECK(!x4::index_glob("*", std::string(5000, 'a')));
}

TEST(index_entries_paths_and_owners) {
    auto t = sample_table({});
    CHECK_EQ(t.skipped(), std::size_t(2));
    CHECK_EQ(t.entries().size(), std::size_t(13));
    auto m = t.resolve("ship_arg_s_fighter_01_a_macro");
    CHECK(m.has_value());
    CHECK_EQ(m->path, std::string("assets/units/size_s/macros/ship_arg_s_fighter_01_a_macro.xml"));
    CHECK(!m->exists);
    auto lead = t.resolve("lead_macro");
    CHECK(lead && lead->path == "maps/lead_macro.xml");
    CHECK(!t.resolve("unknown_macro").has_value());
    CHECK(!t.resolve("").has_value());

    x4::IndexTable u;
    auto doc = x4::parse_xml(std::string_view(R"(<index><entry name="a" value="x\a"/></index>)"), "a");
    u.add(doc->document_element(), "ego_dlc_boron");
    CHECK_EQ(u.entries()[0].owner, std::string("ego_dlc_boron"));
}

TEST(index_matching_case_duplicates_patterns) {
    auto t = sample_table({"maps/xu_ep2_universe/zones.xml",
                           "extensions/ego_dlc_split/maps/xu_ep2_universe/dlc4_zones.xml",
                           "maps/basegame_map_tutorial_mining_galaxy_macro.xml",
                           "assets/structures/dock/macros/pier_arg_harbor_02_macro.xml"});
    // names compare case-insensitively
    auto m = t.resolve("ship_bor_m_corvette_01_a_macro");
    CHECK(m && m->path == "extensions/ego_dlc_boron/assets/units/size_m/macros/ship_bor_m_corvette_01_a_macro.xml");
    // the last duplicate wins: a later extension's entry overwrites
    m = t.resolve("cluster_sm3_background_macro");
    CHECK(m && m->entry->value.starts_with("extensions\\"));
    // an exact name wins over a pattern that also matches it (cluster_*)
    CHECK(m && !m->entry->wildcard);
    // the most specific pattern wins, even when a general one comes first
    m = t.resolve("tzoneCluster_408_Sector001_macro");
    CHECK(m && m->path == "extensions/ego_dlc_split/maps/xu_ep2_universe/dlc4_zones.xml" && m->exists);
    m = t.resolve("tzonecluster_01_sector001_macro");
    CHECK(m && m->path == "maps/xu_ep2_universe/zones.xml");
    m = t.resolve("basegame_map_tutorial_two_clusters_galaxy_macro");
    CHECK(m && m->path == "maps/basegame_map_tutorial_two_galaxy_macro.xml");
    // a '*' in the value takes what the name's '*' matched
    // a pattern is a beginning with a '*' behind; elsewhere the star is no pattern
    x4::IndexTable mid;
    mid.add("a*z", "x", ""), mid.add("ab*", "one", ""), mid.add("ab*", "two", "");
    CHECK(!mid.resolve("a1z") && !mid.resolve("ab"));
    CHECK_EQ(mid.resolve("ABC")->path, std::string("two.xml"));
    m = t.resolve("basegame_map_tutorial_mining_galaxy_macro");
    CHECK(m && m->path == "maps/basegame_map_tutorial_mining_galaxy_macro.xml" && m->exists);

    auto r = t.report();
    CHECK_EQ(r.duplicates.size(), std::size_t(2));
    CHECK_EQ(r.duplicates[0].key, std::string("pier_arg_harbor_02_macro"));
    CHECK(r.duplicates[0].same_path);  // doubled backslashes normalize away
    CHECK(!r.duplicates[1].same_path);
    CHECK(r.duplicates[1].entries.back() == t.resolve(r.duplicates[1].key)->entry);  // (the winner stands last)
    CHECK_EQ(r.wildcards, std::size_t(6));
    // existing: zones, dlc4_zones, basegame_map_* (a file matches), both pier entries
    CHECK_EQ(r.dangling.size(), std::size_t(13 - 5));

    auto f = t.find("CORVETTE");
    CHECK(f.size() == 1 && f[0]->name == "Ship_Bor_M_Corvette_01_A_macro");
    CHECK_EQ(t.find("pier").size(), std::size_t(1));  // duplicates listed once
}

TEST(index_read_macro) {
    auto doc = x4::parse_xml(std::string_view(R"~(<?xml version="1.0" encoding="utf-8"?>
<macros>
  <macro name="other_macro" class="ship_s" />
  <macro name="ship_bor_m_corvette_01_a_macro" class="ship_m">
    <component ref="ship_bor_m_corvette_01" />
    <properties>
      <identification name="{20101,51001}" basename="{20101,51002}" description="{20101,51011}" />
    </properties>
    <connections>
      <connection ref="con_cockpit_01">
        <macro ref="cockpit_gen_virtual_01_macro" connection="ship" />
      </connection>
      <connection ref="con_empty" />
    </connections>
  </macro>
</macros>
)~"), "macro");
    auto m = x4::read_macro(*doc, "SHIP_BOR_M_CORVETTE_01_A_MACRO");
    CHECK(m.has_value());
    CHECK_EQ(m->cls, std::string("ship_m"));
    CHECK_EQ(m->component, std::string("ship_bor_m_corvette_01"));
    CHECK_EQ(m->ident_name, std::string("{20101,51001}"));
    CHECK_EQ(m->connections.size(), std::size_t(2));
    CHECK_EQ(m->connections[0].macro, std::string("cockpit_gen_virtual_01_macro"));
    CHECK_EQ(m->connections[0].connection, std::string("ship"));
    CHECK(m->connections[1].macro.empty());
    CHECK(!x4::read_macro(*doc, "missing_macro").has_value());

    // a macro with nothing in it reads as empty fields, not a crash
    auto bare = x4::parse_xml(std::string_view(R"(<macro name="m"/>)"), "bare");
    auto b = x4::read_macro(*bare, "m");
    CHECK(b && b->cls.empty() && b->component.empty() && b->connections.empty());

    auto texts = x4::parse_xml(std::string_view(R"(<language id="44"><page id="20101">
<t id="51001">Ray (Boron corvette)</t><t id="51002">Ray</t></page></language>)"), "t");
    x4::TextDb db;
    db.add(*texts);
    CHECK_EQ(x4::macro_display_name(*m, db), std::string("Ray "));
    m->ident_name.clear();
    CHECK_EQ(x4::macro_display_name(*m, db), std::string("Ray"));

    auto comps = x4::parse_xml(std::string_view(R"(<components><component name="Ship_Bor_M_Corvette_01" class="ship_m"/></components>)"), "c");
    CHECK(x4::find_component(*comps, "ship_bor_m_corvette_01"));
    CHECK(!x4::find_component(*comps, "nope"));
}
