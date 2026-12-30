// What can be put into a mission: single actions for any script, and the steps and frame of missions of one's own. Each
// follows a passage of Egosoft's scripts, named in `example` and docs/MISSIONS.md. The result is checked against the
// game's schema (mission.cpp); whether it plays well is not something a check can say.
#include "entities/entities.h"
#include "mission_script.h"

#include <cmath>

namespace x4 {

using namespace md;

namespace {

Field text_field(const char* key, const char* label, const char* help = nullptr) {
    Field f{.key = key, .label = label, .type = FieldType::Name};
    if (help) f.help = help;
    return f;
}
Field number_field(const char* key, const char* label, double min, double max, const char* unit = nullptr, FieldType type = FieldType::Integer,
                   const char* help = nullptr) {
    Field f{.key = key, .label = label, .type = type};
    f.min = min;
    f.max = max;
    if (unit) f.unit = unit;
    if (help) f.help = help;
    return f;
}
Field relation_field(const char* key, const char* label, double min) {
    auto f = number_field(key, label, min, 1, nullptr, FieldType::Number, L("In points, counted from a neutral 0; the game's missions give 1 to 12. The better the relation already is, the less the same reward adds."));
    f.standing = true;
    return f;
}
Field ref_field(const char* key, const char* label, const char* kind, bool optional = false, const char* help = nullptr) {
    Field f{.key = key, .label = label, .type = FieldType::Ref, .ref = kind};
    f.optional = optional;
    if (help) f.help = help;
    return f;
}

std::string attribute(std::string_view v) {
    std::string out;
    for (char c : v) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '"') out += "&quot;";
        else out += c;
    }
    return out;
}

const Field& field_of(const std::vector<Field>& fields, std::string_view key) {
    for (auto& f : fields)
        if (f.key == key) return f;
    throw Error("no field " + std::string(key));
}

// fills "%key%" in a passage of XML with the checked values
std::string fill(std::string_view passage, const std::map<std::string, std::string>& values) {
    std::string out;
    for (std::size_t i = 0; i < passage.size();) {
        if (passage[i] == '%')
            if (auto end = passage.find('%', i + 1); end != std::string_view::npos)
                if (auto it = values.find(std::string(passage.substr(i + 1, end - i - 1))); it != values.end()) {
                    out += attribute(it->second);
                    i = end + 1;
                    continue;
                }
        out += passage[i++];
    }
    return out;
}

// the passage behind each block; %n% is a number that no variable or cue of the script has yet
const char* passage_of(std::string_view id) {
    if (id == "wait") return R"~(<delay exact="%time%s"/>)~";
    if (id == "notify") return R"~(<show_notification text="%text%" sound="notification_generic"/>)~";
    if (id == "hint") return R"~(<show_help custom="%text%" duration="%time%s" position="1" allowclose="true" force="true"/>)~";
    if (id == "logbook") return R"~(<write_to_logbook category="general" title="%title%" text="%text%"/>)~";
    if (id == "money") return R"~(<reward_player money="%money%Cr"/>)~";
    if (id == "item") return R"~(<add_inventory entity="player.entity" ware="%ware%" exact="%amount%"/>)~";
    if (id == "relation")
        return R"~(<add_faction_relation faction="faction.player" otherfaction="%faction%" value="%value%" reason="relationchangereason.missioncompleted"/>)~";
    if (id == "objective") return R"~(<set_objective cue="%missioncue%" action="objective.custom" customaction="%text%"/>)~";
    if (id == "ships")
        return R"~(<do_all exact="1" comment="x4kit:ships">
  <find_sector name="$X4K%n%Sector" macro="%sector%"/>
  <do_if value="$X4K%n%Sector.exists">
    <do_all exact="%amount%">
      <get_safe_pos result="$X4K%n%Pos" sector="$X4K%n%Sector" min="5km" max="40km"/>
      <create_ship name="$X4K%n%Ship" macro="%ship%" sector="$X4K%n%Sector">
        <owner exact="%faction%" overridenpc="true"/>
        <pilot><select faction="%faction%" tags="tag.aipilot"/></pilot>
        <loadout><level exact="0.6"/></loadout>
        <safepos value="$X4K%n%Pos"/>
      </create_ship>
      <create_order object="$X4K%n%Ship" id="'Patrol'" default="true"><param name="space" value="$X4K%n%Sector"/></create_order>
    </do_all>
  </do_if>
</do_all>)~";

    // --- steps of a mission of one's own. Each waits for the signal of the one before (relink_mission sets the names) and
    // hands over to a building block of the game that sets the objective, the guidance and the end
    if (id == "visit")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:visit">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    <find_sector name="$Target" macro="%sector%"/>
  </actions>
  <cues>
    <cue name="Step_%n%_Run" ref="md.RML_FlyTo.FlyTo">
      <param name="EndSignalCue" value="Step_%n%_Done"/>
      <param name="MissionCue" value="Start"/>
      <param name="StartStep" value="1"/>
      <param name="Target" value="$Target"/>
    </cue>
    %end%
  </cues>
