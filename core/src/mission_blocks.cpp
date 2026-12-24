// What can be put into a mission: single actions for any script, and the steps and frame of missions of one's own. Each
#include <cmath>
// follows a passage of Egosoft's scripts, named in `example` and docs/MISSIONS.md. The result is checked against the
#include <cmath>
// game's schema (mission.cpp); whether it plays well is not something a check can say.
#include <cmath>
#include "entities/entities.h"
#include <cmath>
#include "mission_script.h"
#include <cmath>

#include <cmath>
namespace x4 {
#include <cmath>

#include <cmath>
using namespace md;
#include <cmath>

#include <cmath>
namespace {
#include <cmath>

#include <cmath>
Field text_field(const char* key, const char* label, const char* help = nullptr) {
#include <cmath>
    Field f{.key = key, .label = label, .type = FieldType::Name};
#include <cmath>
    if (help) f.help = help;
#include <cmath>
    return f;
#include <cmath>
}
#include <cmath>
Field number_field(const char* key, const char* label, double min, double max, const char* unit = nullptr, FieldType type = FieldType::Integer,
#include <cmath>
                   const char* help = nullptr) {
#include <cmath>
    Field f{.key = key, .label = label, .type = type};
#include <cmath>
    f.min = min;
#include <cmath>
    f.max = max;
#include <cmath>
    if (unit) f.unit = unit;
#include <cmath>
    if (help) f.help = help;
#include <cmath>
    return f;
#include <cmath>
}
#include <cmath>
Field relation_field(const char* key, const char* label, double min) {
#include <cmath>
    auto f = number_field(key, label, min, 1, nullptr, FieldType::Number, L("In points, counted from a neutral 0; the game's missions give 1 to 12. The better the relation already is, the less the same reward adds."));
#include <cmath>
    f.standing = true;
#include <cmath>
    return f;
#include <cmath>
}
#include <cmath>
Field ref_field(const char* key, const char* label, const char* kind, bool optional = false, const char* help = nullptr) {
#include <cmath>
    Field f{.key = key, .label = label, .type = FieldType::Ref, .ref = kind};
#include <cmath>
    f.optional = optional;
#include <cmath>
    if (help) f.help = help;
#include <cmath>
    return f;
#include <cmath>
}
#include <cmath>

#include <cmath>
std::string attribute(std::string_view v) {
#include <cmath>
    std::string out;
#include <cmath>
    for (char c : v) {
#include <cmath>
        if (c == '&') out += "&amp;";
#include <cmath>
        else if (c == '<') out += "&lt;";
#include <cmath>
        else if (c == '"') out += "&quot;";
#include <cmath>
        else out += c;
#include <cmath>
    }
#include <cmath>
    return out;
#include <cmath>
}
#include <cmath>

#include <cmath>
const Field& field_of(const std::vector<Field>& fields, std::string_view key) {
#include <cmath>
    for (auto& f : fields)
#include <cmath>
        if (f.key == key) return f;
#include <cmath>
    throw Error("no field " + std::string(key));
#include <cmath>
}
#include <cmath>

#include <cmath>
// fills "%key%" in a passage of XML with the checked values
#include <cmath>
std::string fill(std::string_view passage, const std::map<std::string, std::string>& values) {
#include <cmath>
    std::string out;
#include <cmath>
    for (std::size_t i = 0; i < passage.size();) {
#include <cmath>
        if (passage[i] == '%')
#include <cmath>
            if (auto end = passage.find('%', i + 1); end != std::string_view::npos)
#include <cmath>
                if (auto it = values.find(std::string(passage.substr(i + 1, end - i - 1))); it != values.end()) {
#include <cmath>
                    out += attribute(it->second);
#include <cmath>
                    i = end + 1;
#include <cmath>
                    continue;
#include <cmath>
                }
#include <cmath>
        out += passage[i++];
#include <cmath>
    }
#include <cmath>
    return out;
#include <cmath>
}
#include <cmath>

#include <cmath>
// the passage behind each block; %n% is a number that no variable or cue of the script has yet
#include <cmath>
const char* passage_of(std::string_view id) {
#include <cmath>
    if (id == "wait") return R"~(<delay exact="%time%s"/>)~";
#include <cmath>
    if (id == "notify") return R"~(<show_notification text="%text%" sound="notification_generic"/>)~";
#include <cmath>
    if (id == "hint") return R"~(<show_help custom="%text%" duration="%time%s" position="1" allowclose="true" force="true"/>)~";
#include <cmath>
    if (id == "logbook") return R"~(<write_to_logbook category="general" title="%title%" text="%text%"/>)~";
#include <cmath>
    if (id == "money") return R"~(<reward_player money="%money%Cr"/>)~";
#include <cmath>
    if (id == "item") return R"~(<add_inventory entity="player.entity" ware="%ware%" exact="%amount%"/>)~";
#include <cmath>
    if (id == "relation")
#include <cmath>
        return R"~(<add_faction_relation faction="faction.player" otherfaction="%faction%" value="%value%" reason="relationchangereason.missioncompleted"/>)~";
#include <cmath>
    if (id == "objective") return R"~(<set_objective cue="%missioncue%" action="objective.custom" customaction="%text%"/>)~";
#include <cmath>
    if (id == "ships")
#include <cmath>
        return R"~(<do_all exact="1" comment="x4kit:ships">
#include <cmath>
  <find_sector name="$X4K%n%Sector" macro="%sector%"/>
#include <cmath>
  <do_if value="$X4K%n%Sector.exists">
#include <cmath>
    <do_all exact="%amount%">
#include <cmath>
      <get_safe_pos result="$X4K%n%Pos" sector="$X4K%n%Sector" min="5km" max="40km"/>
#include <cmath>
      <create_ship name="$X4K%n%Ship" macro="%ship%" sector="$X4K%n%Sector">
#include <cmath>
        <owner exact="%faction%" overridenpc="true"/>
#include <cmath>
        <pilot><select faction="%faction%" tags="tag.aipilot"/></pilot>
#include <cmath>
        <loadout><level exact="0.6"/></loadout>
#include <cmath>
        <safepos value="$X4K%n%Pos"/>
#include <cmath>
      </create_ship>
#include <cmath>
      <create_order object="$X4K%n%Ship" id="'Patrol'" default="true"><param name="space" value="$X4K%n%Sector"/></create_order>
#include <cmath>
    </do_all>
#include <cmath>
  </do_if>
#include <cmath>
</do_all>)~";
#include <cmath>

#include <cmath>
    // --- steps of a mission of one's own. Each waits for the signal of the one before (relink_mission sets the names) and
#include <cmath>
    // hands over to a building block of the game that sets the objective, the guidance and the end
#include <cmath>
    if (id == "visit")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:visit">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    <find_sector name="$Target" macro="%sector%"/>
#include <cmath>
  </actions>
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Step_%n%_Run" ref="md.RML_FlyTo.FlyTo">
#include <cmath>
      <param name="EndSignalCue" value="Step_%n%_Done"/>
#include <cmath>
      <param name="MissionCue" value="Start"/>
#include <cmath>
      <param name="StartStep" value="1"/>
#include <cmath>
      <param name="Target" value="$Target"/>
#include <cmath>
    </cue>
#include <cmath>
    %end%
#include <cmath>
  </cues>
#include <cmath>
</cue>)~";
#include <cmath>
    if (id == "station")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:station">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    %space%
#include <cmath>
    <find_station name="$Target" owner="%faction%" space="$Space"/>
#include <cmath>
  </actions>
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Step_%n%_Run" ref="md.RML_FlyTo.FlyTo">
#include <cmath>
      <param name="EndSignalCue" value="Step_%n%_Done"/>
#include <cmath>
      <param name="MissionCue" value="Start"/>
#include <cmath>
      <param name="StartStep" value="1"/>
#include <cmath>
      <param name="Target" value="$Target"/>
#include <cmath>
      <param name="Distance" value="%distance%km"/>
#include <cmath>
    </cue>
#include <cmath>
    %end%
#include <cmath>
  </cues>
#include <cmath>
</cue>)~";
#include <cmath>
    if (id == "deliver")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:deliver">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    %space%
