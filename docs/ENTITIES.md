# Entities

## Status

**Working** (2026-12-21): checked with unit tests (`tests/test_entity.cpp`), through the CLI and in the editor
(background driver: rename a ware, change its price, save, read "My mod"). Not tried in the running game.

An entity is what a modder thinks in: a ware, a ship, a faction. The editor and `x4kit-cli entity` show it as a form;
X4Kit finds the files behind it and writes the patches.

## Kinds

| Kind | Rows from | Form |
| --- | --- | --- |
| `ware`, `item` | `libraries/wares.xml` | name, group, storage, volume, tags; price; recipes; sellers |
| `waregroup` | `libraries/waregroups.xml` | name, tier, priority, tags |
| `ship`, `weapon`, `shield`, `engine` | `libraries/wares.xml` plus the linked macro file | name, price, recipes, sellers and the macro's properties |
| `basket` | `libraries/baskets.xml` | the wares of a list that jobs and regions refer to |
| `module` | wares tagged `module` plus the linked macro file | name, licence, price, construction cost, blueprint sellers; hull, storage, workers, housing ... |
| `moduleplan` | `libraries/modules.xml` | how factions plan their own stations with a module: who, who else (the DLCs' factions and races), how many, together with what |
| `startstation` | `libraries/god.xml` | owner, place, position, design and number of the stations a new game starts with |
| `job` | `libraries/jobs.xml`, jobs with a `<ship>` | number of ships, which ship, where, task and its settings, escorts |
| `sector`, `cluster` | `libraries/mapdefaults.xml` | names, sunlight, economy, security, rules; planets and their moons ([MAP.md](MAP.md)) |
| `region` | `libraries/region_definitions.xml`, those with resources; until 8.00 | wares and yields, density, size by shape |
| `asteroidfield` | `libraries/region_definitions.xml`, those with asteroids or nebulae; since 9.00 | density, size by shape |
| `resourceyield`, `gatherspeed`, `resourcesize` | `libraries/regionyields.xml`, since 9.00 (`regionyield` until 8.00) | what a yield, a mining speed and a size of a sector's resource areas mean |
| `clusterposition` | `maps/xu_ep2_universe/galaxy.xml` | where a cluster lies; edited by dragging it on the map |
| `faction`, `race` | `libraries/factions.xml`, `libraries/races.xml` | names, relations, licences |
| `traffic` | `libraries/jobs.xml`, jobs with `<masstraffic>` | civilian ships around stations: ship group, number, where |
| `research` | `libraries/wares.xml`, `transport="research"` | name, time, place in the menu, what must be researched first, what it costs. What it unlocks stands elsewhere: a module names it ("Research for the blueprint"), scripts react to `event_player_research_unlocked` |
| `gamestart` | `libraries/gamestarts.xml`, those with a `<player>` | menu text, picture and facts; character, name, money; place; ship with equipment and crew; inventory, blueprints, research, known sectors, relations; what the universe holds |
| `loadout` | `libraries/loadouts.xml` | a named equipment of one ship, which starts and missions refer to |
| `colour`, `uiplace` | `libraries/colors.xml` | the interface's palette (red, green, blue, opacity, glow) and which colour each place shows ([formats/ui.md](formats/ui.md)) |

`x4kit-cli entity --kinds` prints every field.

**What a mod's things are told by.** The game keeps to names (`bridge_...`, `software_...`, `mod_ship_...`) and folders (`/macros/`, `/units/`); nothing in the
game asks a mod to. So a kind goes by the row itself where that says it (tags, group, transport), and `EntityKind::accept` by a name only for the rest: then a mod's
row counts as well by the macro's class (`classes`), by who names it (`named`) or by the row (`of_mod`), and the open project's own always
(`EntityStore::counts`). Files with macros are found through the index, too (`IndexTable::leads_to`). `x4kit-strangers` checks all that on the
game's own things under names that say nothing (docs/RELEASING.md); a new kind that goes by a name fails there until it says what else tells it.

## How an edit becomes a patch

1. `EntityStore::read` takes the values from the merged game, with the project and without it (`values`, `game_values`).
2. `EntityStore::edit` applies the changes to copies of the merged documents. It refuses unknown and readonly fields
   and values that are no number or outside the field's range.
3. `write_project_files` runs `make_diff` against the game **without** the project, for all files before the first is
   written. A file that no longer differs from the game loses its patch.

What the mod's author wrote into a patch by hand stays: operations that still fit, with their comments and `if`
conditions; only what the change touches is written anew. All files of a save are written together (`x4/files.h`,
`FileSet`): each beside its place first, then swapped in, and put back when one fails.

A name is a `{page,id}` reference. Changing it leaves the game's text alone (other entities may use it) and writes a
text on the project's own page, in the edited language and in English. The page number is 900000 plus a hash of the
project id modulo 90000, so two mods can meet on one page in rare cases. A text of the project's own that nothing names any more (the game's
name is back, the entity is gone) is taken out with the same save.

**The project's own view.** Entities, missions and scripts are edited on `GameFs::merge_for_edit`: every other mod's patches first, the project's last, and nobody else's on a
file of its own. In the game's order (`merge_xml`, what "Game files" lists as steps, and `check`) a mod that loads later would show its values here, and the next save would write
them into the project. Where a patch changes what a later mod brings, `write_project_files` lets the project load after that one (`content.xml`), unless it waits for the project itself.

**Two forms, one list.** Variants of a ship share their model, so its places are the same list in two forms. A form sends the list with what it was made from (`EntityChange::base`);
only the rows and cells that differ are written, and what another form saved meanwhile stays.

Places of the map and coloured places of the interface have no copy (`EntityKind::no_copy`).

Duplicating a ship, a module or a piece of equipment gives the copy a macro file of its own
(`<mod>/<the original's folder>/<new id>_macro.xml`, named in `index/macros.xml`), so its values are its own. The model
(component) stays shared, unless the project itself changed or made it (places, landing pads, or a gun's projectile; a copy of a copy): then the copy gets both as they
are now in files of its own at once, likewise a hangar X4Kit made for the original, or resetting the original would take the copy's places away, too. Its picture in the menus is the original's, by an entry in `icons.xml`. Removing the copy takes both out again; so do its name and its picture. The
mod's own files are written whole, not as patches.

A ware's name stands in its macro as well: all 1181 wares of the game with a macro name both alike (the description
too, 3 ships excepted). A new name or description is therefore written to both where they were alike.

