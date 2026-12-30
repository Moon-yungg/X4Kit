#include "x4/terraform_world.h"

#include <algorithm>
#include <set>

#include "project_text.h"
#include "x4/entity.h"
#include "x4/entity_kind.h"
#include "x4/error.h"
#include "x4/message.h"

namespace x4 {

namespace {

constexpr const char *kScript = "md/terraforming.xml", *kDefaults = "libraries/mapdefaults.xml", *kProjects = "libraries/terraforming.xml";

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c += 32;
    return out;
}

void replace_all(std::string& s, std::string_view what, std::string_view by) {
    for (auto at = s.find(what); at != s.npos; at = s.find(what, at + by.size())) s.replace(at, what.size(), by);
}

// the script's own steps for a world, less its story; what stands between % is filled in.
// It starts by itself once terraforming is unlocked, in a savegame that is past that point, too: so does the Boron DLC's world
constexpr const char* kWorld = R"~(
<cue name="%ID%" checkinterval="10s">
  <conditions>
    <check_value value="Signal_Terraforming_Cues.state == cuestate.complete" />
  </conditions>
  <actions>
    <do_if value="not $%ID%_Completed?">
      <find_cluster name="$Cluster_%ID%" macro="macro.%CLUSTER%" />
      <add_to_group groupname="$TerraformingClusters" object="$Cluster_%ID%" />
      <append_to_list name="$OfferCues" exact="%ID%_CreateOffer" />
      <signal_cue cue="Refresh_Offers" check="false" />
      <initialise_terraforming cluster="$Cluster_%ID%" partname="'%PART%'" />
      <set_value name="$AddedAtmoPressureTable.{$Cluster_%ID%}" exact="($Cluster_%ID%.terraforming.stat.oxygen.value + $Cluster_%ID%.terraforming.stat.methane.value + $Cluster_%ID%.terraforming.stat.carbondioxide.value) / 4" />
      <set_value name="$%ID%_Goal" exact="'%GOAL%'" />
      <do_if value="not $Cluster_%ID%.terraforming.project.{$%ID%_Goal}.exists">
        <add_terraforming_project cluster="$Cluster_%ID%" id="$%ID%_Goal" />
      </do_if>
      <set_value name="$%ID%_HousingTargetAmount" exact="%PEOPLE%" />
      <set_value name="$%ID%_Reward" exact="%REWARD%" />
      <set_value name="$%ID%_Step" exact="0" />
    </do_if>
  </actions>
  <cues>
    <cue name="%ID%_CreateOffer">
      <conditions>
        <event_cue_signalled />
      </conditions>
      <actions>
        <find_sector name="$Sector_%ID%" space="$Cluster_%ID%" />
        <substitute_text text="$%ID%_RelocateText" source="{1004,1091}">
          <replace string="'$STATION$'" with="$HQ.knownname" />
          <replace string="'$LOCATION$'" with="$Sector_%ID%.knownname" />
        </substitute_text>
        <create_offer cue="%ID%_CreateMission" type="missiontype.think" actor="$BosoTa" difficulty="level.hard" faction="%FACTION%" group="missiongroup.terraforming" name="" description="" reward="$%ID%_Reward * 1Cr">
          <briefing>
            <objective step="1" action="objective.build_module" object="$HQ" text="{20104,61301}" />
            <objective step="2" action="objective.relocate" text="$%ID%_RelocateText" encyclopedia="$Cluster_%ID%" />
            <objective step="3" action="objective.build_project" text="terraforming.project.{$%ID%_Goal}.name" />
          </briefing>
        </create_offer>
      </actions>
    </cue>
    <cue name="%ID%_CreateMission">
      <conditions>
        <event_cue_signalled />
      </conditions>
      <actions>
        <create_mission cue="%ID%_CreateMission" offercue="%ID%_CreateMission" />
        <set_terraforming_mission_activated cluster="$Cluster_%ID%" missioncue="%ID%_CreateMission" />
        <remove_offer cue="%ID%_CreateMission" />
        <set_value name="$AcceptedOfferCue" exact="%ID%_CreateOffer" />
        <do_if value="@$AbortMissionCue">
          <signal_cue cue="$AbortMissionCue" />
        </do_if>
        <set_value name="$AbortMissionCue" exact="%ID%_AbortMission" />
        <set_value name="$%ID%_Step" exact="0" />
      </actions>
      <cues>
        <cue name="%ID%_AbortMission">
          <conditions>
            <check_any>
              <event_mission_aborted cue="%ID%_CreateMission" />
              <event_cue_signalled />
            </check_any>
          </conditions>
          <actions>
            <remove_mission cue="%ID%_CreateMission" />
            <remove_value name="$AcceptedOfferCue" />
            <remove_value name="$AbortMissionCue" />
            <set_terraforming_mission_deactivated cluster="$Cluster_%ID%" />
            <reset_cue cue="%ID%_CreateMission" />
            <reset_cue cue="%ID%_CreateOffer" />
            <signal_cue cue="Refresh_Offers" />
          </actions>
        </cue>
        <cue name="%ID%_Objective" instantiate="true" checkinterval="5s">
          <conditions>
            <check_value value="$%ID%_Step != (if not $HQ.canbuildclass.{class.ship_s} then 1 else if $HQ.cluster != $Cluster_%ID% then 2 else 3)" />
          </conditions>
          <actions>
            <set_value name="$%ID%_Step" exact="if not $HQ.canbuildclass.{class.ship_s} then 1 else if $HQ.cluster != $Cluster_%ID% then 2 else 3" />
            <update_mission cue="%ID%_CreateMission">
              <briefing replace="true">
                <objective step="1" action="objective.build_module" object="$HQ" text="{20104,61301}" completed="$%ID%_Step gt 1" />
                <objective step="2" action="objective.relocate" text="$%ID%_RelocateText" encyclopedia="$Cluster_%ID%" completed="$HQ.cluster == $Cluster_%ID%" />
                <objective step="3" action="objective.build_project" text="terraforming.project.{$%ID%_Goal}.name" completed="$Cluster_%ID%.terraforming.project.{$%ID%_Goal}.complete" />
              </briefing>
            </update_mission>
            <set_objective_from_briefing cue="%ID%_CreateMission" step="$%ID%_Step" />
          </actions>
        </cue>
      </cues>
    </cue>
    <cue name="%ID%_MissionComplete" checkinterval="5s">
      <conditions>
        <check_value value="$Cluster_%ID%.terraforming.project.{$%ID%_Goal}.complete" />
        <check_value value="$Cluster_%ID%.terraforming.stat.population.value ge $%ID%_HousingTargetAmount" />
      </conditions>
      <actions>
        <remove_from_list name="$OfferCues" exact="%ID%_CreateOffer" multiple="false" />
        <do_if value="$Cluster_%ID%.terraforming.mission.active">
          <remove_value name="$AbortMissionCue" />
          <remove_value name="$AcceptedOfferCue" />
          <remove_mission cue="%ID%_CreateMission" type="completed" />
          <do_if value="$%ID%_Reward gt 0">
            <reward_player money="$%ID%_Reward * 1Cr" />
          </do_if>
        </do_if>
        <do_else>
          <remove_offer cue="%ID%_CreateMission" />
        </do_else>
        <set_value name="$%ID%_Completed" />
        <set_terraforming_mission_completed cluster="$Cluster_%ID%" />
        <set_value name="stat.terraforming_missions_completed" operation="add" />
      </actions>
    </cue>
  </cues>
</cue>
)~";