#include <cmath>
    <find_station name="$Station" owner="%faction%" space="$Space"/>
#include <cmath>
    <set_value name="$DeliverWare" exact="%ware%"/>
#include <cmath>
    <set_value name="$DeliverAmount" exact="%amount%"/>
#include <cmath>
    <set_value name="$DeliveryTable" exact="table[{$DeliverWare} = $DeliverAmount]"/>
#include <cmath>
    <create_list name="$TradeOfferList"/>
#include <cmath>
    <do_if value="$Station.exists">
#include <cmath>
      <create_trade_offer name="$TradeOffer" object="$Station" buyer="$Station" ware="$DeliverWare" amount="$DeliverAmount" missioncue="Start" playeronly="true" price="$DeliverWare.averageprice"/>
#include <cmath>
      <append_to_list name="$TradeOfferList" exact="$TradeOffer"/>
#include <cmath>
    </do_if>
#include <cmath>
  </actions>
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Step_%n%_Run" ref="md.RML_Deliver_Wares.DeliverWares">
#include <cmath>
      <param name="EndSignalCue" value="Step_%n%_Done"/>
#include <cmath>
      <param name="MissionCue" value="Start"/>
#include <cmath>
      <param name="StartStep" value="1"/>
#include <cmath>
      <param name="Station" value="$Station"/>
#include <cmath>
      <param name="Wares" value="$DeliveryTable"/>
#include <cmath>
      <param name="Offers" value="$TradeOfferList"/>
#include <cmath>
      <param name="PlayerOnly" value="true"/>
#include <cmath>
    </cue>
#include <cmath>
    %end%
#include <cmath>
    <cue name="Step_%n%_Offer_Left">
#include <cmath>
      <conditions><event_cue_signalled cue="Cleanup"/></conditions>
#include <cmath>
      <actions>
#include <cmath>
        <do_if value="@$TradeOffer.available"><remove_trade_offer object="$Station" tradeoffer="$TradeOffer"/></do_if>
#include <cmath>
      </actions>
#include <cmath>
    </cue>
#include <cmath>
  </cues>
#include <cmath>
</cue>)~";
#include <cmath>
    if (id == "destroy")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:destroy">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    <find_sector name="$Sector" macro="%sector%"/>
#include <cmath>
    <create_group groupname="$Targets"/>
#include <cmath>
    <do_if value="$Sector.exists">
#include <cmath>
      <get_safe_pos result="$Pos" sector="$Sector" min="5km" max="40km"/>
#include <cmath>
      <do_all exact="%amount%">
#include <cmath>
        <create_ship name="$Target" groupname="$Targets" macro="%ship%" sector="$Sector">
#include <cmath>
          <owner exact="%faction%" overridenpc="true"/>
#include <cmath>
          <pilot><select faction="%faction%" tags="tag.aipilot"/></pilot>
#include <cmath>
          <loadout><level exact="0.6"/></loadout>
#include <cmath>
          <safepos value="$Pos" max="5km"/>
#include <cmath>
        </create_ship>
#include <cmath>
        <create_order object="$Target" id="'Patrol'" default="true"><param name="space" value="$Sector"/></create_order>
#include <cmath>
      </do_all>
#include <cmath>
    </do_if>
#include <cmath>
  </actions>
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Step_%n%_Run" ref="md.RML_Destroy_Components.DestroyComponents">
#include <cmath>
      <param name="EndSignalCue" value="Step_%n%_Done"/>
#include <cmath>
      <param name="MissionCue" value="Start"/>
#include <cmath>
      <param name="StartStep" value="1"/>
#include <cmath>
      <param name="Targets_Param" value="$Targets"/>