</cue>)~";
    if (id == "station")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:station">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    %space%
    <find_station name="$Target" owner="%faction%" space="$Space"/>
  </actions>
  <cues>
    <cue name="Step_%n%_Run" ref="md.RML_FlyTo.FlyTo">
      <param name="EndSignalCue" value="Step_%n%_Done"/>
      <param name="MissionCue" value="Start"/>
      <param name="StartStep" value="1"/>
      <param name="Target" value="$Target"/>
      <param name="Distance" value="%distance%km"/>
    </cue>
    %end%
  </cues>
</cue>)~";
    if (id == "deliver")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:deliver">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    %space%
    <find_station name="$Station" owner="%faction%" space="$Space"/>
    <set_value name="$DeliverWare" exact="%ware%"/>
    <set_value name="$DeliverAmount" exact="%amount%"/>
    <set_value name="$DeliveryTable" exact="table[{$DeliverWare} = $DeliverAmount]"/>
    <create_list name="$TradeOfferList"/>
    <do_if value="$Station.exists">
      <create_trade_offer name="$TradeOffer" object="$Station" buyer="$Station" ware="$DeliverWare" amount="$DeliverAmount" missioncue="Start" playeronly="true" price="$DeliverWare.averageprice"/>
      <append_to_list name="$TradeOfferList" exact="$TradeOffer"/>
    </do_if>
  </actions>
  <cues>
    <cue name="Step_%n%_Run" ref="md.RML_Deliver_Wares.DeliverWares">
      <param name="EndSignalCue" value="Step_%n%_Done"/>
      <param name="MissionCue" value="Start"/>
      <param name="StartStep" value="1"/>
      <param name="Station" value="$Station"/>
      <param name="Wares" value="$DeliveryTable"/>
      <param name="Offers" value="$TradeOfferList"/>
      <param name="PlayerOnly" value="true"/>
    </cue>
    %end%
    <cue name="Step_%n%_Offer_Left">
      <conditions><event_cue_signalled cue="Cleanup"/></conditions>
      <actions>
        <do_if value="@$TradeOffer.available"><remove_trade_offer object="$Station" tradeoffer="$TradeOffer"/></do_if>
      </actions>
    </cue>
  </cues>
</cue>)~";
    if (id == "destroy")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:destroy">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    <find_sector name="$Sector" macro="%sector%"/>
    <create_group groupname="$Targets"/>
    <do_if value="$Sector.exists">
      <get_safe_pos result="$Pos" sector="$Sector" min="5km" max="40km"/>
      <do_all exact="%amount%">
        <create_ship name="$Target" groupname="$Targets" macro="%ship%" sector="$Sector">
          <owner exact="%faction%" overridenpc="true"/>
          <pilot><select faction="%faction%" tags="tag.aipilot"/></pilot>
          <loadout><level exact="0.6"/></loadout>
          <safepos value="$Pos" max="5km"/>
        </create_ship>
        <create_order object="$Target" id="'Patrol'" default="true"><param name="space" value="$Sector"/></create_order>
      </do_all>
    </do_if>
  </actions>
  <cues>
    <cue name="Step_%n%_Run" ref="md.RML_Destroy_Components.DestroyComponents">
      <param name="EndSignalCue" value="Step_%n%_Done"/>
      <param name="MissionCue" value="Start"/>
      <param name="StartStep" value="1"/>
      <param name="Targets_Param" value="$Targets"/>
      <param name="AllowCapture" value="true"/>
      <param name="AllowAbandoned" value="true"/>
      <param name="ObjectiveIsGroup" value="true"/>
    </cue>
    %end%
  </cues>