struct Script {
    pugi::xml_node cues;                 // where the worlds stand
    std::vector<pugi::xml_node> worlds;  // their steps
};
Script script_of(const pugi::xml_document& doc) {
    Script out;
    const auto kind = find_entity_kind("terraformingworld");
    for (auto& x : doc.select_nodes(kind->rows.c_str()))
        if (kind->accept(x.node())) out.worlds.push_back(x.node());
    if (const auto start = doc.select_node("//cue[@name='Signal_Terraforming_Cues']").node()) out.cues = start.parent();
    return out;
}
pugi::xml_node setup_of(const pugi::xml_node& world) { return world.child("actions").child("do_if"); }

}  // namespace

std::vector<WorldPlace> world_places(const EntityStore& store, int lang) {
    std::vector<WorldPlace> out;
    if (!store.exists(kScript) || !store.exists(kDefaults)) return out;
    std::set<std::string> taken;
    const auto script = store.document(kScript);
    for (auto w : script_of(*script).worlds) taken.insert(lower(setup_of(w).child("find_cluster").attribute("macro").value()));
    std::set<std::string> on_the_map;
    for (auto& c : store.list(*find_entity_kind("cluster"), lang)) on_the_map.insert(lower(c.id));
    const auto defaults = store.document(kDefaults);
    for (auto d : defaults->document_element().children("dataset")) {
        const std::string macro = d.attribute("macro").value();
        if (!on_the_map.contains(lower(macro)) || taken.contains("macro." + lower(macro))) continue;
        WorldPlace place{macro, store.readable(d.child("properties").child("identification").attribute("name").value(), lang), {}};
        const auto add = [&](const pugi::xml_node& p) {
            if (const std::string part = p.attribute("part").value(); !part.empty())
                place.planets.push_back({part, store.readable(p.attribute("name").value(), lang), static_cast<bool>(p.child("shaderparams").first_child())});
        };
        for (auto p : d.child("properties").child("system").child("planets").children("planet")) {
            add(p);
            for (auto m : p.child("moons").children("moon")) add(m);
        }
        if (!place.planets.empty()) out.push_back(std::move(place));
    }
    std::ranges::sort(out, {}, &WorldPlace::name);
    return out;
}