#include <cmath>
      <param name="AllowCapture" value="true"/>
#include <cmath>
      <param name="AllowAbandoned" value="true"/>
#include <cmath>
      <param name="ObjectiveIsGroup" value="true"/>
#include <cmath>
    </cue>
#include <cmath>
    %end%
#include <cmath>
  </cues>
#include <cmath>
</cue>)~";
#include <cmath>
    // the ship waits until the player is there (as gm_escort.xml's miner does), then the game's block sends it off, brings
#include <cmath>
    // the attackers in and reports the end; it knows the docks of medium and large ships only
#include <cmath>
    if (id == "escort")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:escort">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    <set_value name="$ShipFaction" exact="%faction%"/>
#include <cmath>
    <set_value name="$AttackerFaction" exact="%enemy%"/>
#include <cmath>
    <set_value name="$Attackers" exact="%amount%"/>
#include <cmath>
    <find_sector name="$Sector" macro="%sector%"/>
#include <cmath>
    <find_sector name="$Space" macro="%target%"/>
#include <cmath>
    <find_station name="$Station" owner="$ShipFaction" space="$Space"/>
#include <cmath>
    <do_if value="$Sector.exists and $Station.exists">
#include <cmath>
      <get_safe_pos result="$Pos" sector="$Sector" min="5km" max="40km"/>
#include <cmath>
      <create_ship name="$EscortShip" macro="%ship%" sector="$Sector" capturable="false" commandeerable="true">
#include <cmath>
        <owner exact="$ShipFaction" overridenpc="true"/>
#include <cmath>
        <pilot><select faction="$ShipFaction" tags="tag.aipilot"/></pilot>
#include <cmath>
        <loadout><level exact="0.5"/></loadout>
#include <cmath>
        <safepos value="$Pos"/>
#include <cmath>
      </create_ship>
#include <cmath>
      <create_order object="$EscortShip" id="'Wait'" immediate="true"><param name="holdfire" value="true"/></create_order>
#include <cmath>
    </do_if>
#include <cmath>
    <do_else>
#include <cmath>
      <signal_cue cue="Failed"/>
#include <cmath>
    </do_else>
#include <cmath>
  </actions>
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Step_%n%_Meet" onfail="cancel">
#include <cmath>
      <conditions><check_value value="@$EscortShip.exists"/></conditions>
#include <cmath>
      <cues>
#include <cmath>
        <cue name="Step_%n%_Fly" ref="md.RML_FlyTo.FlyTo">
#include <cmath>
          <param name="EndSignalCue" value="Step_%n%_There"/>
#include <cmath>
          <param name="MissionCue" value="Start"/>
#include <cmath>
          <param name="StartStep" value="1"/>
#include <cmath>
          <param name="Target" value="$EscortShip"/>
#include <cmath>
          <param name="Distance" value="5km"/>
#include <cmath>
        </cue>
#include <cmath>
      </cues>
#include <cmath>
    </cue>
#include <cmath>
    <cue name="Step_%n%_There">
#include <cmath>
      <conditions><event_cue_signalled/></conditions>
#include <cmath>
      <actions>
#include <cmath>
        <do_if value="Step_%n%_There.$EndFeedbackValue" max="0">
#include <cmath>
          <signal_cue cue="Failed"/>
#include <cmath>
        </do_if>
#include <cmath>
        <do_else>
#include <cmath>
          <signal_cue cue="Step_%n%_Go"/>
#include <cmath>
        </do_else>
#include <cmath>
      </actions>
#include <cmath>
    </cue>
#include <cmath>
    <cue name="Step_%n%_Go">
#include <cmath>
      <conditions><event_cue_signalled/></conditions>
#include <cmath>
      <cues>
#include <cmath>
        <cue name="Step_%n%_Run" ref="md.RML_Escort.Escort">
#include <cmath>
          <param name="EndSignalCue" value="Step_%n%_Done"/>
#include <cmath>
          <param name="MissionCue" value="Start"/>
#include <cmath>
          <param name="StartStep" value="1"/>
#include <cmath>
          <param name="ObjectiveText" value="$Task"/>
#include <cmath>
          <param name="DepartureLocation" value="$Sector"/>
#include <cmath>
          <param name="TargetLocation" value="$Station"/>
#include <cmath>
          <param name="TargetShip" value="$EscortShip"/>
#include <cmath>
          <param name="EnemyStrength" value="$Attackers"/>
#include <cmath>
          <param name="NoBoost" value="true"/>
#include <cmath>
          <param name="Faction" value="$ShipFaction"/>
#include <cmath>
          <param name="EnemyFactions" value="$AttackerFaction"/>
#include <cmath>
        </cue>
#include <cmath>
      </cues>
#include <cmath>
    </cue>
#include <cmath>
    %end%
#include <cmath>
    <cue name="Step_%n%_Ship_Left">
#include <cmath>
      <conditions><event_cue_signalled cue="Cleanup"/></conditions>
#include <cmath>
      <actions>
#include <cmath>
        <do_if value="@$EscortShip.isoperational">
#include <cmath>
          <create_order object="$EscortShip" id="'MoveDie'" immediate="true"><param name="mintime" value="120s"/></create_order>
#include <cmath>
        </do_if>
#include <cmath>
      </actions>
#include <cmath>
    </cue>
#include <cmath>
  </cues>
#include <cmath>
</cue>)~";
#include <cmath>
    if (id == "talk")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:talk">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    %space%
#include <cmath>
    <find_station name="$Station" owner="%faction%" space="$Space"/>
#include <cmath>
    <set_value name="$Manager" exact="@$Station.tradenpc"/>
#include <cmath>
    <set_value name="$StartStep" exact="1"/>
#include <cmath>
    <do_if value="$Manager.exists">
#include <cmath>
      <set_objective cue="Start" step="$StartStep" action="objective.talkto" object="$Manager" updatebriefing="true"/>
#include <cmath>
    </do_if>