</cue>)~";
    // the ship waits until the player is there (as gm_escort.xml's miner does), then the game's block sends it off, brings
    // the attackers in and reports the end; it knows the docks of medium and large ships only
    if (id == "escort")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:escort">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    <set_value name="$ShipFaction" exact="%faction%"/>
    <set_value name="$AttackerFaction" exact="%enemy%"/>
    <set_value name="$Attackers" exact="%amount%"/>
    <find_sector name="$Sector" macro="%sector%"/>
    <find_sector name="$Space" macro="%target%"/>
    <find_station name="$Station" owner="$ShipFaction" space="$Space"/>
    <do_if value="$Sector.exists and $Station.exists">
      <get_safe_pos result="$Pos" sector="$Sector" min="5km" max="40km"/>
      <create_ship name="$EscortShip" macro="%ship%" sector="$Sector" capturable="false" commandeerable="true">
        <owner exact="$ShipFaction" overridenpc="true"/>
        <pilot><select faction="$ShipFaction" tags="tag.aipilot"/></pilot>
        <loadout><level exact="0.5"/></loadout>
        <safepos value="$Pos"/>
      </create_ship>
      <create_order object="$EscortShip" id="'Wait'" immediate="true"><param name="holdfire" value="true"/></create_order>
    </do_if>
    <do_else>
      <signal_cue cue="Failed"/>
    </do_else>
  </actions>
  <cues>
    <cue name="Step_%n%_Meet" onfail="cancel">
      <conditions><check_value value="@$EscortShip.exists"/></conditions>
      <cues>
        <cue name="Step_%n%_Fly" ref="md.RML_FlyTo.FlyTo">
          <param name="EndSignalCue" value="Step_%n%_There"/>
          <param name="MissionCue" value="Start"/>
          <param name="StartStep" value="1"/>
          <param name="Target" value="$EscortShip"/>
          <param name="Distance" value="5km"/>
        </cue>
      </cues>
    </cue>
    <cue name="Step_%n%_There">
      <conditions><event_cue_signalled/></conditions>
      <actions>
        <do_if value="Step_%n%_There.$EndFeedbackValue" max="0">
          <signal_cue cue="Failed"/>
        </do_if>
        <do_else>
          <signal_cue cue="Step_%n%_Go"/>
        </do_else>
      </actions>
    </cue>
    <cue name="Step_%n%_Go">
      <conditions><event_cue_signalled/></conditions>
      <cues>
        <cue name="Step_%n%_Run" ref="md.RML_Escort.Escort">
          <param name="EndSignalCue" value="Step_%n%_Done"/>
          <param name="MissionCue" value="Start"/>
          <param name="StartStep" value="1"/>
          <param name="ObjectiveText" value="$Task"/>
          <param name="DepartureLocation" value="$Sector"/>
          <param name="TargetLocation" value="$Station"/>
          <param name="TargetShip" value="$EscortShip"/>
          <param name="EnemyStrength" value="$Attackers"/>
          <param name="NoBoost" value="true"/>
          <param name="Faction" value="$ShipFaction"/>
          <param name="EnemyFactions" value="$AttackerFaction"/>
        </cue>
      </cues>
    </cue>
    %end%
    <cue name="Step_%n%_Ship_Left">
      <conditions><event_cue_signalled cue="Cleanup"/></conditions>
      <actions>
        <do_if value="@$EscortShip.isoperational">
          <create_order object="$EscortShip" id="'MoveDie'" immediate="true"><param name="mintime" value="120s"/></create_order>
        </do_if>
      </actions>
    </cue>
  </cues>
