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
| `sector`, `cluster` | `libraries/mapdefaults.xml` | names, sunlight, economy, security, rules; planets ([MAP.md](MAP.md)) |
| `region` | `libraries/region_definitions.xml`, those with resources; until 8.00 | wares and yields, density, radius |
| `asteroidfield` | `libraries/region_definitions.xml`, those with asteroids or nebulae; since 9.00 | density, radius |
| `resourceyield`, `gatherspeed`, `resourcesize` | `libraries/regionyields.xml`, since 9.00 (`regionyield` until 8.00) | what a yield, a mining speed and a size of a sector's resource areas mean |
| `clusterposition` | `maps/xu_ep2_universe/galaxy.xml` | where a cluster lies; edited by dragging it on the map |
| `faction`, `race` | `libraries/factions.xml`, `libraries/races.xml` | names, relations, licences |
| `traffic` | `libraries/jobs.xml`, jobs with `<masstraffic>` | civilian ships around stations: ship group, number, where |
| `research` | `libraries/wares.xml`, `transport="research"` | name, time, place in the menu, what must be researched first, what it costs. What it unlocks stands elsewhere: a module names it ("Research for the blueprint"), scripts react to `event_player_research_unlocked` |
| `gamestart` | `libraries/gamestarts.xml`, those with a `<player>` | menu text, picture and facts; character, name, money; place; ship with equipment and crew; inventory, blueprints, research, known sectors, relations; what the universe holds |
| `loadout` | `libraries/loadouts.xml` | a named equipment of one ship, which starts and missions refer to |
| `colour`, `uiplace` | `libraries/colors.xml` | the interface's palette (red, green, blue, opacity, glow) and which colour each place shows ([formats/ui.md](formats/ui.md)) |

`x4kit-cli entity --kinds` prints every field.

## How an edit becomes a patch

1. `EntityStore::read` takes the values from the merged game, with the project and without it (`values`, `game_values`).
2. `EntityStore::edit` applies the changes to copies of the merged documents. It refuses unknown and readonly fields
   and values that are no number or outside the field's range.
3. `write_project_files` runs `make_diff` against the game **without** the project, for all files before the first is
   written. A file that no longer differs from the game loses its patch.

As with `project.author`, a file's patch is written anew as a whole: comments and `if` conditions written into it by
hand are not kept.

A name is a `{page,id}` reference. Changing it leaves the game's text alone (other entities may use it) and writes a
text on the project's own page, in the edited language and in English. The page number is 900000 plus a hash of the
project id modulo 90000, so two mods can meet on one page in rare cases. A text of the project's own that nothing names any more (the game's
name is back, the entity is gone) is taken out with the same save.

Duplicating a ship, a module or a piece of equipment gives the copy a macro file of its own
(`<mod>/<the original's folder>/<new id>_macro.xml`, named in `index/macros.xml`), so its values are its own. The model
(component) stays shared; its picture in the menus is the original's, by an entry in `icons.xml`. Removing the copy takes both out again; so do its name and its picture. The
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

## Game starts

123 of the 124 starts are listed (one only advertises an extension that is missing): 16 to play, the Timelines hub
and its 39 scenarios, 40 tutorials (11 of them unfinished), the station designer, the 2 templates of the custom editor and
24 tests.

- **Place.** `location/@zone` wins over `@sector` (gamestarts.xsd). The form shows the sector either way and writes a
  sector. The position keeps its numbers; "To the middle" sets them to 0. Starts on a map of their own keep their place.
- **At a station.** "Begin docked at a station" picks one of the stations of `god.xml` that every new game has and writes
  what the game's own starts write for a docked ship (`tutorial_shipupgrade`, `scenario_tharkas_cascade`): `stationgodentry`,
  `docked="true"`, `<player disembarked="false"/>` and the station's sector. The player sits in the ship; a start on foot
  in a room keeps its room only at the game's own station. "Begin in space instead" takes all of it away. Whether a large
  ship fits the station's docks is not checked.
- **Ship.** A start has at most one ship. Choosing another one brings the game's own loadout for it (`loadouts.xml`) or,
  without one, basic equipment of the ship's maker; software and supplies stay. Slots and what fits come from
  `model.slots`; the 3D view shows the equipment as edited. 41 starts only name a loadout: it is shown, and "Change for
  this start" copies it into the start.
- **Equipment rows.** Slots by path (`../con_engine_01`); turrets with a slot group and medium shields with one by group
  (`<groups>`), as in all 237 loadouts. Rows for slots the ship does not have are listed and can be removed.