#include <cmath>
    <do_else>
#include <cmath>
      <signal_cue cue="Failed"/>
#include <cmath>
    </do_else>
#include <cmath>
  </actions>
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Step_%n%_Conversation" instantiate="true">
#include <cmath>
      <conditions>
#include <cmath>
        <check_any>
#include <cmath>
          <event_conversation_started actor="$Manager"/>
#include <cmath>
          <event_conversation_returned_to_section actor="$Manager"/>
#include <cmath>
        </check_any>
#include <cmath>
        <check_value value="event.param == 'default'"/>
#include <cmath>
      </conditions>
#include <cmath>
      <actions>
#include <cmath>
        <add_player_choice text="%answer%" position="left" section="x4kit_step_%n%"/>
#include <cmath>
      </actions>
#include <cmath>
    </cue>
#include <cmath>
    <cue name="Step_%n%_Done">
#include <cmath>
      <conditions>
#include <cmath>
        <event_conversation_next_section actor="$Manager"/>
#include <cmath>
        <check_value value="event.param == 'x4kit_step_%n%'"/>
#include <cmath>
      </conditions>
#include <cmath>
      <actions>
#include <cmath>
        <show_notification text="%line%" sound="notification_generic"/>
#include <cmath>
        <cancel_cue cue="Step_%n%_Conversation"/>
#include <cmath>
        <cancel_cue cue="Step_%n%_Lost"/>
#include <cmath>
        <signal_cue cue="Completed" comment="x4kit:next"/>
#include <cmath>
      </actions>
#include <cmath>
    </cue>
#include <cmath>
    <cue name="Step_%n%_Lost">
#include <cmath>
      <conditions><event_object_destroyed object="$Manager"/></conditions>
#include <cmath>
      <actions><signal_cue cue="Failed"/></actions>
#include <cmath>
    </cue>
#include <cmath>
  </cues>
#include <cmath>
</cue>)~";
#include <cmath>
    if (id == "pause")
#include <cmath>
        return R"~(<cue name="Step_%n%" namespace="this" comment="x4kit:step:pause">
#include <cmath>
  <conditions><event_cue_signalled/></conditions>
#include <cmath>
  <actions>
#include <cmath>
    <set_value name="$Task" exact="%text%"/>
#include <cmath>
    <set_value name="$StartStep" exact="1"/>
#include <cmath>
    <set_objective cue="Start" step="$StartStep" action="objective.wait" text="%text%"/>
#include <cmath>
  </actions>
#include <cmath>
  <delay exact="%time%s"/>
#include <cmath>
  <actions>
#include <cmath>
    <signal_cue cue="Completed" comment="x4kit:next"/>
#include <cmath>
  </actions>
#include <cmath>
</cue>)~";
#include <cmath>
    return nullptr;
#include <cmath>
}
#include <cmath>

#include <cmath>
constexpr const char* kStepEnd = R"~(<cue name="Step_%n%_Done">
#include <cmath>
      <conditions><event_cue_signalled/></conditions>
#include <cmath>
      <actions>
#include <cmath>
        <do_if value="Step_%n%_Done.$EndFeedbackValue" max="0">
#include <cmath>
          <signal_cue cue="Failed"/>
#include <cmath>
        </do_if>
#include <cmath>
        <do_else>
#include <cmath>
          <signal_cue cue="Completed" comment="x4kit:next"/>
#include <cmath>
        </do_else>
#include <cmath>
      </actions>
#include <cmath>
    </cue>)~";
#include <cmath>

#include <cmath>
constexpr const char* kSpaceGalaxy = R"~(<set_value name="$Space" exact="player.galaxy"/>)~";
#include <cmath>
constexpr const char* kSpaceSector = R"~(<find_sector name="$Space" macro="%sector%"/>)~";
#include <cmath>

#include <cmath>
constexpr const char* kMission = R"~(<?xml version="1.0" encoding="utf-8"?>
#include <cmath>
<mdscript name="%script%" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="md.xsd">
#include <cmath>
  <cues>
#include <cmath>
    <cue name="Start" namespace="this" version="1" comment="x4kit:mission">
#include <cmath>
      <conditions><event_cue_signalled cue="md.Setup.Start"/></conditions>
#include <cmath>
      <actions>
#include <cmath>
        <set_value name="$MissionName" exact="%name%"/>
#include <cmath>
        <set_value name="$ClientFaction" exact="%faction%"/>
#include <cmath>
        <set_value name="$RewardCr" exact="%money%Cr"/>
#include <cmath>
      </actions>
#include <cmath>
      <cues>
#include <cmath>
        <cue name="Offer" checkinterval="30s">
#include <cmath>
          <conditions>
#include <cmath>
            <check_value value="player.sector"/>
#include <cmath>
            %requirements%
#include <cmath>
          </conditions>
#include <cmath>
          <actions>
#include <cmath>
            %space%
#include <cmath>
            <find_station name="$OfferStation" owner="$ClientFaction" space="$Space">
#include <cmath>
              <match_relation_to object="player.entity" comparison="not" relation="killmilitary"/>
#include <cmath>
            </find_station>
#include <cmath>
            <do_if value="$OfferStation.exists">
#include <cmath>
              <create_cue_actor cue="Start" name="$Client">
#include <cmath>
                <select faction="$ClientFaction" tags="tag.crew"/>
#include <cmath>
                <owner exact="$ClientFaction"/>
#include <cmath>
              </create_cue_actor>
#include <cmath>
              <create_offer cue="Start" name="$MissionName" description="%description%" difficulty="%difficulty%" faction="$ClientFaction" type="%type%" actor="$Client" location="$OfferStation" reward="$RewardCr">
#include <cmath>
                <briefing><objective step="1" action="objective.none"/></briefing>
#include <cmath>
              </create_offer>
#include <cmath>
            </do_if>
#include <cmath>
            <do_else>
#include <cmath>
              <reset_cue cue="this"/>
#include <cmath>
            </do_else>