</cue>)~";
    if (id == "talk")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:talk">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    %space%
    <find_station name="$Station" owner="%faction%" space="$Space"/>
    <set_value name="$Manager" exact="@$Station.tradenpc"/>
    <set_value name="$StartStep" exact="1"/>
    <do_if value="$Manager.exists">
      <set_objective cue="Start" step="$StartStep" action="objective.talkto" object="$Manager" updatebriefing="true"/>
    </do_if>
    <do_else>
      <signal_cue cue="Failed"/>
    </do_else>
  </actions>
  <cues>
    <cue name="Step_%n%_Conversation" instantiate="true">
      <conditions>
        <check_any>
          <event_conversation_started actor="$Manager"/>
          <event_conversation_returned_to_section actor="$Manager"/>
        </check_any>
        <check_value value="event.param == 'default'"/>
      </conditions>
      <actions>
        <add_player_choice text="%answer%" position="left" section="x4kit_step_%n%"/>
      </actions>
    </cue>
    <cue name="Step_%n%_Done">
      <conditions>
        <event_conversation_next_section actor="$Manager"/>
        <check_value value="event.param == 'x4kit_step_%n%'"/>
      </conditions>
      <actions>
        <show_notification text="%line%" sound="notification_generic"/>
        <cancel_cue cue="Step_%n%_Conversation"/>
        <cancel_cue cue="Step_%n%_Lost"/>
        <signal_cue cue="Completed" comment="x4kit:next"/>
      </actions>
    </cue>
    <cue name="Step_%n%_Lost">
      <conditions><event_object_destroyed object="$Manager"/></conditions>
      <actions><signal_cue cue="Failed"/></actions>
    </cue>
  </cues>
</cue>)~";
    if (id == "pause")
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:pause">
  <conditions><event_cue_signalled/></conditions>
  <actions>
    <set_value name="$Task" exact="%text%"/>
    <set_value name="$StartStep" exact="1"/>
    <set_objective cue="Start" step="$StartStep" action="objective.wait" text="%text%"/>
  </actions>
  <delay exact="%time%s"/>
  <actions>
    <signal_cue cue="Completed" comment="x4kit:next"/>
  </actions>
</cue>)~";
    return nullptr;
}

constexpr const char* kStepEnd = R"~(<cue name="Step_%n%_Done">
      <conditions><event_cue_signalled/></conditions>
      <actions>
        <do_if value="Step_%n%_Done.$EndFeedbackValue" max="0">
          <signal_cue cue="Failed"/>
        </do_if>
        <do_else>
          <signal_cue cue="Completed" comment="x4kit:next"/>
        </do_else>
      </actions>
    </cue>)~";

constexpr const char* kSpaceGalaxy = R"~(<set_value name="$Space" exact="player.galaxy"/>)~";
constexpr const char* kSpaceSector = R"~(<find_sector name="$Space" macro="%sector%"/>)~";