EditedFiles add_world(const EntityStore& store, const NewWorld& what, int lang) {
    if (what.id.empty() || what.id.size() > 60 || !std::ranges::all_of(what.id, [](unsigned char c) { return c < 128 && (std::isalnum(c) || c == '_'); }) || std::isdigit(static_cast<unsigned char>(what.id[0])))
        throw Error("bad id of a world: " + what.id.substr(0, 60));
    if (what.name.empty()) throw Error("a world's mission needs a name");
    if (what.people < 0 || what.reward < 0) throw Error("people and reward are 0 or more");
    if (!store.exists(kScript)) throw Error("this game has no terraforming");
    const auto places = world_places(store, lang);
    const auto place = std::ranges::find_if(places, [&](auto& p) { return lower(p.cluster) == lower(what.cluster); });
    if (place == places.end()) throw MessageError({L("There is no planet to terraform here, or it is one already."), {}});
    if (std::ranges::none_of(place->planets, [&](auto& p) { return p.part == what.part; })) throw Error("no such planet: " + what.part);
    if (what.part.find_first_of("<>&\"'%") != what.part.npos || what.goal.find_first_of("<>&\"'%") != what.goal.npos) throw Error("this name does not go into a script");
    if (!store.document(kProjects)->document_element().child("projects").find_child_by_attribute("project", "id", what.goal.c_str())) throw Error("no such project: " + what.goal);

    EditedFiles files;
    const DocumentSource source = [&](const std::string& p, bool with) { return store.document(p, with); };
    auto& doc = editable_document(files, source, kScript);
    const auto script = script_of(doc);
    if (!script.cues) throw Error("md/terraforming.xml is built differently: no place for another world");
    if (doc.find_node([&](const pugi::xml_node& n) { return std::string_view(n.name()) == "cue" && lower(n.attribute("name").value()) == lower(what.id); })) throw Error(what.id + " is there already");
    const auto like = std::ranges::find_if(script.worlds, [&](auto& w) { return what.like == w.attribute("name").value(); });
    if (like == script.worlds.end()) throw Error("no such world: " + what.like);
    const auto from = setup_of(*like);
    const std::string theirs = from.child("initialise_terraforming").attribute("cluster").value(), ours = "$Cluster_" + what.id;

    std::string text = kWorld;
    std::string faction = from.parent().parent().select_node("cues/cue/actions/create_offer/@faction").attribute().value();
    if (!faction.starts_with("faction.")) faction = "faction.player";
    for (auto& [word, by] : std::initializer_list<std::pair<std::string, std::string>>{{"CLUSTER", lower(place->cluster)}, {"PART", what.part}, {"GOAL", what.goal},
             {"PEOPLE", std::to_string(what.people)}, {"REWARD", std::to_string(what.reward)}, {"FACTION", faction}, {"ID", what.id}})
        replace_all(text, "%" + word + "%", by);
    pugi::xml_document made;
    if (!made.load_string(text.c_str())) throw Error("the new world does not read");
    auto cues = script.cues;
    auto world = cues.append_copy(made.document_element());
    auto setup = setup_of(world);
    setup.child("find_cluster").append_attribute("comment") = place->cluster.c_str();  // (as the map writes it: the list shows its name by that)

    // the template's values and projects, about our cluster. What names other steps of its story stays there
    auto after = setup.child("initialise_terraforming");
    for (auto n : from.children()) {
        const std::string_view tag = n.name();
        if (tag != "set_terraforming_stat" && tag != "add_terraforming_project" && !(tag == "run_actions" && std::string_view(n.attribute("ref").value()).starts_with("Setup"))) continue;
        auto copy = tag == "set_terraforming_stat" ? setup.insert_copy_after(n, after) : setup.insert_copy_before(n, setup.find_child_by_attribute("set_value", "name", ("$" + what.id + "_Goal").c_str()));
        if (tag == "set_terraforming_stat") after = copy;
        bool foreign = false;
        const auto mend = [&](auto&& self, pugi::xml_node e) -> void {
            for (auto a : e.attributes()) {
                std::string v = a.value();
                if (std::string_view(a.name()) == "comment" || v.find('$') == v.npos) continue;
                // (whole names only: $Cluster_A is not the beginning of $Cluster_AB)
                for (auto at = v.find(theirs); at != v.npos; at = v.find(theirs, at + ours.size())) {
                    const auto end = at + theirs.size();
                    if (end < v.size() && (std::isalnum(static_cast<unsigned char>(v[end])) || v[end] == '_')) break;
                    v.replace(at, theirs.size(), ours);
                }
                a = v.c_str();
                replace_all(v, ours, "");
                foreign |= v.find('$') != v.npos;
            }
            for (auto c : e.children()) self(self, c);
        };
        mend(mend, copy);
        if (foreign) {
            if (after == copy) after = copy.previous_sibling();
            setup.remove_child(copy);
        }
    }
    // the limit of warming stands twice: in the projects' packet, and for gases that come later
    if (const std::string limit = setup.select_node("run_actions/param[@name='GlobalWarmingLimit']/@value").attribute().value(); !limit.empty()) {
        auto table = setup.insert_child_after("set_value", setup.child("initialise_terraforming"));
        table.append_attribute("name") = ("$GlobalWarmingLimitTable.{" + ours + "}").c_str();
        table.append_attribute("exact") = limit.c_str();
        table.append_attribute("comment") = "X4Kit";
    }
    const auto write = [&](const std::string& words) { return write_project_text(files, source, store.project(), "", escape_text(words), lang, &store.game()); };
    auto offer = world.child("cues").child("cue").child("actions").child("create_offer");
    const auto name = write(what.name), description = what.description.empty() ? name : write(what.description);
    offer.attribute("name") = name.c_str();
    offer.attribute("description") = description.c_str();
    return files;
}

}  // namespace x4