#include <cmath>
          </actions>
#include <cmath>
          <cues>
#include <cmath>
            <cue name="Accepted">
#include <cmath>
              <conditions>
#include <cmath>
                <event_object_signalled object="$Client" param="'accept'"/>
#include <cmath>
                <check_value value="event.param2 == Start"/>
#include <cmath>
              </conditions>
#include <cmath>
              <actions>
#include <cmath>
                <create_mission cue="Start" offercue="Start"/>
#include <cmath>
                <remove_offer cue="Start"/>
#include <cmath>
                <cancel_cue cue="OfferStationLost"/>
#include <cmath>
                <signal_cue_instantly cue="md.GenericMissions.GenericAcceptLogbookEntry" param="[$MissionName, $Client, $ClientFaction]"/>
#include <cmath>
                <signal_cue cue="Completed" comment="x4kit:next"/>
#include <cmath>
              </actions>
#include <cmath>
              <cues>
#include <cmath>
                <cue name="Aborted">
#include <cmath>
                  <conditions><event_mission_aborted cue="Start"/></conditions>
#include <cmath>
                  <actions>
#include <cmath>
                    <signal_cue_instantly cue="md.GenericMissions.GenericAbortLogbookEntry" param="[$MissionName, $Client]"/>
#include <cmath>
                    <remove_mission cue="Start" type="aborted"/>
#include <cmath>
                    <signal_cue cue="Cleanup"/>
#include <cmath>
                  </actions>
#include <cmath>
                </cue>
#include <cmath>
                <cue name="Failed">
#include <cmath>
                  <conditions><event_cue_signalled/></conditions>
#include <cmath>
                  <actions>
#include <cmath>
                    <signal_cue_instantly cue="md.GenericMissions.GenericFailLogbookEntry" param="[$MissionName, $Client, null]"/>
#include <cmath>
                    <remove_mission cue="Start" type="failed"/>
#include <cmath>
                    <signal_cue cue="Cleanup"/>
#include <cmath>
                  </actions>
#include <cmath>
                </cue>
#include <cmath>
                <cue name="Completed">
#include <cmath>
                  <conditions><event_cue_signalled/></conditions>
#include <cmath>
                  <actions>
#include <cmath>
                    <reward_player money="$RewardCr"/>
#include <cmath>
                    %relationreward%
#include <cmath>
                    <signal_cue_instantly cue="md.GenericMissions.GenericCompleteLogbookEntry" param="[$MissionName, $Client, null, $RewardCr]"/>
#include <cmath>
                    <remove_mission cue="Start" type="completed"/>
#include <cmath>
                    <signal_cue cue="Cleanup"/>
#include <cmath>
                  </actions>
#include <cmath>
                </cue>
#include <cmath>
              </cues>
#include <cmath>
            </cue>
#include <cmath>
            <cue name="OfferStationLost">
#include <cmath>
              <conditions><event_object_destroyed object="$OfferStation"/></conditions>
#include <cmath>
              <actions>
#include <cmath>
                <remove_offer cue="Start"/>
#include <cmath>
                <signal_cue cue="Cleanup"/>
#include <cmath>
              </actions>
#include <cmath>
            </cue>
#include <cmath>
          </cues>
#include <cmath>
        </cue>
#include <cmath>
        <cue name="Cleanup">
#include <cmath>
          <conditions><event_cue_signalled/></conditions>
#include <cmath>
          <delay exact="1s"/>
#include <cmath>
          <actions>
#include <cmath>
            <do_if value="$Client.exists"><destroy_object object="$Client"/></do_if>
#include <cmath>
            <cancel_cue cue="Offer"/>
#include <cmath>
          </actions>
#include <cmath>
        </cue>
#include <cmath>
      </cues>
#include <cmath>
    </cue>
#include <cmath>
  </cues>
#include <cmath>
</mdscript>
#include <cmath>
)~";
#include <cmath>

#include <cmath>
// a number not used by any name of the script
#include <cmath>
std::string free_number(const pugi::xml_document& doc) {
#include <cmath>
    const std::string all = to_string(doc);
#include <cmath>
    for (int n = 1;; ++n) {
#include <cmath>
        const auto s = std::to_string(n);
#include <cmath>
        if (!has(all, "$X4K" + s) && !has(all, "\"Step_" + s + "\"") && !has(all, "\"Step_" + s + "_") && !has(all, "x4kit_step_" + s + "'")) return s;
#include <cmath>
    }
#include <cmath>
}
#include <cmath>

#include <cmath>
pugi::xml_document parse_passage(const std::string& xml) {
#include <cmath>
    pugi::xml_document doc;
#include <cmath>
    const std::string whole = "<x>" + xml + "</x>";
#include <cmath>
    if (auto r = doc.load_string(whole.c_str(), pugi::parse_default | pugi::parse_comments); !r)
#include <cmath>
        throw Error(std::string("internal: a building block is no XML: ") + r.description());
#include <cmath>
    return doc;
#include <cmath>
}
#include <cmath>

#include <cmath>
}  // namespace
#include <cmath>