// The delay of the cue Offer keeps the game alive: without a station the cue resets itself, and checkinterval does not hold
// back a cue that was reset, so the game would try again without end within one frame (seen in 9.00: it hung while loading)
constexpr const char* kMission = R"~(<?xml version="1.0" encoding="utf-8"?>
<mdscript name="%script%" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="md.xsd">
  <cues>
    <cue name="Start" namespace="this" version="1" comment="x4kit:mission">
      <conditions><event_cue_signalled cue="md.Setup.Start"/></conditions>
      <actions>
        <set_value name="$MissionName" exact="%name%"/>
        <set_value name="$ClientFaction" exact="%faction%"/>
        <set_value name="$RewardCr" exact="%money%Cr"/>
      </actions>
      <cues>
        <cue name="Offer" checkinterval="30s">
          <conditions>
            <check_value value="player.sector"/>
            %requirements%
          </conditions>
          <delay exact="10s"/>
          <actions>
            %space%
            <find_station name="$OfferStation" owner="$ClientFaction" space="$Space">
              <match_relation_to object="player.entity" comparison="not" relation="killmilitary"/>
            </find_station>
            <do_if value="$OfferStation.exists">
              <create_cue_actor cue="Start" name="$Client">
                <select faction="$ClientFaction" tags="tag.crew"/>
                <owner exact="$ClientFaction"/>
              </create_cue_actor>
              <create_offer cue="Start" name="$MissionName" description="%description%" difficulty="%difficulty%" faction="$ClientFaction" type="%type%" actor="$Client" location="$OfferStation" reward="$RewardCr">
                <briefing><objective step="1" action="objective.none"/></briefing>
              </create_offer>
            </do_if>
            <do_else>
              <reset_cue cue="this"/>
            </do_else>
          </actions>
          <cues>
            <cue name="Accepted">
              <conditions>
                <event_object_signalled object="$Client" param="'accept'"/>
                <check_value value="event.param2 == Start"/>
              </conditions>
              <actions>
                <create_mission cue="Start" offercue="Start"/>
                <remove_offer cue="Start"/>
                <cancel_cue cue="OfferStationLost"/>
                <signal_cue_instantly cue="md.GenericMissions.GenericAcceptLogbookEntry" param="[$MissionName, $Client, $ClientFaction]"/>
                <signal_cue cue="Completed" comment="x4kit:next"/>
              </actions>
              <cues>
                <cue name="Aborted">
                  <conditions><event_mission_aborted cue="Start"/></conditions>
                  <actions>
                    <signal_cue_instantly cue="md.GenericMissions.GenericAbortLogbookEntry" param="[$MissionName, $Client]"/>
                    <remove_mission cue="Start" type="aborted"/>
                    <signal_cue cue="Cleanup"/>
                  </actions>
                </cue>
                <cue name="Failed">
                  <conditions><event_cue_signalled/></conditions>
                  <actions>
                    <signal_cue_instantly cue="md.GenericMissions.GenericFailLogbookEntry" param="[$MissionName, $Client, null]"/>
                    <remove_mission cue="Start" type="failed"/>
                    <signal_cue cue="Cleanup"/>
                  </actions>
                </cue>
                <cue name="Completed">
                  <conditions><event_cue_signalled/></conditions>
                  <actions>
                    <reward_player money="$RewardCr"/>
                    %relationreward%
                    <signal_cue_instantly cue="md.GenericMissions.GenericCompleteLogbookEntry" param="[$MissionName, $Client, null, $RewardCr]"/>
                    <remove_mission cue="Start" type="completed"/>
                    <signal_cue cue="Cleanup"/>
                  </actions>
                </cue>
              </cues>
            </cue>
            <cue name="OfferStationLost">
              <conditions><event_object_destroyed object="$OfferStation"/></conditions>
              <actions>
                <remove_offer cue="Start"/>
                <signal_cue cue="Cleanup"/>
              </actions>
            </cue>
          </cues>
        </cue>
        <cue name="Cleanup">
          <conditions><event_cue_signalled/></conditions>
          <delay exact="1s"/>
          <actions>
            <do_if value="$Client.exists"><destroy_object object="$Client"/></do_if>
            <cancel_cue cue="Offer"/>
          </actions>
        </cue>
      </cues>
    </cue>
  </cues>
</mdscript>
)~";

// a number not used by any name of the script
std::string free_number(const pugi::xml_document& doc) {
    const std::string all = to_string(doc);
    for (int n = 1;; ++n) {
        const auto s = std::to_string(n);
        if (!has(all, "$X4K" + s) && !has(all, "\"Step_" + s + "\"") && !has(all, "\"Step_" + s + "_") && !has(all, "x4kit_step_" + s + "'")) return s;
    }
}

pugi::xml_document parse_passage(const std::string& xml) {
    pugi::xml_document doc;
    const std::string whole = "<x>" + xml + "</x>";
    if (auto r = doc.load_string(whole.c_str(), pugi::parse_default | pugi::parse_comments); !r)
        throw Error(std::string("internal: a building block is no XML: ") + r.description());
    return doc;
}

}  // namespace

