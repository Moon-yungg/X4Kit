# Missions

## Status

**Working offline** (2026-12-21); **nothing of it was tried in the running game.**

| What | How it was checked |
| --- | --- |
| Changing values: texts, spoken lines, rewards, times, difficulty, amounts, chances, the things conditions and steps name | unit tests; `mission --check` over all 157 scripts (27 375 values: saved unchanged they change nothing, changed alone a sample gives one op each); in the editor |
| Adding, removing, moving, duplicating steps | unit tests; `mission --check` (2412 such changes in the game's scripts, none leaves a script the schema refuses); in the editor |
| New missions from building blocks | **schema-checked only**: valid against the game's `md.xsd` and built from passages of its own scripts. Whether they run as meant is open until somebody plays one |
| What missions pay | unit tests, in the editor; the formula is read from the script |

The schema check itself: of the game's 316 scripts (DLCs and one Workshop mod with them) 314 pass without a problem; the
two others are that mod's lower-case script name and one attribute Egosoft's own schema does not know
(`mission --schema`).

## What the data allows

Missions are not a table but programs: Mission Director scripts (`md/*.xml`, DLC ones under `extensions/<dlc>/md/`),
trees of cues with conditions, delays and actions. Counted over the game with every DLC (2026-12-21):

| | |
| --- | --- |
| scripts | 316, of which 157 offer or start a mission (`create_offer`, `create_mission`); the rest is setup, faction logic and libraries (`rml_*`, `lib_*`) |
| cue names | unique within every script: the natural key |
| names | 310 of 532 offers and missions name a text outright, the rest goes through a variable (`$TextTable.$missionname`) |
| rewards | 22 of 84 `reward_player` name the money (`50000Cr`), most are computed (`$RewardCr`) |
| delays | 3113 of 3514 literal (`3s`, `500ms`) |

So a form can honestly offer the literals, wherever they stand, and has to show the rest as computed (1834 values).

## What is shown

`core/include/x4/mission.h`, `core/src/mission.cpp`. A script becomes a list of cues ("steps" in the editor) with what
starts each and the actions a player would notice, in the script's order:

| Step kind | From |
| --- | --- |
| `offer`, `mission`, `briefing`, `objective`, `end` | `create_offer` / `update_offer`, `create_mission` / `update_mission` and their `<briefing>`, `set_objective*`, `remove_mission` |
| `reward`, `relation`, `money` | `reward_player`, `add_inventory`, `add_faction_relation`, `transfer_money` |
| `wait` | a cue's `<delay>` |
| `message`, `choice`, `speech` | logbook, notification, help text; the player's answers in a conversation; spoken lines |
| `if`, `chance` | the condition of the actions under it, with its things and measures; `do_if chance` |
| `find`, `amount`, `create` | `find_sector` / `find_station` / `find_ship`, a counting loop that creates ships, `create_ship` / `create_station` / `create_object` |
| `value`, `text` | variables set to a text, a thing, money, time or number; any other action with a text |
| `call`, `order`, `settings`, `check` | parameters of libraries and orders, library defaults, `checkinterval` |

The last row, waits under a second, plain numbers and debug cues are "inner workings", hidden until asked for.
`<patch>` blocks (updates of saved games), comments and `debug_text` never show.

Values, by their form alone:

- **Text**: `{page,id}` or `readtext.{page}.{id}`, each one inside a longer expression by itself.
- **Number**: a literal with its unit (`ms s min h Cr ct m km deg f L LF`). The unit stays; whole numbers, money and
  milliseconds stay whole; times and money do not go below zero.
- **A thing**: `ware.x`, `faction.x` and `macro.x` of a ship, a module or a sector are entities, picked by name. Another
  thing is written the way the old one was; a macro only takes something that has one.
- **Text in quotes**, **yes/no**, **difficulty** (`level.*`, named by the game's texts `{1001,4001}` ff.).
- **A variable the script sets exactly once** to one of these is followed: the reward `$Reward_Ch7_Money` shows
  18,000,000 Cr and changing it changes the `set_value`. Set twice, it stays an expression.
- **Expression**: everything else, only at a mission's main attributes. Shown as written, editable as written; quotes and
  brackets must close, nothing else is checked.

**Names.** A script goes by its mission's name, else the game's own name for the story (`libraries/missiongroups.xml`,
through the group its missions name), else what it is about (`kScripts` in `core/src/mission_script.h`, translated in
the catalogs: "Schiff eskortieren"). The script's own name is in the tooltip.

**Generic missions** (`gm_*`) keep their texts as page + variant offset (`$TextOffsets.{30157} = table[{1000} = ...]`,
`readtext.{$Page}.{$TextOffset + 1}`). The variants are read from these two places and listed with their real texts.

**Spoken lines** name only a number (`<speak line="302540101">`); the page is the speaker's voice page (10001-10999). In
stories the number is long and stands on one or two of them; where on several, the script's comment (often the line
itself) tells which, else each is offered under its speaker's name. Lines that more than three voices have ("Good day")
are stock phrases: shown, not offered. Changing one changes the subtitle; the recording stays, and the form says so.

**Conditions** are said in words (`core/src/mission_words.cpp`): `$Ship.distanceto.{$Station} lt 5km` reads "Ship:
distance to Station is less than 5 km". What has no words there is printed as the script writes it. The things and measured
numbers in it are fields (address `~n`: the n-th literal); a bare 0 or 1 is the script's own state and is not.

## The page

A mission opens in one of three views (`frontend/src/missions/views.tsx`; the last one chosen is kept):

- **Overview**: "What the player reads" (the texts of one variant or mission, picked by name, and the objectives when the
  script has one mission and at most twelve of them), "What you can set" (`settingsOf`: every thing, number and choice
  once, under the step or condition it stands in; at most 40, the rest is a link to the course) and "Reward" (what the
  script pays outright, else a link to "What missions pay").
- **Course**: the steps in the script's order, those without anything to set folded into "N steps without settings"
  (`courseRuns`), and the chosen step's fields beside them.
- **Advanced**: every step with every value, the inner workings on request.

All three edit the same draft: undo, saving and "in the game" values work alike.

## How an edit becomes a patch

A value's address is `Cue:actions[1]/do_if[2]/reward_player[1]@money`: the cue by name, then a path that counts only
inside that cue; `#n` is the n-th text of the expression, `~n` its n-th literal, `text:30157,1001` a game text. The editor
sends the value it showed along (`was`); if another one stands there by now, the save is refused.

- A changed **text** goes to the mod's own page (as entity names do, ENTITIES.md) and the script points there. The
  editor changes all places of the script that show the same game text together, as one undo step: the offer, the
  accepted mission and later updates repeat it. One of the mod's texts used at two places splits when only one changes.
- A **variant's text** and a **spoken line** are changed in place on the game's page, in the edited language only: the
  script finds them by number, so there is nothing to point elsewhere.
- `make_diff` runs with `pair_in_place` for `md/` files (formats/xml_diff.md): scripts are lists of elements without
  keys, and without it one number inside the third of five `<do_if>` replaced the whole block.
- "In the game" values come from the same address in the game without the mod, as long as the cue has the same elements
  there; where steps were added or removed they are missing.
- A script that is the **mod's own file** is written whole, comments kept, formatted anew.

An unchanged save leaves no patch, going back to the last changed value removes it.

## Steps

`mission_blocks()` in `core/src/mission_blocks.cpp`: each building block is a passage of XML with its fields. A block goes
behind a step or to the end of a cue. In the game's scripts an action (or a whole condition with all in it) may be removed
when nothing else in this or another script reads what it sets and it starts, ends or answers nothing (cues, missions,
offers, conversations); a whole cue when besides nobody names it and nothing hangs below it. Only these may be
moved or doubled: messages, hints, logbook entries, rewards, waits, and what X4Kit put there (marked
`comment="x4kit:..."`). In the mod's own scripts anything may go whose variables nobody else reads.

After every change the whole script is checked against the game's schema (`x4/schema.h`: elements in their places,
attributes, forms of values, required parts), against doubled cue names and against signals to cues that are not there. A
problem the script did not have before refuses the change, and nothing is written.