#include <cmath>
const std::vector<MissionBlock>& mission_blocks() {
#include <cmath>
    static const std::vector<MissionBlock> blocks = [] {
#include <cmath>
        const auto time = [](double most) { return number_field("time", L("Time"), 1, most, "s"); };
#include <cmath>
        const auto task = text_field("text", L("Task"), L("What the player reads in the briefing."));
#include <cmath>
        const auto space = ref_field("sector", L("Sector"), "sector", true, L("Empty: anywhere in the galaxy."));
#include <cmath>
        const auto station_of = ref_field("faction", L("Station of"), "faction", false, L("The game picks one of this faction's stations."));
#include <cmath>
        // (few enough that a slider says how much it is)
#include <cmath>
        const auto dragged = [](Field f) { f.bar = true; return f; };
#include <cmath>
        std::vector<MissionBlock> b;
#include <cmath>
        // actions, for every script
#include <cmath>
        b.push_back({"wait", L("Wait"), L("Lets time pass before the next step."), "actions", {time(86400)},
#include <cmath>
                     "md/story_paranid.xml: <actions/><delay exact=\"3s\"/><actions/>"});
#include <cmath>
        b.push_back({"notify", L("Notification"), L("A short message on the screen."), "actions", {text_field("text", L("Text"))},
#include <cmath>
                     "md/mc_management.xml: show_notification"});
#include <cmath>
        b.push_back({"hint", L("Hint on screen"), L("A box with a longer text."), "actions", {text_field("text", L("Text")), dragged(time(120))},
#include <cmath>
                     "md/rml_deliver_fleet.xml: show_help custom="});
#include <cmath>
        b.push_back({"logbook", L("Logbook entry"), L("An entry in the player's logbook."), "actions",
#include <cmath>
                     {text_field("title", L("Title")), text_field("text", L("Text"))}, "md/genericmissions.xml: GenericNewsLogbookEntry"});
#include <cmath>
        b.push_back({"objective", L("New objective"), L("Shows the player what to do next. It does not check that it is done."), "actions",
#include <cmath>
                     {text_field("text", L("Task"))}, "md/scenario_advanced.xml: set_objective action=\"objective.custom\"", true});
#include <cmath>
        b.push_back({"money", L("Reward: money"), nullptr, "actions", {number_field("money", L("Money"), 1, 1e12, "Cr")},
#include <cmath>
                     "md/story_diplomacy_intro.xml: reward_player"});
#include <cmath>
        b.push_back({"item", L("Reward: item"), L("Something for the player's inventory."), "actions",
#include <cmath>
                     {ref_field("ware", L("Item"), "item"), number_field("amount", L("Amount"), 1, 10000)}, "md/gm_prisonbreak.xml: add_inventory"});
#include <cmath>
        b.push_back({"relation", L("Reward: relation"), nullptr, "actions",
#include <cmath>
                     {ref_field("faction", L("Faction"), "faction"),
#include <cmath>
                      relation_field("value", L("Change"), -1)},
#include <cmath>
                     "md/diplomacy.xml: add_faction_relation"});
#include <cmath>
        b.push_back({"ships", L("Ships appear"), L("New ships that patrol a sector."), "actions",
#include <cmath>
                     {ref_field("ship", L("Ship"), "ship"), dragged(number_field("amount", L("Amount"), 1, 30)), ref_field("faction", L("Faction"), "faction"),
#include <cmath>
                      ref_field("sector", L("Sector"), "sector")},
#include <cmath>
                     "md/story_paranid.xml: create_ship ... safepos, create_order Patrol; md/story_diplomacy_intro.xml: get_safe_pos"});
#include <cmath>
        // steps of a mission of one's own
#include <cmath>
        b.push_back({"visit", L("Fly to a sector"), L("Done when the player is there."), "step", {task, ref_field("sector", L("Sector"), "sector")},
#include <cmath>
                     "md/gm_escort.xml: FlyTo_Ref (md.RML_FlyTo.FlyTo)"});
#include <cmath>
        b.push_back({"station", L("Fly to a station"), L("Done when the player is near it."), "step",
#include <cmath>
                     {task, station_of, space, dragged(number_field("distance", L("Distance"), 1, 50, "km"))}, "md/gm_escort.xml: FlyTo_Ref (md.RML_FlyTo.FlyTo)"});
#include <cmath>
        b.push_back({"deliver", L("Deliver wares"), L("The station buys them at the average price; the player's ships bring them."), "step",
#include <cmath>
                     {task, ref_field("ware", L("Ware"), "ware"), number_field("amount", L("Amount"), 1, 1e6), station_of, space},
#include <cmath>
                     "md/story_diplomacy_intro.xml: Pt1_Trade_Run_Start, Pt1_Deliver_Wares_Ref (md.RML_Deliver_Wares.DeliverWares)"});
#include <cmath>
        b.push_back({"destroy", L("Destroy ships"), L("The ships appear when the step begins."), "step",
#include <cmath>
                     {task, ref_field("ship", L("Ship"), "ship"), dragged(number_field("amount", L("Amount"), 1, 30)), ref_field("faction", L("Faction"), "faction"),
#include <cmath>
                      ref_field("sector", L("Sector"), "sector")},
#include <cmath>
                     "md/gm_destroy_objects.xml: DestroyComponentsRef (md.RML_Destroy_Components.DestroyComponents)"});
#include <cmath>
        b.push_back({"escort", L("Escort a ship"),
#include <cmath>
                     L("The ship waits for the player, then flies to a station of its faction. Take a medium or large one: the game's escort knows no docks for others. The attackers are ships of the enemy faction that are nearby."),
#include <cmath>
                     "step",
#include <cmath>
                     {task, ref_field("ship", L("Ship"), "ship"), ref_field("faction", L("Faction"), "faction", false, L("Who owns the ship and the station it flies to.")),
#include <cmath>
                      ref_field("sector", L("Start"), "sector"), ref_field("target", L("Destination"), "sector", false, L("The game picks one of the faction's stations there.")),
#include <cmath>
                      ref_field("enemy", L("Attacked by"), "faction"), dragged(number_field("amount", L("Attackers"), 1, 20))},
#include <cmath>
                     "md/gm_escort.xml: FlyTo_Ref, Escort_Ref (md.RML_Escort.Escort), CleanUp"});
#include <cmath>
        b.push_back({"talk", L("Talk to a station manager"), L("Done when the player has chosen your answer in the conversation."), "step",
#include <cmath>
                     {task, station_of, space, text_field("answer", L("Answer of the player")), text_field("line", L("Reply"), L("Shown as a message: there is no recording for it."))},
#include <cmath>
                     "md/gmc_improve_station_defences.xml: Report_Conman_Manager_Commhander, ..._Nextsection"});
#include <cmath>
        b.push_back({"pause", L("Let time pass"), L("The mission goes on by itself after this time."), "step", {task, time(86400)},
#include <cmath>
                     "md/scenario_advanced.xml: set_objective action=\"objective.wait\""});
#include <cmath>
        for (auto& block : b) add_help("mission." + std::string(block.id), "mission.*", block.fields);
#include <cmath>
        return b;
#include <cmath>
    }();
#include <cmath>
    return blocks;
#include <cmath>
}
#include <cmath>