A row of a list is matched by its first column. Rows the game writes without it (`production ref=` in `modules.xml`)
are kept; a new one needs it. A list whose first column is itself a list (`FieldType::Tags`, as "Also used by":
`category/extension` with `@faction` and `@race`) has no such key: there old and new rows are aligned in order, untouched
ones by their whole content, the ones between them by shared words, then by place (`align_rows` in `entity.cpp`), so an
edited row keeps the attributes the form does not show. A row without any value left is deleted. As `faction` is a key
attribute to `make_diff`, the patch of changed factions takes the one `<extension>` out and puts it back changed (two
operations); changed races are one operation on the attribute. Changing a job's faction does not change whose ships it uses or who owns them: these are
fields of their own, as in the file.

A place (jobs, stations at the start) is picked by the sector's name and written as that sector; the game's own entries
often name a zone, which shows as the sector it lies in.

Not covered: What each field does in the running game is read from its name and use in the data, not tested.

## Movements: what a ship's parts do

Landing gear, canopy and hatches stand in the `.ani` beside the ship's geometry: a field with `part = 4` is read from a document made of it
(`x4/ship_motion.h`), and saving writes the `.ani` and the frames in the component. SHIPS.md, "Movements of the game's ships".

## Projectiles: what a gun fires

Damage, rate, range and heat per shot stand in a third file, the macro that the gun's `properties/bullet/@class` names: a
field with `part = 3` (weapons, section `shot`). For a launcher that is a missile: `<missile>` and `<explosiondamage>` in
place of `<bullet>` and `<damage>`. The section holds both sorts; the page shows what the file has, and for a bullet always
the extra damage to shields and hull. Writing a value of the other sort is refused.

- In 9.00, 38 of the 161 projectiles belong to more than one gun (up to 8). `EntityStore::same_shot` names the others, the page
  lists them, and "My mod" lists such a change for each of them.
- A copy (Duplicate) gets a bullet of its own with the first such change, `bullet_<its macro>.xml`, with an entry in
  `index/macros.xml`. Removing the copy takes it out. A missile stays shared: it is a ware that the launcher is loaded with.

The effects at the barrel and of a hit (`effects/launch`, `effects/impact`) are names from `libraries/effects.xml`; what they look like is not shown.
`@influencelist` names what the target cannot do for a while (`influence`), `restitution` how much speed a ricochet keeps.

Not covered: the effects themselves.

## Hangars: how many ships fit inside

Fields with `part = 5` (ships, "Hangar: S ships" and "Hangar: M ships") read `dock/@capacity` of the macro that one of the ship's
connections names: class `dockingbay`, `<dock storage="1">`, the size (`Field::hangar`) in `docksize/@tags`. Shown only where the ship has
one. How the game uses it: formats/docking.md.

- The game's hangars are shared (`shipstorage_gen_s_six_macro` by 31 ships). The first change gives the ship its own,
  `shipstorage_<ship>_s_macro.xml` beside the ship's macros, with an entry in `index/macros.xml`; the game's number again takes it out, and
  so does removing a copied ship. A hangar the mod brought itself is changed in place unless another ship of the mod uses it.
- 0 is allowed: the game does not count then, so there is no limit (read in its code, not tried). Empty is refused; it would mean the same.
- A ship without one gets it with a number: the macro as above (`assets/props/surfaceelements/macros/`), a place
  `con_x4kithangar_<ship>_s` in the component, the connection in the ship's macro. Empty takes such a one out again.
- The cargo hold goes the same way (`Field::hangar` = `cargo_hold`): the ship's macro of class `storage`, `cargo/@max` and `cargo/@tags`. In 9.00 with all
  DLCs no ship has more than one and 15 of 230 are shared, by the builders of several races for one (**data**); an imported ship shares its template's. One that no other ship has is changed where it is; a shared one becomes
  `shipstorage_<ship>_hold_macro.xml`, and the game's comes back once both fields are the game's again. The reason: a savegame writes the hold as a component
  with the name of its macro (**data**), so a hold of its own can only reach ships built afterwards. A ship without one (drones, some Xenon and Kha'ak) shows no
  field and gets none.
- What the game makes of `<cargo>` (**code**, X4.exe 9.00, class `StorageModule`, 0x806xxx): `max` is read as a whole number, without it 10. "7000.5" does not
  read and gives 10, too, so the forms of ships and of station modules take whole numbers only. `tags` are words between spaces, any number of them. There is one
  room for all kinds: what is free is `max` less amount times volume of every ware in it (0x3f9axx, 0x354f90). `transport` of a ware must be among the tags. A
  container with several holds must not mix one of several kinds with others ("Invalid storage type combination", 0x446bc0); with one hold that cannot happen.

## Landing pads

The ships' field `pads` (`part = 6`): each connection of the ship's macro that hangs a macro of class `dockarea`, with its place in the
component. `EntityStore::pads_of` makes one document of both files, `edit_pads` writes them back. Launch tubes are not listed.

- The game's pads can be moved and turned, for all variants of the hull. Own ones are named `con_x4kitpad_<ship>_01` (another start than
  the equipment places, whose field drops every `con_x4kit_` it does not know); they hang in the one ship's macro only. A place no macro
  of the project uses any more leaves the component.
- What can lie there: the dock areas some ship has and the mod's own (MODELS.md, "Landing pads"; `x4::load_pads`, host `model.pads`, `x4kit-cli model --pads`), never a station's.
- With the first pad of a size the page also gives the ship a hangar of that size; with the last one it goes again.
- The game's pads can be taken out as well, of this ship alone: what hangs there leaves its macro, the place stays in the hull its variants
  share, and brought back the pad stands where that is by then. The hangar stays; the page says so when no pad of its size is left.
- S ships: while one of the project has an own pad, `EntityStore::settle_docking` keeps `class.ship_s` in the destinations of the orders
  `DockAt` and `DockAndWait` (formats/docking.md). "My mod" does not list those two patches by themselves.