| Block | After (Egosoft's scripts, in `md/`) |
| --- | --- |
| Wait | a cue's alternating `<actions>` and `<delay>`: `story_paranid.xml`; put between two actions it splits the list |
| Notification | `mc_management.xml`, `show_notification` |
| Hint on screen | `rml_deliver_fleet.xml`, `show_help custom=` |
| Logbook entry | `genericmissions.xml`, `GenericNewsLogbookEntry` |
| New objective | `scenario_advanced.xml`, `set_objective action="objective.custom"`; only where the script names one mission |
| Reward: money | `story_diplomacy_intro.xml`, `reward_player` |
| Reward: item | `gm_prisonbreak.xml`, `add_inventory` |
| Reward: relation | `diplomacy.xml`, `add_faction_relation` |
| Ships appear | `story_paranid.xml`, `create_ship` with `owner`, `pilot`, `loadout`, `safepos`, then the order `Patrol`; `story_diplomacy_intro.xml`, `get_safe_pos` |

Not offered, because the data gives no safe pattern for any place in a foreign script: spoken lines (a recording has to
exist), new conditions, new branches of a conversation, stations.

## Missions of one's own

"New mission" (+ beside the search) asks for name, description, difficulty, the faction that offers it at one of its
stations (anywhere or in one sector), who gets it, the reward, and the steps one after the other. It begins with a
template (`templates.ts`: delivery, bounty, escort, clear a sector, reconnaissance, messenger, short story) or empty; a template
only fills in steps, name and description. It writes
`md/<name>.xml` into the mod. One step or a chain of them: a story is a longer chain.

| Part | After |
| --- | --- |
| Start | `event_cue_signalled cue="md.Setup.Start"`, as the tutorials: signalled when a game starts or is loaded, so it also reaches saved games |
| Offer | `gm_largesupply.xml`: `find_station` that is not hostile, `create_cue_actor` as client, `create_offer` with its briefing; tried again every 30 s until there is a station |
| Accepted | `cm_deliverwares.xml` (Ventures): `event_object_signalled param="'accept'"`, `create_mission offercue=`, `remove_offer` |
| Given up, failed, done | `gm_largesupply.xml`: `event_mission_aborted`, the logbook entries of `genericmissions.xml`, `reward_player`, `remove_mission` |

| Step | After | Done when |
| --- | --- | --- |
| Fly to a sector / a station | `gm_escort.xml`, `FlyTo_Ref` (`md.RML_FlyTo.FlyTo`) | the game's block says so |
| Deliver wares | `story_diplomacy_intro.xml`, `Pt1_Trade_Run_Start` and `Pt1_Deliver_Wares_Ref` (`md.RML_Deliver_Wares.DeliverWares`) | the player's ships have sold them to the station |
| Destroy ships | `gm_destroy_objects.xml`, `DestroyComponentsRef` (`md.RML_Destroy_Components.DestroyComponents`) | all are destroyed, captured or abandoned |
| Escort a ship | `gm_escort.xml`: the ship waits (`Wait`) until the player is within 5 km (`FlyTo_Ref`), then `Escort_Ref` (`md.RML_Escort.Escort`); at the end `MoveDie` as in `CleanUp` | it has docked at the station, or is within 10 km where no dock fits; failed when the ship or the station is lost |
| Talk to a station manager | `gmc_improve_station_defences.xml`, `Report_Conman_Manager_Commhander` and `..._Nextsection` | the player has chosen the answer |
| Let time pass | `scenario_advanced.xml`, `objective.wait` | the time is over |

The game's own building blocks (`rml_*`) set objective and guidance and report the end, so a mission made here holds no
logic of its own beyond the chain. Each step signals the next; adding, moving or removing one sets the signals, the
briefing and the numbers anew (`relink_mission`). A step fails when the game's block reports a failure (the station is
gone), and with it the mission.