#include <cmath>
const std::vector<Field>& new_mission_fields() {
#include <cmath>
    static const std::vector<Field> fields = [] {
#include <cmath>
        Field difficulty{.key = "difficulty", .label = L("Difficulty"), .type = FieldType::Choice};
#include <cmath>
        for (auto& l : kLevelNames) difficulty.choices.push_back({"level." + l, "level." + l});
#include <cmath>
        Field who{.key = "relation", .label = L("Offered to"), .type = FieldType::Choice};
#include <cmath>
        who.choices = {{"any", L("everybody")}, {"noenemy", L("everybody but enemies")}, {"friend", L("friends of the faction")}};
#include <cmath>
        std::vector<Field> all{
#include <cmath>
            text_field("name", L("Name")), text_field("description", L("Description")), difficulty,
#include <cmath>
            ref_field("faction", L("Offered by"), "faction", false, L("Who offers it, at one of its stations.")),
#include <cmath>
            ref_field("sector", L("Sector"), "sector", true, L("Empty: anywhere in the galaxy.")), who,
#include <cmath>
            number_field("minimum", L("Money the player needs"), 0, 1e12, "Cr"), number_field("money", L("Reward: money"), 0, 1e12, "Cr"),
#include <cmath>
            relation_field("reputation", L("Reward: relation"), 0)};
#include <cmath>
        add_help("mission.new", "mission.*", all);
#include <cmath>
        return all;
#include <cmath>
    }();
#include <cmath>
    return fields;
#include <cmath>
}
#include <cmath>