const std::vector<MissionBlock>& mission_blocks() {
    static const std::vector<MissionBlock> blocks = [] {
        const auto time = [](double most) { return number_field("time", L("Time"), 1, most, "s"); };
        const auto task = text_field("text", L("Task"), L("What the player reads in the briefing."));
        const auto space = ref_field("sector", L("Sector"), "sector", true, L("Empty: anywhere in the galaxy."));
        const auto station_of = ref_field("faction", L("Station of"), "faction", false, L("The game picks one of this faction's stations."));
        // (few enough that a slider says how much it is)
        const auto dragged = [](Field f) { f.bar = true; return f; };
        std::vector<MissionBlock> b;
        // actions, for every script
        b.push_back({"wait", L("Wait"), L("Lets time pass before the next step."), "actions", {time(86400)},
                     "md/story_paranid.xml: <actions/><delay exact=\"3s\"/><actions/>"});
        b.push_back({"notify", L("Notification"), L("A short message on the screen."), "actions", {text_field("text", L("Text"))},
                     "md/mc_management.xml: show_notification"});
        b.push_back({"hint", L("Hint on screen"), L("A box with a longer text."), "actions", {text_field("text", L("Text")), dragged(time(120))},
                     "md/rml_deliver_fleet.xml: show_help custom="});
        b.push_back({"logbook", L("Logbook entry"), L("An entry in the player's logbook."), "actions",
                     {text_field("title", L("Title")), text_field("text", L("Text"))}, "md/genericmissions.xml: GenericNewsLogbookEntry"});
        b.push_back({"objective", L("New objective"), L("Shows the player what to do next. It does not check that it is done."), "actions",
                     {text_field("text", L("Task"))}, "md/scenario_advanced.xml: set_objective action=\"objective.custom\"", true});
        b.push_back({"money", L("Reward: money"), nullptr, "actions", {number_field("money", L("Money"), 1, 1e12, "Cr")},
                     "md/story_diplomacy_intro.xml: reward_player"});
        b.push_back({"item", L("Reward: item"), L("Something for the player's inventory."), "actions",
                     {ref_field("ware", L("Item"), "item"), number_field("amount", L("Amount"), 1, 10000)}, "md/gm_prisonbreak.xml: add_inventory"});
        b.push_back({"relation", L("Reward: relation"), nullptr, "actions",
                     {ref_field("faction", L("Faction"), "faction"),
                      relation_field("value", L("Change"), -1)},
                     "md/diplomacy.xml: add_faction_relation"});
        b.push_back({"ships", L("Ships appear"), L("New ships that patrol a sector."), "actions",
                     {ref_field("ship", L("Ship"), "ship"), dragged(number_field("amount", L("Amount"), 1, 30)), ref_field("faction", L("Faction"), "faction"),
                      ref_field("sector", L("Sector"), "sector")},
                     "md/story_paranid.xml: create_ship ... safepos, create_order Patrol; md/story_diplomacy_intro.xml: get_safe_pos"});
        // steps of a mission of one's own
        b.push_back({"visit", L("Fly to a sector"), L("Done when the player is there."), "step", {task, ref_field("sector", L("Sector"), "sector")},
                     "md/gm_escort.xml: FlyTo_Ref (md.RML_FlyTo.FlyTo)"});
        b.push_back({"station", L("Fly to a station"), L("Done when the player is near it."), "step",
                     {task, station_of, space, dragged(number_field("distance", L("Distance"), 1, 50, "km"))}, "md/gm_escort.xml: FlyTo_Ref (md.RML_FlyTo.FlyTo)"});
        b.push_back({"deliver", L("Deliver wares"), L("The station buys them at the average price; the player's ships bring them."), "step",
                     {task, ref_field("ware", L("Ware"), "ware"), number_field("amount", L("Amount"), 1, 1e6), station_of, space},
                     "md/story_diplomacy_intro.xml: Pt1_Trade_Run_Start, Pt1_Deliver_Wares_Ref (md.RML_Deliver_Wares.DeliverWares)"});
        b.push_back({"destroy", L("Destroy ships"), L("The ships appear when the step begins."), "step",
                     {task, ref_field("ship", L("Ship"), "ship"), dragged(number_field("amount", L("Amount"), 1, 30)), ref_field("faction", L("Faction"), "faction"),
                      ref_field("sector", L("Sector"), "sector")},
                     "md/gm_destroy_objects.xml: DestroyComponentsRef (md.RML_Destroy_Components.DestroyComponents)"});
        b.push_back({"escort", L("Escort a ship"),
                     L("The ship waits for the player, then flies to a station of its faction. Take a medium or large one: the game's escort knows no docks for others. The attackers are ships of the enemy faction that are nearby."),
                     "step",
                     {task, ref_field("ship", L("Ship"), "ship"), ref_field("faction", L("Faction"), "faction", false, L("Who owns the ship and the station it flies to.")),
                      ref_field("sector", L("Start"), "sector"), ref_field("target", L("Destination"), "sector", false, L("The game picks one of the faction's stations there.")),
                      ref_field("enemy", L("Attacked by"), "faction"), dragged(number_field("amount", L("Attackers"), 1, 20))},
                     "md/gm_escort.xml: FlyTo_Ref, Escort_Ref (md.RML_Escort.Escort), CleanUp"});
        b.push_back({"talk", L("Talk to a station manager"), L("Done when the player has chosen your answer in the conversation."), "step",
                     {task, station_of, space, text_field("answer", L("Answer of the player")), text_field("line", L("Reply"), L("Shown as a message: there is no recording for it."))},
                     "md/gmc_improve_station_defences.xml: Report_Conman_Manager_Commhander, ..._Nextsection"});
        b.push_back({"pause", L("Let time pass"), L("The mission goes on by itself after this time."), "step", {task, time(86400)},
                     "md/scenario_advanced.xml: set_objective action=\"objective.wait\""});
        for (auto& block : b) add_help("mission." + std::string(block.id), "mission.*", block.fields);
        return b;
    }();
    return blocks;
}