- **Relations** are shown in the menu's points, -30 to 30, by the table the game keeps in `custom_budgeted`
  (`<budget><relations><parameters>`): 0.01 is 10, 0.1 is 20, 1 is 30.
- **Further ships and stations** (`player/property`): each ship with number, place and equipment, stations by a plan of
  `constructionplans.xml`. **Schema-checked only** (gamestarts.xsd with .NET's validator, 0 errors): no start of the game
  has any, so how the game treats them is open.
- **Modifications, pilot, budgets**: paint and equipment modifications, clothing, the pilot's people and skills; for the two
  templates of the game's custom editor what fills their budgets and what may be set. Weapon, shield and hull modifications,
  clothing and the pilot of a playable start are used by no or one start of the game.
- **A duplicate** is the whole element under a new id, plus:
  - its stations: `god.xml` builds some for one start only (`<quota gamestart="...">`: the trader's factory, the
    scientist's headquarters), and the copy gets a quota of its own (`EntityKind::companions`);
  - its scripts (`core/src/entities/start_scripts.cpp`): a cue with `module="<id>"` runs for one start only, so the
    attribute becomes a condition that names both, and every `player.module == '<id>'` (or `!=`) in the mission scripts
    takes the copy as well. `x4ep1_gamestart_fight` needs 2 operations in one file, `boron2` 44 in 6. All 115 starts whose
    id a script names this way were joined and left again offline. The scripts expect the original's ship, people and place: after changing
    those they may fail. The dialog can leave the scripts out, and the unlock condition of a locked start.
  Removing the copy takes all of it back, in any order.
Not covered: cutscene, intro, loading screen, timeline, encyclopedia, budget parameters and stories of the custom editor,
scenario scores, hidden regions. All of it survives an edit. The facts in the menu are text: they do not follow the ship,
money or place. Not tried in the running game.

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

## Adding a kind

Kinds are data in `core/src/entities/*.cpp` (`x4/entity.h` explains each member): file, row XPath, name, icon, group
and sections of fields. Paths are relative to the row (`price/@min`); `part = 1` is the macro named by `macro_ref`. `bracketed`
tags are written `[a, b]`; with `ref` they are entities. A row without a name takes its macro's (`name_macro`).
A reference that names a macro instead of an id has `ref_by` (`component/@ref`). Kinds with `lookup` only name and pick
references (blueprints, player characters, pictures): no page, no area, nothing of their own in "My mod".
`goes_with` ties a field to another (a ship's equipment to the ship): both are one change to list and take back.
`order` gives the schema's order of children for elements X4Kit creates. Setting a field to the game's value restores the
game's elements whole and takes away what an edit left empty, so that no patch remains.
Labels are marked `L("...")`; `npm run test` then asks for them in every language. `compare` names the fields that begin as columns of its table. A section with a `widget` gets a
special editor from `frontend/src/entities/widgets.tsx` (price, recipes, relations ...), others plain fields.

Lookup kinds stand in `core/src/entities/lookups.cpp`: symbols, banners and colours of factions, films, voices, paint
themes. Films have no library: `film_library` (`x4/film.h`) reads them from the scenes as the virtual file
`x4kit/films.xml`. `quoted` marks a reference the file writes as a script text (`'ter_defence'`). `share` marks a weight in
a list: the page shows its part of all rows' weights beside it, only the weight is saved. A faction's colour is
either `color/@ref` or `@r @g @b`: choosing one clears the other (`factionlook` in the page). The schema of 8.00 allows
both; own values were not tried in the running game.

Under every form stands which scripts name the thing ("Used in scripts", SCRIPTS.md).

The game's basic lists are in `core/src/entities/masterdata.cpp` (colours, loot, discounts and commissions, equipment
modifications, paints, ship selections, crews, roles, posts) and `universe.cpp` (`regionyield`). Each stands in the area
of its topic; the area `basics` holds only what belongs to none. `rows` may end in `/*/*` where the file names its rows
after what they do (`equipmentmods.xml`). Not covered: the extra effects of a modification (`bonus/*`), loot written
straight into a drop, `diplomacy.xml`, `terraforming.xml`, `experiences.xml`, `parameters.xml`.

## Versions of the game

One X4Kit serves 8.00 and 9.00. `since` and `until` of an `EntityKind`, `Section` or `Field` name the versions that have it
(`version.dat`: 800, 900); `entity.kinds` leaves out what the game read does not have, and the page asks again when another
game is read. A field whose time is over (a job's `loadout/level`) is still shown where it is filled. A path like `@ref#2` is one
part of an id made of four, the resource areas' `<size>_<ware>_<yield>_<speed>`.