#include <cmath>
namespace md {
#include <cmath>

#include <cmath>
std::map<std::string, std::string> checked_values(const std::vector<Field>& fields, const std::map<std::string, std::string>& given, const BlockMaker& make) {
#include <cmath>
    std::map<std::string, std::string> out;
#include <cmath>
    for (auto& [key, v] : given) field_of(fields, key);
#include <cmath>
    for (auto& f : fields) {
#include <cmath>
        auto it = given.find(f.key);
#include <cmath>
        const std::string v = it == given.end() ? "" : std::string(trim(it->second));
#include <cmath>
        auto refuse = [&](const char* why) { throw Error(f.key + ": '" + v.substr(0, 80) + "' " + why); };
#include <cmath>
        if (v.empty()) {
#include <cmath>
            if (!f.optional) throw Error(f.key + ": is missing");
#include <cmath>
            continue;
#include <cmath>
        }
#include <cmath>
        switch (f.type) {
#include <cmath>
            case FieldType::Name: out[f.key] = make.text(v); break;
#include <cmath>
            case FieldType::Integer:
#include <cmath>
            case FieldType::Number: {
#include <cmath>
                double d = 0;
#include <cmath>
                auto r = std::from_chars(v.data(), v.data() + v.size(), d);
#include <cmath>
                if (r.ec != std::errc{} || r.ptr != v.data() + v.size() || !std::isfinite(d)) refuse("is not a number");
#include <cmath>
                if (f.type == FieldType::Integer && std::floor(d) != d) refuse("is not a whole number");
#include <cmath>
                if (d < f.min || d > f.max) refuse("is outside the allowed range");
#include <cmath>
                out[f.key] = v;
#include <cmath>
                break;
#include <cmath>
            }
#include <cmath>
            case FieldType::Ref: {
#include <cmath>
                auto literal = make.things->literal_of(f.ref, v);
#include <cmath>
                if (literal.empty()) refuse("is nothing the game has");
#include <cmath>
                out[f.key] = literal;
#include <cmath>
                break;
#include <cmath>
            }
#include <cmath>
            case FieldType::Choice:
#include <cmath>
                if (std::none_of(f.choices.begin(), f.choices.end(), [&](auto& c) { return c.value == v; })) refuse("is no choice");
#include <cmath>
                out[f.key] = v;
#include <cmath>
                break;
#include <cmath>
            default: refuse("cannot be set");
#include <cmath>
        }
#include <cmath>
    }
#include <cmath>
    return out;
#include <cmath>
}
#include <cmath>

#include <cmath>
const MissionBlock& block_of(std::string_view id) {
#include <cmath>
    for (auto& b : mission_blocks())
#include <cmath>
        if (b.id == id) return b;
#include <cmath>
    throw Error("there is no building block " + std::string(id));
#include <cmath>
}
#include <cmath>

#include <cmath>
pugi::xml_document make_block(const MissionBlock& block, const std::map<std::string, std::string>& given, const BlockMaker& make,
#include <cmath>
                              const pugi::xml_document& script) {
#include <cmath>
    auto values = checked_values(block.fields, given, make);
#include <cmath>
    values["n"] = free_number(script);
#include <cmath>
    values["missioncue"] = make.mission_cue;
#include <cmath>
    if (block.needs_mission && make.mission_cue.empty()) throw Error("this step knows no mission whose objective it could set");
#include <cmath>
    std::string xml = passage_of(block.id);
#include <cmath>
    auto replace = [&](std::string_view what, std::string_view with) {
#include <cmath>
        if (auto at = xml.find(what); at != std::string::npos) xml.replace(at, what.size(), with);
#include <cmath>
    };
#include <cmath>
    replace("%end%", kStepEnd);
#include <cmath>
    replace("%space%", values.contains("sector") ? kSpaceSector : kSpaceGalaxy);
#include <cmath>
    return parse_passage(fill(xml, values));
#include <cmath>
}
#include <cmath>

#include <cmath>
XmlDoc make_mission(const std::string& script, const std::map<std::string, std::string>& given, const BlockMaker& make) {
#include <cmath>
    auto values = checked_values(new_mission_fields(), given, make);
#include <cmath>
    values["script"] = script;
#include <cmath>
    values["type"] = "missiontype.other";
#include <cmath>
    std::string xml = kMission;
#include <cmath>
    auto replace = [&](std::string_view what, std::string_view with) {
#include <cmath>
        if (auto at = xml.find(what); at != std::string::npos) xml.replace(at, what.size(), with);
#include <cmath>
    };
#include <cmath>
    std::string requirements;
#include <cmath>
    if (values["relation"] == "noenemy") requirements += R"~(<check_value value="not $ClientFaction.hasrelation.enemy.{faction.player}"/>)~";
#include <cmath>
    if (values["relation"] == "friend") requirements += R"~(<check_value value="$ClientFaction.hasrelation.friend.{faction.player}"/>)~";
#include <cmath>
    if (values["minimum"] != "0") requirements += R"~(<check_value value="player.money ge %minimum%Cr"/>)~";
#include <cmath>
    replace("%requirements%", requirements);
#include <cmath>
    replace("%space%", values.contains("sector") ? kSpaceSector : kSpaceGalaxy);
#include <cmath>
    double reputation = 0;
#include <cmath>
    std::from_chars(values["reputation"].data(), values["reputation"].data() + values["reputation"].size(), reputation);
#include <cmath>
    replace("%relationreward%", reputation > 0 ? R"~(<add_faction_relation faction="faction.player" otherfaction="$ClientFaction" value="%reputation%" reason="relationchangereason.missioncompleted"/>)~" : "");
#include <cmath>
    return parse_xml(std::string_view(fill(xml, values)), "mission");
#include <cmath>
}
#include <cmath>

#include <cmath>
std::string step_kind(const pugi::xml_node& cue) {
#include <cmath>
    const std::string_view c = cue.attribute("comment").value();
#include <cmath>
    return c.starts_with("x4kit:step:") ? std::string(c.substr(11)) : std::string();
#include <cmath>
}
#include <cmath>

#include <cmath>
// The steps of a mission of one's own in the order they stand in: each signals the next, the last the end; the
#include <cmath>
// briefing names them all, and each knows its number in it
#include <cmath>
void relink_mission(pugi::xml_document& doc) {
#include <cmath>
    auto start = doc.document_element().child("cues").find_child_by_attribute("cue", "comment", "x4kit:mission");
#include <cmath>
    if (!start) return;
#include <cmath>
    auto accepted = start.select_node(".//cue[@name='Accepted']").node();
#include <cmath>
    std::vector<pugi::xml_node> steps;
#include <cmath>
    for (auto c : accepted.child("cues").children("cue"))
#include <cmath>
        if (!step_kind(c).empty()) steps.push_back(c);
#include <cmath>
    auto hand_over = [](pugi::xml_node part, const std::string& to) {
#include <cmath>
        for (auto& x : part.select_nodes(".//signal_cue[@comment='x4kit:next']")) x.node().attribute("cue").set_value(to.c_str());
#include <cmath>
    };
#include <cmath>
    auto name = [&](std::size_t i) { return i < steps.size() ? std::string(steps[i].attribute("name").value()) : std::string("Completed"); };
#include <cmath>
    for (auto part : accepted.children("actions")) hand_over(part, name(0));
#include <cmath>
    auto offer = start.select_node(".//create_offer").node();
#include <cmath>
    auto briefing = offer.child("briefing");
#include <cmath>
    if (!briefing) briefing = offer.append_child("briefing");
#include <cmath>
    while (briefing.first_child()) briefing.remove_child(briefing.first_child());
#include <cmath>
    std::set<std::string> kinds;
#include <cmath>
    for (std::size_t i = 0; i < steps.size(); ++i) {
#include <cmath>
        hand_over(steps[i], name(i + 1));
#include <cmath>
        const auto number = std::to_string(i + 1);
#include <cmath>
        kinds.insert(step_kind(steps[i]));
#include <cmath>
        for (auto& x : steps[i].select_nodes(".//param[@name='StartStep']")) x.node().attribute("value").set_value(number.c_str());
#include <cmath>
        for (auto& x : steps[i].select_nodes("actions/set_value[@name='$StartStep']")) x.node().attribute("exact").set_value(number.c_str());
#include <cmath>
        auto o = briefing.append_child("objective");
#include <cmath>
        o.append_attribute("step").set_value(number.c_str());
#include <cmath>
        o.append_attribute("action").set_value("objective.custom");
#include <cmath>
        o.append_attribute("customaction").set_value(steps[i].select_node("actions/set_value[@name='$Task']/@exact").attribute().value());
#include <cmath>
    }
#include <cmath>
    if (steps.empty()) {
#include <cmath>
        auto o = briefing.append_child("objective");
#include <cmath>
        o.append_attribute("step").set_value("1");
#include <cmath>
        o.append_attribute("action").set_value("objective.none");
#include <cmath>
    }
#include <cmath>
    // the kind of mission decides its picture in the menus
#include <cmath>
    const char* type = "missiontype.other";
#include <cmath>
    if (kinds.size() == 1) {
#include <cmath>
        const auto& k = *kinds.begin();
#include <cmath>
        type = k == "deliver" ? "missiontype.deliver" : k == "destroy" ? "missiontype.destroy" : k == "talk" ? "missiontype.talkto" : k == "escort" ? "missiontype.escort"
#include <cmath>
             : k == "visit" || k == "station" ? "missiontype.explore" : type;
#include <cmath>
    }
#include <cmath>
    if (auto a = offer.attribute("type")) a.set_value(type);
#include <cmath>
}
#include <cmath>

#include <cmath>
}  // namespace md
#include <cmath>

#include <cmath>
}  // namespace x4
#include <cmath>