const std::vector<Field>& new_mission_fields() {
    static const std::vector<Field> fields = [] {
        Field difficulty{.key = "difficulty", .label = L("Difficulty"), .type = FieldType::Choice};
        for (auto& l : kLevelNames) difficulty.choices.push_back({"level." + l, "level." + l});
        Field who{.key = "relation", .label = L("Offered to"), .type = FieldType::Choice};
        who.choices = {{"any", L("everybody")}, {"noenemy", L("everybody but enemies")}, {"friend", L("friends of the faction")}};
        std::vector<Field> all{
            text_field("name", L("Name")), text_field("description", L("Description")), difficulty,
            ref_field("faction", L("Offered by"), "faction", false, L("Who offers it, at one of its stations.")),
            ref_field("sector", L("Sector"), "sector", true, L("Empty: anywhere in the galaxy.")), who,
            number_field("minimum", L("Money the player needs"), 0, 1e12, "Cr"), number_field("money", L("Reward: money"), 0, 1e12, "Cr"),
            relation_field("reputation", L("Reward: relation"), 0)};
        add_help("mission.new", "mission.*", all);
        return all;
    }();
    return fields;
}

namespace md {

std::map<std::string, std::string> checked_values(const std::vector<Field>& fields, const std::map<std::string, std::string>& given, const BlockMaker& make) {
    std::map<std::string, std::string> out;
    for (auto& [key, v] : given) field_of(fields, key);
    for (auto& f : fields) {
        auto it = given.find(f.key);
        const std::string v = it == given.end() ? "" : std::string(trim(it->second));
        auto refuse = [&](const char* why) { throw Error(f.key + ": '" + v.substr(0, 80) + "' " + why); };
        if (v.empty()) {
            if (!f.optional) throw Error(f.key + ": is missing");
            continue;
        }
        switch (f.type) {
            case FieldType::Name: out[f.key] = make.text(v); break;
            case FieldType::Integer:
            case FieldType::Number: {
                double d = 0;
                auto r = std::from_chars(v.data(), v.data() + v.size(), d);
                if (r.ec != std::errc{} || r.ptr != v.data() + v.size() || !std::isfinite(d)) refuse("is not a number");
                if (f.type == FieldType::Integer && std::floor(d) != d) refuse("is not a whole number");
                if (d < f.min || d > f.max) refuse("is outside the allowed range");
                out[f.key] = v;
                break;
            }
            case FieldType::Ref: {
                auto literal = make.things->literal_of(f.ref, v);
                if (literal.empty()) refuse("is nothing the game has");
                out[f.key] = literal;
                break;
            }
            case FieldType::Choice:
                if (std::none_of(f.choices.begin(), f.choices.end(), [&](auto& c) { return c.value == v; })) refuse("is no choice");
                out[f.key] = v;
                break;
            default: refuse("cannot be set");
        }
    }
    return out;
}

const MissionBlock& block_of(std::string_view id) {
    for (auto& b : mission_blocks())
        if (b.id == id) return b;
    throw Error("there is no building block " + std::string(id));
}

pugi::xml_document make_block(const MissionBlock& block, const std::map<std::string, std::string>& given, const BlockMaker& make,
                              const pugi::xml_document& script) {
    auto values = checked_values(block.fields, given, make);
    values["n"] = free_number(script);
    values["missioncue"] = make.mission_cue;
    if (block.needs_mission && make.mission_cue.empty()) throw Error("this step knows no mission whose objective it could set");
    std::string xml = passage_of(block.id);
    auto replace = [&](std::string_view what, std::string_view with) {
        if (auto at = xml.find(what); at != std::string::npos) xml.replace(at, what.size(), with);
    };
    replace("%end%", kStepEnd);
    replace("%space%", values.contains("sector") ? kSpaceSector : kSpaceGalaxy);
    return parse_passage(fill(xml, values));
}

XmlDoc make_mission(const std::string& script, const std::map<std::string, std::string>& given, const BlockMaker& make) {
    auto values = checked_values(new_mission_fields(), given, make);
    values["script"] = script;
    values["type"] = "missiontype.other";
    std::string xml = kMission;
    auto replace = [&](std::string_view what, std::string_view with) {
        if (auto at = xml.find(what); at != std::string::npos) xml.replace(at, what.size(), with);
    };
    std::string requirements;
    if (values["relation"] == "noenemy") requirements += R"~(<check_value value="not $ClientFaction.hasrelation.enemy.{faction.player}"/>)~";
    if (values["relation"] == "friend") requirements += R"~(<check_value value="$ClientFaction.hasrelation.friend.{faction.player}"/>)~";
    if (values["minimum"] != "0") requirements += R"~(<check_value value="player.money ge %minimum%Cr"/>)~";
    replace("%requirements%", requirements);
    replace("%space%", values.contains("sector") ? kSpaceSector : kSpaceGalaxy);
    double reputation = 0;
    std::from_chars(values["reputation"].data(), values["reputation"].data() + values["reputation"].size(), reputation);
    replace("%relationreward%", reputation > 0 ? R"~(<add_faction_relation faction="faction.player" otherfaction="$ClientFaction" value="%reputation%" reason="relationchangereason.missioncompleted"/>)~" : "");
    return parse_xml(std::string_view(fill(xml, values)), "mission");
}

std::string step_kind(const pugi::xml_node& cue) {
    const std::string_view c = cue.attribute("comment").value();
    return c.starts_with("x4kit:step:") ? std::string(c.substr(11)) : std::string();
}

// The steps of a mission of one's own in the order they stand in: each signals the next, the last the end; the
// briefing names them all, and each knows its number in it
void relink_mission(pugi::xml_document& doc) {
    auto start = doc.document_element().child("cues").find_child_by_attribute("cue", "comment", "x4kit:mission");
    if (!start) return;
    auto accepted = start.select_node(".//cue[@name='Accepted']").node();
    std::vector<pugi::xml_node> steps;
    for (auto c : accepted.child("cues").children("cue"))
        if (!step_kind(c).empty()) steps.push_back(c);
    auto hand_over = [](pugi::xml_node part, const std::string& to) {
        for (auto& x : part.select_nodes(".//signal_cue[@comment='x4kit:next']")) x.node().attribute("cue").set_value(to.c_str());
    };
    auto name = [&](std::size_t i) { return i < steps.size() ? std::string(steps[i].attribute("name").value()) : std::string("Completed"); };
    for (auto part : accepted.children("actions")) hand_over(part, name(0));
    auto offer = start.select_node(".//create_offer").node();
    auto briefing = offer.child("briefing");
    if (!briefing) briefing = offer.append_child("briefing");
    while (briefing.first_child()) briefing.remove_child(briefing.first_child());
    std::set<std::string> kinds;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        hand_over(steps[i], name(i + 1));
        const auto number = std::to_string(i + 1);
        kinds.insert(step_kind(steps[i]));
        for (auto& x : steps[i].select_nodes(".//param[@name='StartStep']")) x.node().attribute("value").set_value(number.c_str());
        for (auto& x : steps[i].select_nodes("actions/set_value[@name='$StartStep']")) x.node().attribute("exact").set_value(number.c_str());
        auto o = briefing.append_child("objective");
        o.append_attribute("step").set_value(number.c_str());
        o.append_attribute("action").set_value("objective.custom");
        o.append_attribute("customaction").set_value(steps[i].select_node("actions/set_value[@name='$Task']/@exact").attribute().value());
    }
    if (steps.empty()) {
        auto o = briefing.append_child("objective");
        o.append_attribute("step").set_value("1");
        o.append_attribute("action").set_value("objective.none");
    }
    // the kind of mission decides its picture in the menus
    const char* type = "missiontype.other";
    if (kinds.size() == 1) {
        const auto& k = *kinds.begin();
        type = k == "deliver" ? "missiontype.deliver" : k == "destroy" ? "missiontype.destroy" : k == "talk" ? "missiontype.talkto" : k == "escort" ? "missiontype.escort"
             : k == "visit" || k == "station" ? "missiontype.explore" : type;
    }
    if (auto a = offer.attribute("type")) a.set_value(type);
}

}  // namespace md

}  // namespace x4