The escort's attackers are not created: the game's block takes over armed ships of the enemy faction found in the
destination's sector and next to it, so where there are none nobody attacks. It looks for docks of size M and L only.

What to look at first when one is tried in the game: whether the offer appears at the station's mission board, whether
`missioncue="Start"` lets the trade offer end with the mission, and whether the manager shows the new answer.

## Rewards

`md/lib_reward_balancing.xml` works out what a mission offer pays: a base sum (24,000 to 26,000), times the
difficulty's factor (1 to 1000), times 1 + 0.1 per mission level above the first (levels 1 to 10), times up to 2 or 3 for a
good relation, times 1.0 to 1.3 by chance. Each kind of mission then takes its share: all of it, except escorts (a half)
and patrols (a third); some add what the player has to buy.

"What missions pay" (first in the list; `mission rewards`) shows the factors with the sums that come out of them, the rules
and each kind's share in percent (`core/src/mission_rewards.cpp`). What a mission level adds is shown in percent too
(0.1 in the script: 10 %); the factors of the difficulties stay factors, they go up to 1000. The numbers are found by what they stand under
(`event.param.{2} == level.easy`), not by position. A share is written `$Reward_Money__Result_Multiplied * 75 / 100`: the
game cannot multiply money with 0.75 (a comment in `story_boron.xml` says so). Not there: the relation's part (one
expression with three places that must agree), station building and fleet deliveries (paid by the value of what is built),
and which difficulty the game picks for an offer.

## Limits

- A cue that already ran in a saved game keeps what it did; changes show in cues that start later (from how the scripts'
  own `<patch>` blocks treat saved games, not tried).
- A text with `$TARGET$` placeholders shows them as written; keep them. Editing a text that refers to other texts writes
  out the resolved wording.
- The game may set a variable from another script (`md.Other.Cue.$X`); following looks at one script only.
- A wait put into the middle of a list rewrites that list in the patch (it becomes two): another mod's change to the same
  list is lost.
- The answer to a station manager's talk is a message on the screen: there is no voice for new texts.

## Where

`x4kit-cli mission` (CLI.md), `host/missions.*` (`mission.*` requests, EDITOR.md), `frontend/src/missions/`. "My mod"
lists every changed value with its step and takes it back alone; a script whose steps changed is listed as a whole.