- **Ways in and out** (`padRows.ts`, `Pads.tsx`): `line` (approach point, "todock"), `leave` (departure point, "launchpos") and `path` (the
  `dockpath` waypoints in flying order), all in metres, points seen from their landing place, paths from the pad; empty means as the pad has it.
  Each cell holds an entry per bay (in the order of `LandingPad::bays`) or per path (`LandingPad::groups`: the paths there are, then the groups of bays
  without one) with ";" between them, empty ones at the end left out. Bays without both points stay as they are. `EntityStore::point_pad` gives the ship copies of the pad's and the bay's files, `<name>_x4kit_<ship>`; with `whole` the
  bay's copy is `<name>_x4kit_<pad>` and the pad's own macro is patched, so every ship with it follows. Back at the pad's own points the copies go.
  Bays with the same macro and the same points share a copy, further ones end in `_place2`, `_place3`; a changed path takes the place and the group of the old one.
- The page of a pad (`ships/LandingPads.tsx`) changes the same for all ships that have it, without a ship: `EntityStore::pad_points` / `edit_pad`, host `pad.points` /
  `pad.save`, `x4kit-cli pad`. "My mod" lists it as a change of the kind `padpoints`. "For all places" moves a point of every bay as far, each the way it stands.
  (Copies are always made from the original, so one ship's own points do not mix with those for all.)
  `load_pads` lists a copy as its original. A path inserts between neighbours and renumbers; links follow the order in the list.
- Pads without a shape (`LandingPad::seen`: nothing larger than a metre is drawn; other mods put them into openings of the hull) are drawn as a frame
  (`flightLines.ts`) and are left out of the warning below.
- The page warns where the ship reaches more than 0.75 m into the space over a pad (`clearance.ts`: every triangle against a box per bay).
  On S and XS ships a new pad stands on top of the hull, as a bay's shaft is 30 m deep; two that would overlap become one in the middle.

## Angles: which way equipment faces, how far a gun turns

Both stand in the **component** file, not in the macro: a field with `part = 2`. Every macro with that component shares
them (a ship's variants `_a`, `_b`; weapons with the same model).

- **Ships, section `mounts`**: the connections tagged turret, weapon, engine or shield, each with its position (`x`, `y`, `z` in metres) and `turn` = "turn pitch
  roll" in degrees (right, up positive; roll 180 hangs upside down). The path step `angles()` reads and writes the
  `<quaternion>` of the `<offset>`. `Field::fixed_rows` makes them a choice of a longer list: none comes or goes, and only
  columns that are not readonly are written. Back at the game's angles, the game's own spelling comes back, so no patch
  is left.
- **Weapons, section `range`**: `<limits>` of the `rotation_y` (sideways) and `rotation_x` (up and down) restrictions. No
  limits: all around. One end alone is met by its mirror; `from` above `to` is refused.
- A copy (Duplicate) gets a component of its own with the first such change, `<new id>.xml` beside its macros, with an
  entry in `index/components.xml`; its meshes stay the original's. Removing the copy takes it out.
- An imported ship's points belong to its import and are turned there; an imported weapon keeps its range when its model
  is read again.

The 3D view turns to the side the chosen place is on and shows the range of the gun that hangs there (empty: the first on
sale that fits) as one shell: blue where a shot gets away, red where the ship is in the way further out, ending at the ship
where that is nearer. As the game does (docs/formats/flight.md, "What is in the way"), it looks along the barrel from every
muzzle as the gun is turned that way, once a degree (`frontend/src/fireRays.ts`, in a worker), and the first muzzle that is
blocked blocks the gun. The map beside it
(`FireMap.tsx`) has the same directions flat: straight up in the middle, the lowest tilt at the rim, the way the place faces at
the top; the percentage is the free share of the solid angle.

**Places taken out.** The game's own places go for all variants of the hull and come back in the game's order, so nothing is left in the patch. A list
says it by leaving out a row its `EntityChange::base` has; without a base (command line, `mcp`), a row's cell `"gone": "1"` says it, and a row that is
merely missing changes nothing. 115 of the 3,590 places hold more than themselves (a turret's hatch, hull that others hang on): these stay as
`con_x4kitgone_<name>` without tags and group. The same goes for a copy's places, where only the page's own list knows what they were.
**Code** (9.00): where a loadout names a place the ship has not, `a2a980` writes a line into the log and those that ask skip the entry; the game's
own loadouts and starts do it 37 times. A ship without engines is another matter ("has no engines!"): `edit` refuses to take the last. **Not tried in the game.**

**New places.** `Field::own_rows` ("con_x4kit_") names the rows of `mounts` that are X4Kit's own: they are added at the end of
`<connections>`, every column of them can be changed, and one that a change leaves out goes. The game's own places neither
get other tags; `Field::can_go` lets them be taken out (below). The page (`frontend/src/entities/mountRows.ts`) takes a click on the hull, stands the place on
the surface, and decides what the file needs:

- `tags` say what fits. They come from the nearest place of the same kind and size, without what is about that place alone
  (`symmetry...`, `platformcollision`, `mandatory`); without one, the words most ships write (`advanced` weapons and medium
  turrets on S and M, `standard` ones on L and XL). Where nothing on sale takes those (a mod with equipment of its own), the
  words of everything on sale in that size together. "What fits here" sets them by hand, told by the names of what fits
  (`offersFor`, host `model.equipment`).
- **Launchers.** The ship menu fits all weapon places with the tag `missile` as one: one entry "6x", and a choice goes to each of them, guns too
  (`mergecompatibilities = { missile = true }` of type `weapon` in `Helper.upgradetypes`, `helper.lua`; `menu.slots[...].mergedslotindices`,
  `menu_ship_configuration.lua`, 9.00). The game's ships have 1 or 2 such places beside their guns', and nearly none takes both. So a new weapon place
  takes guns only, also beside a launcher's; "What fits here" opens it to launchers and says what that means (`fittedAsOne`).
- **Main guns** (weapons of size L) nearly all ask for a word of their one ship (`arg_destroyer_01`), so a new place gets the words
  of the 7 on sale and takes any of them; beside a main gun of the ship's own it takes that one's. **Code** (9.00): the ship menu asks
  `IsUpgradeMacroCompatible` (`2225d0`), and that compares nothing but tags (`11fb30`: each of the gun's is among the place's), neither
  size nor type nor maker of the ship. The menu's Lua (`checkCompatibility`) keeps Xenon and Kha'ak equipment to ships of their
  own. Not offered: guns tagged `mandatory`. XL is there whenever one is on sale; the game's only one is 1.2 km long, a part of the
  Erlking, but mods bring others. **Tried in the game** (9.00): the
  Behemoth's gun on an S freighter whose place got the gun's words, mounted by a script (`apply_loadout`). Not tried: buying one at a
  wharf, XL.
- **Sizes made for larger ships** (`oversized`) are marked "may be too large", in the choice of sizes and at the place: by the classes
  alone, and not where the ship has a place of that kind and size, or a larger one, by itself. Nothing is hidden or refused.
- Places of the ship itself are all connections with one of the four kinds. `component` marks an equipment's own side; the Star
  Wars mod writes it on its ships' places too, so it does not rule a place out. New places are made without it.
- `group`: all turrets, engines and medium shields of the game's L and XL ships are in one (1,100 turrets, no exception), S and M
  ships' nearly never (9 of 121), weapons and main shields hardly ever. A group's places of one kind always have the same tags. A new place joins the nearest group it
  matches, else it gets `group_x4kit_NN`.
- **A turret and its shield** are one group with both: 526 groups of the game's ships hold turrets and medium shields, 68 engines and
  medium shields, none turrets and engines (data, 9.00). The game asks for a turret's shield group by the turret
  (`C.GetShieldGroup(object, component)`, `menu_ship_configuration.lua`, `checkMod`). So a medium shield may join turrets or engines that
  have none ("Same group as"), a turret shields that stand alone, and a new shield set down beside a turret of one's own becomes its
  shield. **Not tried in the game.**
- The position stands off the clicked surface by as much as such equipment reaches below its own fixing point (`liftOf`,
  medians over the game's models): 2.7 m for the folding medium turrets of S and M ships, which the game puts into hollows,
  7.5, 1.3 and 0.3 m for large, medium and small weapons, 0.4 m for large turrets, nothing for shields and the medium turrets of L and XL.

The 3D view shows them before they are saved: the page sends its own places along (`places` of `model.mesh` and
`model.slots`, `ModelOptions::places`), which stand in for those of the file. A new one gets the equipment "Fill empty
slots" would choose, a ring marks it through the hull, and grips (`grips.ts`, two of three's `TransformControls`: arrows inside, rings around) move and turn it. What hangs
there follows at once; the form hears of it when the grip is let go, one undo step each. The game's places can be moved just the
same; one's hollow in the hull stays where it is. More places can be chosen along with one (Ctrl, or all of its kind and size): `placedTogether` turns each by the
same angle about its own middle, mirrored across the ship's middle with "Mirror", as one undo step; while a grip is
dragged the view shows all of them (`onDrag`).

Not covered: whether the game's ship menu takes such a place everywhere, what happens to ships in a saved game, and
whether NPC ships fill it (loadouts name groups and counts). That needs a run in the game.

**Who fires the turrets** (**code** and scripts, 9.00). A turret folds out on its own, but its targets come from an AI script
(`set_turret_targets`), and that runs on the ship's defence officer: `fight.attack.object.capital` on L and XL,
`fight.attack.object.medium` on every smaller ship (`7cf0d0`). A ship has a post when one of its connections has the post's
`control` word of `libraries/posts.xml` as a tag (`464780`), its own or one of its class in `libraries/defaults.xml`. There
`ship_m`, `ship_l` and `ship_xl` have `defence`, `ship_s` and `ship_xs` have not, and no S ship of the game has a turret: one added
there can be fitted, folds in and out and never fires. The pilot shows that a ship's own connection is enough: S ships have
that post only through theirs. So a save of `mounts` writes `<connection name="con_x4kit_defence" tags="defence" value="-1"/>`
into the component of a ship that has turrets and lacks the post (`EntityStore::lacks_officer`), and takes it out with the last
turret; `report gaps` names ships made elsewhere. **Not tried in the game**: that the turrets then fire, and whether ships
already in a saved game get the officer.

**What the game does with it.** No turret of the game or its DLCs is limited sideways, so the ship in the way is not in the
data. For fights the player does not see, `libraries/parameters.xml` lets only a share of turrets fire:
`moduleturretchance` 0.7, by `parameters.xsd` "simulating the complex geometry of stations blocking line of sight", and
`turretfirechance` for the target's position. In fights the player does see, a turret looks before it fires (`X4.exe` 9.00,
**code**; docs/formats/flight.md, "What is in the way"). Not tried: that the game takes changed angles and limits as they are
written.

## Game starts

123 of the 124 starts are listed (one only advertises an extension that is missing): 16 to play, the Timelines hub
and its 39 scenarios, 40 tutorials (11 of them unfinished), the station designer, the 2 templates of the custom editor and
24 tests.

- **Lower case.** The game looks for the sector, zone and macros of a start exactly as they are written, among names it keeps in lower case
  (**in game** and **code**, 9.00, the macro lookup before "Cannot find XML file component macro": "Player sector 'Cluster_..._macro' not found in gamestart", then back to the menu). The base game and
  the DLCs have no capital there; `jobs.xml`, `god.xml` and scripts may. Saving a start writes them all in lower case (`EntityKind::lower_macros`).
- **Place.** `location/@zone` wins over `@sector` (gamestarts.xsd). The form shows the sector either way and writes a
  sector. The position keeps its numbers; "To the middle" sets them to 0. Starts on a map of their own keep their place.
- **At a station.** "Begin docked at a station" picks one of the stations of `god.xml` that every new game has and writes
  what the game's own starts write for a docked ship (`tutorial_shipupgrade`, `scenario_tharkas_cascade`): `stationgodentry`,
  `docked="true"`, `<player disembarked="false"/>` and the station's sector. The player sits in the ship; a start on foot
  in a room keeps its room only at the game's own station. "Begin in space instead" takes all of it away. A ship too large
  for the station's docks appears in space beside it, and the start still works (**code**).
- **Ship.** A start has at most one ship. Choosing another one brings the game's own loadout for it (`loadouts.xml`) or,
  without one, basic equipment of the ship's maker; software and supplies stay. Slots and what fits come from
  `model.slots`; the 3D view shows the equipment as edited. 41 starts only name a loadout: it is shown, and "Change for
  this start" copies it into the start.
- **Equipment rows.** Slots by path (`../con_engine_01`); turrets with a slot group and medium shields with one by group
  (`<groups>`), as in all 237 loadouts. Rows for slots the ship does not have are listed and can be removed.
- **Relations** are shown in the menu's points, -30 to 30, by the table the game keeps in `custom_budgeted`
  (`<budget><relations><parameters>`): 0.01 is 10, 0.1 is 20, 1 is 30.
- **Further ships and stations** (`player/property`): each ship with number, place, equipment, crew and pilot, stations by a plan of
  `constructionplans.xml`. No start of the game has any, but the maker of a new game reads them for every start, and
  the game's own editor for starts writes the same (**code**, X4.exe 9.00 `ab9930`, `abbab0`). An unknown sector becomes the
  player's, an unknown station a random one, no free dock means in space. An unknown sector or ship of the player ends the start.
- **Modifications, pilot, budgets**: paint and equipment modifications, clothing, the pilot's people and skills; for the two
  templates of the game's custom editor what fills their budgets and what may be set. Weapon, shield and hull modifications,
  clothing and the pilot of a playable start are used by no or one start of the game.
  Clothing and paint theme stand with the player: a start without a ship has them, too. The budget for money counts in
  credits (`customgame.lua`), the others in points.
- **A new one** without a template (`EntityStore::create`, `EntityKind::blank`) is the game's `custom_creative` less what makes it the template of the game's
  editor (`tags`, `budget`, `custom`), its description and its known sector. No script names it. Starts need none: the scripts of the game
  only add to single ones. Not tried in the running game.
- **A duplicate** is the whole element under a new id, plus:
  - its stations: `god.xml` builds some for one start only (`<quota gamestart="...">`: the trader's factory, the
    scientist's headquarters), and the copy gets a quota of its own (`EntityKind::companions`);
  - its scripts (`core/src/entities/start_scripts.cpp`): a cue with `module="<id>"` runs for one start only, so the
    attribute becomes a condition that names both, and every `player.module == '<id>'` (or `!=`) in the mission scripts
    takes the copy as well. `x4ep1_gamestart_fight` needs 2 operations in one file, `boron2` 44 in 6. All 115 starts whose
    id a script names this way were joined and left again offline. The scripts expect the original's ship, people and place: after changing
    those they may fail. The dialog can leave the scripts out, and the unlock condition of a locked start.
  Removing the copy takes all of it back, in any order.
- **Loading screen, known history, known wares:** `<loadingscreen>` (`text` before `info`, as in all of the game's), `<timeline>` (events of
  `libraries/timeline.xml`, a kind of its own: `history`) and the `warebasket` entries of `<encyclopedia>`; its other entries stay as they are.

- **Film in the menu:** `cutscene/@ref` names a scene. An own film (below, "Films of the mod's own") is made where it is chosen.

Not covered: intro, other entries of the encyclopedia, budget parameters and stories of the custom editor,
scenario scores, hidden regions. All of it survives an edit. The facts in the menu are text: they do not follow the ship,
money or place. Not tried in the running game.

## Terraforming, diplomacy, rules of the game

`core/src/entities/world_rules.cpp`. Meanings are those of the schemas and the use in the data (**data**); nothing here is tried in the running game.

- **Terraforming projects** (`libraries/terraforming.xml`, 107). Which world offers one is not in that file: `md/terraforming.xml` and the DLCs' scripts
  add it (`<add_terraforming_project id="'x'">`, `<add_terraforming_event>`, lists they draw from). A copy joins right behind its original in all of
  them (`EntityKind::join_scripts`) and leaves again when it is removed. A project named only as somebody's predecessor is not added there.
  `version`: by the schema a savegame that knows the project takes a change only when it is raised; the form says so, X4Kit does not raise it by itself.
- **Values of worlds** (15): name, usual value, text and colour of each step. Steps are neither added nor taken out: conditions count them.
- **Worlds to terraform** (9, `terraformingworld`): the cues of `md/terraforming.xml` that call `initialise_terraforming`: the values set there, the
  projects handed out one by one and the parameters of the packet `SetupGeneralProjects` (power plant, limit of the greenhouse effect, plants
  and animals). Written as a patch of the script. New rows take `cluster` over from the ones beside them (`Field::along`); a field whose packet
  the world does not call is left out (`Field::within`). The cue runs once, when terraforming is unlocked: a running game does not notice a later
  change (**data**). Emperor's Pride is set up inside a mission and is not listed. Neither are other packets a world calls (Ocean of Fantasy).
- **A world of one's own** (`x4/terraform_world.h`, dialog "New world", CLI `world new`): a cue beside `Signal_Terraforming_Cues` with values, packet and projects copied
  from another world, offered by the scientist, done with the chosen project and population. It waits for the state `complete` of that cue, so it should
  join a game that has terraforming already (**data**, not tried). 81 planets can be chosen; two change their looks (they have a terraformed model).
- **Diplomacy** (`libraries/diplomacy.xml`): actions (22), events (16), their answers (42, a kind of their own under the event's name), gifts (11), and one
  page for the rest. A copy of an action does what its original does, by costs, time, chance, reward and texts of its own: every `event.param.action.id == '<id>'` and
  `$Operation.action.id == '<id>'` of the scripts takes it as well (`join_action_scripts`), and lets go of it when it is removed. The game unhides its actions
  by a list of ids that runs once, so the copy is never hidden. Three actions (`enable_*`, `disable_*`) are shown and hidden by the story and are not copied (**data**).
  Events and answers can be new (below).
- **Rules of the game** (`libraries/parameters.xml`): 57 of about 2,600 values, picked by hand. The others are cameras, looks, controls, docking distances.
- `EntityKind::only` makes a file one page: its root is the row, the id is made up. `holds_others`: rows of other kinds stand within its own, and a
  change to them is not counted as one of its own (an event and its answers, the diplomacy page and all others).

**New events and answers** (`x4/diplomacy_event.h`, CLI `event`). The script `GenerateDiplomaticEvent` (`md/diplomacy.xml`) draws an
event's id from five lists, `<do_any>` with one `<set_value name="$EventAlly" exact="'id'"/>` each per relation (ally, friend, neutral,
enemy, hostile); all that follows it reads from the event's data. So a new event is a copy of another in the library plus a line beside
that one's. The menu (`ui/addons/ego_detailmonitor/menu_diplomacy.lua`) has three columns, `menuposition` -1, 0 and 1: three answers at most, and a new one takes
the free place (`_cooperation`, `_statusquo`, `_escalation`). Removing an event takes its line along, the game's own too; the last of
a list stays, and so does an event's last answer. Read in script and data, not tried in the game.

Not covered: new worlds to terraform, `text` conditions and side effects that change a value, ranks of ships in diplomacy
(`ship/bonuses/curves`), the experience table of agents.

## Behaviour, finds, texts, looks, controls

`core/src/entities/details.cpp`, `looks.cpp`: data of the libraries that need no code of their own. Meanings are the schemas' and the code's (`scripts/re/exe/README.md`); where
neither says one, the help text only names the value.

- **Flight behaviours** (`behaviours.xml`), **crew experience** (`experiences.xml`), assignments, ship purposes, duties of people, equipment families.
- **Finds in space** (`objectspawnrules.xml`, `objectspawnpoints.xml`), what a scan shows (`infounlocklist.xml`), advertising signs, furnishing (`props.xml`, `propgroups.xml`), points on models, limits of missions.
  A `space` of `objectspawnpoints.xml` names any macro; what is done with it differs (**code**, 9.00): for each station one place is drawn at random from those of all its modules and its own macro, if the
  chance of the first fitting station rule says so (`907ea0`); for each sector every place is filled, without a chance (`907880`, which goes over the sectors, class `0x58`). All 94 of the
  game's (**data**) are station modules. They are edited on the page of the module or sector (`frontend/src/entities/Places.tsx`): drafts of their own that the page saves and undoes along with its own (`pageHolds`, drafts.ts).
- `EntityKind::shows_macro` names a macro that is only shown in 3D (a sign, a place of finds); `macro_ref` one that belongs to the entity: that is copied with it, and its changes count as the entity's.
- **Statistics, news, notifications, story chapters, gestures, clothing colours, the start menu and its backgrounds.**
- **Effects and sound** (an area of its own): effects and their parts, particles, trails, lens flares, fog, stardust, distances of detail, the sound of rooms. (The camera behind a ship stands among the ships.) The page of an effect shows its models with the unsaved values (`entity.effect`, `model.mesh` with `layers`); particles are Fork Particle files (`.psb`), not read.
- **Interface:** key bindings, steering, messages for keys, the three graphics presets, fonts, mouse cursors, languages. Bindings and steering are defaults: the game reads the
  player's own saved keys first (**code**). One action on several keys stands in several rows without an id of their own: the second is `<id>.2`.

## Films of the mod's own

`x4/film.h`, CLI `media film`, editor: "Own film" where a film is chosen. The game shows a film by a scene (`cutscenes/<key>.xml`, all of a folder are loaded, also those of extensions) whose
`<video name>` it opens as `<name>.mkv` through its video library (FFmpeg 2.x beside the program). That one is given no container to expect, so it tells it by the content:
an `.mp4` works under the name `.mkv` (**code**, not tried in the game). It knows H.264 but neither H.265 nor AV1. X4Kit takes H.264 with 8 bits and AAC or no sound, as the game's own films, and leaves the file as it is.
The library opens a file and knows no catalogs: a packed mod keeps its films loose, as the DLCs do.

## Jobs and stations of a mod: which sectors

`location/@matchextension` is on when a job (`jobs.xml`) or a start station (`god.xml`) does not say it. By the schemas the entry then uses only places
of the extension it comes from, those of the base game for the game's own; 45 jobs of the game switch it off to reach the DLCs' sectors, too. So a mod's
job for Argon space needs it off. A copy made with X4Kit gets it, the form shows the switch, and "Worth a look" names an own entry without it. The flag
and its default were read in the code (`f03260`, `ef8b70`), the filter not to its end; not tried in the running game.

## Jobs: task settings

A task is an order of the AI scripts (`aiscripts/*.xml`, `<order id="Patrol"><params><param name= type= text= default=>`);
`x4::read_orders` reads all 86. The form names a setting by the script's own text (`{1041,10094}`), else by a name of X4Kit's
for the 22 the game's jobs use, and picks the control by type and value: switch, number with unit, area, formation (names of
page 20223), else text. "Add setting" offers what a job can hold: not debug switches, nor objects of a running game.
Settings whose limits are expressions have none in the form.

Changing a job's faction offers to change "Ship design of", "Owner" and "In space of" along where they were the same
(`Field::twins`; one undo step); a station at the start does so for its design.

Civilian traffic (`traffic`, 69 jobs with `<masstraffic>`) is a kind of its own: it has a ship group of `libraries/ships.xml`
instead of a ship, and places down to a single module.

## What hangs on an entity

`EntityStore::uses(kind, id, lang)` (`core/src/uses.cpp`; CLI `entity <kind> <id> --uses`, host and MCP `entity.uses`) lists what names an
entity: other entities, rows of files no kind describes, and with `scripts_of` the missions and scripts. The index behind it reads the
libraries and the macro files once (about a second), is kept, and takes over the unchanged files after a save.

- Which attribute names what comes from the forms' reference fields and the table `kRules`; an id counts only where its kind is meant
  (the faction `argon` is not the race `argon`). Pictures, sounds, effects and the lists for old saved games are left out.
- **Breaks or stays.** Taking a ship, weapon or module of the game out removes its ware only; the macro stays (`macro_stays`), so ship
  groups, loadouts and scripts that name the macro go on working. A macro of the project's own goes with it, and those break.
- **Minor** (`EntityUse::minor`): advertising signs, clothes, who stands around. Listed, never a reason to warn.
- Removing an entity, a mission or a script asks with that list (`shell/questions.tsx`, `entities/uses.tsx`; not yet own NPCs, windows and menus); the red box and its checkbox come only when something
  breaks. Each page ends with the card "Used by": one
  list of entities and scripts with icon and kind, filtered by kind. Rows without a page of their own are one folded line, "Other game data".
- The mod check reports each removed entity that is still named, once, with the number (docs/REPORTS.md).

What the game does with a name that leads nowhere is mostly to log it and leave the entry out (messages in the exe); not tried in the
running game.

## A new faction

`entity.duplicate` copies a faction's row and nothing else: the copy is known, but owns nothing. `add_faction` (`x4/faction.h`, "New faction" in the
page, `x4kit-cli faction new`, `entity.addFaction`) makes one that lives, after a faction that has stations with a defence, jobs and a logic of its own
(`faction_templates`). It writes rows beside the template's, never into a list that is there, as the DLCs do; only `ware/@illegal` is one attribute.

| File | What the new one gets |
| --- | --- |
| `factions.xml` | its row; the relations of the template, on both sides (the game's always stand on both, with the same number); what others are granted by the template |
| `colors.xml` | a colour and the mapping `faction_<id>` |
| `ships.xml`, `stations.xml`, `characters.xml` | copies of the template's rows, for it alone |
| `modules.xml`, `wares.xml`, `themes.xml`, `loadoutrules.xml`, `diplomacy.xml` | an entry beside the template's: `extension`, `owner`, `group`, `macro`, gift |
| `god.xml` | the stations chosen; suggested are a defence in each home sector (without one the sector is not its own) and shipyard, wharf, equipment dock, trading station and pirate base as the template has them, one after the other over the sectors; factories |
| `jobs.xml` | the template's that work anywhere from the start, with their escorts, and its police; not those for one sector, or that a story wakes up |
| `md/factionlogic.xml` | a cue with the game's `Manager`, beside the others: headquarters, goals, new stations, wars |

`strength` scales the quotas for the whole galaxy of jobs and factories, rounded up. Stations get a place clear of gates and other stations; in a sector with
a local highway the game finds one. Deleting the faction takes all of this out again (`drop_faction`).

Lists in the game's scripts that name factions one by one do not know it: the faction does not build another shipyard when it loses its own
(`md/factionlogic_stations.xml`), takes no part in diplomacy events (`md/diplomacy.xml`) and has no story missions. Offline only: unit test, all
templates of 9.00 with `verify --roundtrip`; not tried in the running game.

## Adding a kind

Kinds are data in `core/src/entities/*.cpp` (`x4/entity_kind.h` explains each member): file, row XPath, name, icon, group
and sections of fields. Paths are relative to the row (`price/@min`); `part = 1` is the macro named by `macro_ref`. `bracketed`
tags are written `[a, b]`; with `ref` they are entities. A row without a name takes its macro's (`name_macro`).
A reference that names a macro instead of an id has `ref_by` (`component/@ref`). Kinds with `lookup` only name and pick
references (blueprints, player characters, pictures): no page, no area, nothing of their own in "My mod".
`goes_with` ties a field to another (a ship's equipment to the ship): both are one change to list and take back.
`order` gives the schema's order of children for elements X4Kit creates. Setting a field to the game's value restores the
game's elements whole and takes away what an edit left empty, so that no patch remains.
Labels are marked `L("...")`; `npm run test` then asks for them in every language. `compare` names the fields that begin as columns of its table. A section with a `widget` gets a
special editor from `frontend/src/entities/widgets.tsx` (price, recipes, relations ...), others plain fields.

`Field::spoken`: a name the ship's computer says (formats/text.md, "Spoken names"). Its value may bring `voice`: new recordings by language, part of the draft like the
words, so undo and saving hold for both; `frontend/src/entities/Recordings.tsx` makes any sound file or the microphone into a WAV, the core the game's files.

Lookup kinds stand in `core/src/entities/lookups.cpp` (goods of baskets, sets of station modules and floating containers beside the kinds that name them): symbols, banners and colours of factions, films, voices, paint
themes. Films have no library: `film_library` (`x4/film.h`) reads them from the scenes as the virtual file
`x4kit/films.xml`. `quoted` marks a reference the file writes as a script text (`'ter_defence'`). `share` marks a weight in
a list: the page shows its part of all rows' weights beside it, only the weight is saved. `percent` marks a share or a factor, 1 in the
file for the whole: the page, its table, messages and "My mod" show 100 %, the file, the CLI and the MCP server keep the file's
number. `min` and `max` refuse a value on saving, so they stand only where the schema, the program or plain meaning sets them; what
the game or a list's untouched rows already have is never refused. `bar` puts a slider beside the number, from `min` to `max`. A
number's `fallback` shows while nothing is set. A faction's colour is
either `color/@ref` or `@r @g @b`: choosing one clears the other (`factionlook` in the page). The schema of 8.00 allows
both; own values were not tried in the running game.

## What a field does

Every field and every column of a list says what the game does with it: `every_field_says_what_it_does` (tests/test_entity.cpp)
fails for one without a text. A field brings its own `.help`, or `core/src/entities/help_texts.inc` has it by name: `ware.volume`,
`ware.production/time` for a column, `mission.<block>.<field>`, `*.<field>` for every kind (`core/src/entities/help.cpp`). The text is for players
who make mods: what a higher value changes, what empty means, no names of attributes. Where they come from: X4.exe 9.00, the
schemas, the values of all entries and the game's own menus; the few that are guesses say so or stay vague. The page shows them when the mouse
rests on the name; the sign beside it appears only with the mouse over the row, so a long form stays quiet.
`entity --kinds` lists them, `--coverage` what no form reaches.

The scripts that name the thing stand in the card "Used by" under every form (SCRIPTS.md).

The game's basic lists are in `core/src/entities/masterdata.cpp` (colours, loot, discounts and commissions, equipment
modifications, paints, ship selections, crews, roles, posts, kinds of rooms and what they are drawn from) and `universe.cpp` (`regionyield`). Each stands in the area
of its topic. What its side bar lists, in which order, and which small kinds share an entry is `frontend/src/entities/menu.ts`; a kind not named there comes last. `rows` may end in `/*/*` where the file names its rows
after what they do (`equipmentmods.xml`); a list may end in `/*` and have the row's own name as a column, `name()` (the extra
effects of a modification, `bonus/*`). A choice with a `group` is offered only for entities of that group (`group_of`): the game's
file has every extra effect under one of weapon, engine, shield and ship only. Not covered: `experiences.xml`.

Left out on purpose, after going through `entity --coverage` (2026-12, 9.00): effects, sounds and icons of single parts,
short names and names of factories, `dismantlefactor`, the ware a module is researched with, licences only one threshold of a ware's use names,
the threat score a handful of ships have, several drawn wares in one entry of a loot content (22 entries),
known objects and entries of the encyclopedia in a game start, moons, and everything only a schema knows. They stay as they are when the entity is saved.

## Versions of the game

One X4Kit serves 8.00 and 9.00. `since` and `until` of an `EntityKind`, `Section` or `Field` name the versions that have it
(`version.dat`: 800, 900); `entity.kinds` leaves out what the game read does not have, and the page asks again when another
game is read. A field whose time is over (a job's `loadout/level`) is still shown where it is filled. A path like `@ref#2` is one
part of an id made of four, the resource areas' `<size>_<ware>_<yield>_<speed>`.

## What reaches a savegame

`core/src/entities/in_save.cpp` (`x4::in_save`): for each kind and the fields that differ, one of `now`, `later` (only what is made from now on), `newgame`,
`unsure`, each with its reason. The form shows the strictest of its unsaved changes beside Save, "My mod" one sign per change, the CLI `entity --changes`. What it rests on
is in KNOWLEDGE.md, "What a savegame holds". A new kind needs its row there (unit test `in_save_knows_every_kind...`).

## The bar of a long page

`JumpBar.tsx`, part of `Cards`: pages with more than three cards that are longer than the view by a third show their names under the head. It reads them from the cards on the page, so a new
section needs nothing. Lists without entries keep their card: its explanation is what tells a modder that they exist.

## How a diplomatic event ends

X4.exe 9.00 draws one of an event's answers (`6f35b0`; code, read in the decompiled game): each weighs its `success/@weight`
(100 if missing, less than 0 counts as 0), the one the player supports `selectionweightbonus` (20) times the `eventbonus` of
the agent's rank more, cut to a whole number. Nothing asks for a sum of 100. `guaranteed` on the supported answer skips the
draw. With a sum of 0 there is no outcome. The menu's chance (`6f38f0`, `GetDiplomacyEventOptionChance`) is the same share, cut
to whole percent, but divides by 100 at least and always counts the bonus of the lowest rank: with weights below 100 together
it promises less than comes. `frontend/src/entities/outcomes.ts` counts as the draw does.

The events `neutral_illegal_activity` and `neutral_territorial_claim` call their answers `neutral_trade_dispute_...`, as the
event of that name does (data). An answer not called after its event is therefore `event/answer` in X4Kit
(`EntityKind::id_of`); the game looks an answer up within its event and needs no such thing.

The page of one answer shows the same bars (`OutcomeFields`): its own unsaved weights, the others as the event's page has them.

The bars can be dragged. "Nobody steps in" moves weight between two neighbours, their sum stays (`dragged`). "Player supports"
sets that answer's bonus alone, for the rank chosen above (`bonusAt`): the weights are the other bars' too. Less than 0 it cannot be,
and beyond 99 % it is `guaranteed`.

## Entities that belong to another

`EntityKind::under` names the kind whose entities the rows belong to, `group` holds the owner's id (an event's answers). The
navigator then has no entry for the kind of its own and lists its entities below their owner, in the file's order. The search
finds both: a hit below shows its owner, a word of the owner's name shows all of its own.

A sector's cluster is read from the galaxy's files (`map.members`, `of`), as a mod's names need not tell it. Owners with one
entry are folded at first (106 of the game's 128 clusters have one sector, often of the same name); what is opened from the
map unfolds its owner. A sector no listed cluster holds stands at the end by itself.

## Making a thing where it is chosen

`EntityPicker` offers one's own in the list itself, in two ways:

- **Small** (`OwnThings.tsx`): pictures (`pictureKinds`), music and a faction's colour. A small form takes the place of the
  preview. Pictures and music are written to the mod at once (`ui.setPicture`, `ui.addMusic`), a colour is a value of the form.
  A new picture gets the size of the one that was chosen (`like`), as the game's pictures of a kind share one.
- **Large** (`making.ts`): every kind that can be created and is reached through a field with `forField`. "New…" opens the
  dialog of that kind, the thing gets its own tab, and `MakingBanner` says there what it is for. The picker stays mounted but
  unseen: when the new id is in the list, it calls its own `onPick`, so the entry goes through the same checks as a choice by
  hand. The form it is entered in is changed, not saved. One at a time; "Do not enter it" ends it.

What makes a thing calls `madeNew(kind, id, doc, at)`; a thing made elsewhere meanwhile is not taken for it.

## Moons

`planets` of a cluster has the rows `moons` (`moons/moon`: name, geology, atmosphere, settlements, population, part). A row
that is renamed keeps its identity through `EntityValue::from`, otherwise a rename would be a removal and a new row, and the
fields the form does not show would be lost. A moon's population is written as the game does: a number with the text for it,
or "Uninhabited". Moons are offered as places a sector's workers come from, as in the game's own files (**data**).

## What the cards reckon with

Read in X4.exe 9.00 and 8.00 (code), the same in both unless said; nothing measured in the running game. Ships, guns and shields: docs/formats/flight.md.

- **Ware**: units per run = `amount` · product of the effects, cut off once; an effect is 1 + `product` · (x − 1), x = 1 + share of the workforce, or the
  sunlight. The workforce does not raise what is used up. Price by stock: average − f · (max − average, over half full average − min), f = (10t − 3t³) / 7,
  t = −1 (empty) to 1 (full): not a straight line. Full (`403b80`) is for a product its stock limit less what is reserved, at most goods for `<product factor>` /
  average price; for a resource the window between `<resource min max>` seconds of use.
- **Loot**: each `drop` rolls its `chance` (default 100), then `min` to `max` containers (default 1), and every container draws from the contents anew: with
  `selection="random"` one `select` by weight (0 or none counts as 1), else everything listed.
- **Job**: the game fills up to `galaxy`; `maxgalaxy` (default twice that) never makes ships, over it old ones are removed. An escort's `wing` is per leader
  and per `subordinate` entry; with `variation` V it is wing − V to wing + V − 1. Cluster, sector and zone are limits per place. `friendgroup` is 9.00 only: the ships of
  friends that are switched off count too (`f00360`), those of active ones only with `activefriendsaffectquotas`, which no job has. So the card's numbers hold.
- **A job's first time** (**code**, `f03f60`): a job that was never filled has `firsttime="1"` in the savegame and gets its ships at once in space, whatever
  `buildatshipyard` says, unless it has `preferbuilding`. A job that the savegame does not know starts like that, too (`ef8b70` and before). Afterwards
  `buildatshipyard` counts: a faction without a shipyard, or whose shipyard lacks wares, gets no more ships by such a job. All eight jobs of the Xenon for miners,
  traders and mines have it. So new ships in a running game take a job of one's own, or the switch off. **Not tried in the game.**
