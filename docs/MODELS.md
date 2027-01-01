# Own 3D models as station modules, weapons, bridges, cockpits, rooms, landing pads and gates

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-22. Test models: `scripts/ships/make_test_parts.py` (made by
X4Kit, plain Python). The pipeline is the ships' (SHIPS.md: formats, axes, meshes, collision, textures); this page has
what the other kinds add.

- **Proven offline** (X4Kit against the installed game's files):
  - An own model imports as storage, connection, production module and pier, as turret (own pieces; one piece; on a Split
    turret made of another component's parts), fixed gun and missile launcher. The patches apply with 0 errors, every
    index entry has its file, all parts load, the editor shows page, picture and 3D model.
  - `ship export` of the game's turrets, gun and storage and importing that file again: same size, every connection
    point, muzzle and pivot within 3 cm.
  - Docks, shipyards, the processing module, bridges, rooms and S/M cockpits (2026-12-22/23): one of each imported, all parts
    load. Exporting the template and importing that file again gives the same size and no false check for the 1M6S dock, the
    M wharf (`module_gen_build_dockarea_m_01`), the L yard, the scrap works, the Argon L bridge, the Nova cockpit and the bar.
    Every template reads without an error and has a part to replace: 35 docks, yards and processing modules, 17 bridges, 37
    rooms, the first variant (`_a`) of every S and M ship with a seat.
  - Removing one takes all its files, library entries and texts out.
  - Ships come out byte for byte as before this was added (one import, 20 files).
- **Only the running game can show, nothing here has been tried in it**: that a module can be built, joined and flown
  round; that the factions use it; that a turret turns, tilts, fires and recoils; that hidden stand-ins and X4Kit's own
  `.ani` files are taken; that the pictures show in the menus. For docks, yards and rooms: see the end of "Docks, shipyards
  and interiors".

Code: `core/src/ship_fit.cpp` (template, fit, export), `core/src/ship_project.cpp` (files, removal, building plans),
`core/src/weapon_parts.cpp` (moving parts), `core/src/shell.cpp` (templates that keep their working parts), `core/src/ani.cpp`, `host/ships.*`, `frontend/src/ships/`; tests
`tests/test_models.cpp`.

## What an import writes

| | Module | Weapon |
| --- | --- | --- |
| Ware | `module_own_<prod\|stor\|hab\|conn\|def\|pier\|radar\|welfare>_<id>` | `weapon_own_<size>_<id>`, `turret_own_<size>_<id>` |
| Copied from the template | ware with price, building material, research, licence, owners; macro | ware; macro with heat, turning speed, hull and projectile |
| Component | one part `part_main`; the template's points | the template's moving parts with their limits |
| Picture | icon `module_<macro>` | icon `upgrade_<macro>` |
| Besides | `libraries/modulegroups.xml`, `libraries/modules.xml` | `<ware>_data.ani` |
| Notes | `.x4kit/modules/<id>.json` | `.x4kit/weapons/<id>.json` |

Component and meshes lie in the template's folder inside the mod. Pictures are 256 x 256, 32 bits, one level: 2 of the
game's module pictures and 17 of its equipment pictures are stored so, the others compressed.

What the game does with such files (X4.exe 9.00; **code**): the LODs of a part must have no gap (formats/xmf.md, "File names"), and a
material with one missing texture is not drawn at all (formats/texture.md, "Missing files of materials").

A blueprint is no entry of its own: the player's blueprint is the ware. Who sells it follows from the ware's owners and
licence, which are the template's until changed on the module's page.

## Live with Blender

"Open in Blender" (`core/src/blender.cpp`, `host/blender.cpp`, `frontend/src/blender.ts`) on the import pages of ships, modules,
weapons, cockpits and NPCs, in the lists of the imported ones and on an imported NPC's page:

- X4Kit starts Blender with a script of its own (`x4kit_blender.py` in the temporary files; on Linux in `~/.cache/x4kit`). It
  brings the model in, saves it as `<name>_x4kit.blend` beside the source and writes `<name>_x4kit.glb` on every save:
  the whole scene with modifiers applied (not when a mesh has shape keys), under another name first and then
  put in place, so that X4Kit never reads half a file. The source itself is never written.
- Opened again, a `_x4kit.glb` leads back to its `.blend`. Any other source with such a pair beside it gets `_x4kit_2`.
- "Live" means every save, not every movement. The page asks once a second whether the file has changed. An open import
  page tries the new model on; without one, the imports whose source it is are read again in the open mod.
  What was moved by hand in an import's component since (MD5 in its notes, `written`) is not replaced unasked.
- "Rework it in Blender" saves the template (`ship.export`) and opens it, with size and place taken as they are: names and
  empties lead every part and point back to where it was.
- Blender is looked for in `Program Files`, `PATH`, the Steam libraries, the Microsoft Store's alias, Snap and Flatpak, the newest version
  first; Settings, "3D program" takes another folder.

Checked with Blender 5.3 without a window, 2026-12-24: the Nova out and back unchanged, all points, pieces and triangle counts the same;
saving out of edit mode; a folder with spaces and umlauts; the page following a save, on the import page and in the mod. **Not
tried**: Blender's window itself (the view set to the ship's size), other versions, `.fbx`/`.obj` through it, Linux.

## Which modules

320 wares are modules, each with a component. By class (`ship templates --kind module` lists 281):

| Class | Wares | Template? |
| --- | --- | --- |
| connectionmodule, storage, production, habitation, defencemodule, welfaremodule, radar | 68, 66, 64, 28, 27, 3, 1 | yes (one landmark storage has no part of its own: no) |
| pier | 25 | yes, its arms stay |
| buildmodule, dockarea, processingmodule | 23, 13, 1 | yes, everything that works stays (next section); not the two docks for ventures |
| ventureplatform | 1 | no: made for the online ventures |

What a replaced module loses (not a dock, yard or processing module): the template's lights, effects and own small animations (dishes, signs).

### Connection points

`snap` connections say where the next module joins; their own +z points outwards, and 660 of 733 lie on that face of the
hull's box. The import keeps each point's direction and moves it to the model's last face along it, so two modules stay in
line. A point whose line misses the model is named in the checks. Points can be dragged, placed by an empty of the same
name, and turned to one of six directions or by degrees.

27 of the templates, all of them parts of landmark stations, have no snap; the checks say so.

### Piers

A pier's arms are other components' parts (`xref_dockingbay_...`) at its docking bays, and an invisible box
(`bounding_box`, 22 of 25) marks the room of the docked ships. Both stay in place, as do all points; the model replaces the
pier's own hull and has to be built round them.

### Ways round the module

`<waypoints>` in the component's layer guide drones and small ships. They keep their share of the hull's box. Whether they
then pass through a very different hull is not checked.

### Who builds it

`modules.xml` says which races and factions use a module of which group, how many and with what; `modulegroups.xml` which
macros a group has. The import adds a group of its own with the new macro and a copy of every plan of the template's
groups, so nothing of the game changes; `--no-factions` (a tick on the page) leaves that out. A second group makes that
kind of module likelier in a faction's plan than one more macro in the old group would.

## Docks, shipyards and interiors

These templates have doors, lifts, landing places and people. A replaced hull would lose them, so only their outer skin is
replaced: the own component is the template's, copied whole, with the skin's parts taken out and one part added.

### What the game's files say

- **No file holds a walking map.** X4.exe names the step: "Could not process collision mesh %s for navmesh generation",
  "CreateNavigationMesh for %s: Could not init Detour navmesh"; `libraries/parameters.xml` has its settings (`<navmesh
  cellwidth="0.13" cellheight="0.11" maxslope="60" maxclimb="0.41">`). So the game makes it from collision meshes while it
  runs (**code**, not seen in the running game): in memory, when the player comes near, from the `-collision.xmf` meshes of a dock
  and all that stands on it, together. Areas join where the floor goes on (steps to 0.41 m, slopes to 60 degrees); it knows no
  ladder, lift or door. Left out: `walk_exclude`, `nocollision`, `nocollision_jolt`, `triggerpart`, and components with a half size
  over 500 (more than 1 km across). `navmesh_blocking` makes it anew around a part that moves; `walk_stairway` is for the player's own walking.
- People follow this map, the player collides with the `.jcs` shapes: a floor of one's own needs both files.
- So an own walkable area should work: "Own floors" below; **not tried in the game**.
- `collisiononly` on a connection (3294 uses, e.g. `bridge_tfm_l_01`) means solid but not drawn; `geometryinvisible` (107)
  not drawn.
- `<part ref="component.part">` (7821 uses) takes a part from a component with `referenceable="1"` (131 of class
  `positional`); large colliding hulls with LODs do so (piers, `engine_arg_s_combat_01_body`, Boron rooms). A component
  finds its own meshes and `.ani` in its `<source geometry>` folder; five pairs of components share one.
- Landing pads (`dockingbay_*`), rooms and much decoration are separate macros on the dock's or yard's connections. The skin
  holds no waypoints.
- The scrap works' main hull is tagged `animation` but its `.ani` has no keys for it: it may go.

### What is written

- The own component keeps the template's `<source geometry>`, so all that stays finds its meshes and animations. Every
  connection, tag, animation, reference, light, waypoint and box stays as it is.
- The new hull lies in a component of its own, `<ware>_hull` (class `positional`, `referenceable="1"`, own file), and hangs in
  the first as `con_hull_x4kit` with `<part ref="<ware>_hull.part_main">`.
- Points do not move: the model is built round them.

### Which part goes

Each own part of the template has one of three fates (page: "What stays of the template"; `--part <name>=keep|solid|drop`):

| Part | Told by | Without a choice |
| --- | --- | --- |
| works | an animation with keys, a trigger, `inside`, `ui`, `walk_*`, `navmesh_blocking`, `<restrictions>`, an unseen part that is no stand-in for the skin | stays, no choice |
| moves in a loop, glass, screen, light | animation, most of its triangles' materials | keep |
| paint | `p1paint.*`, decals, position lights | drop |
| hull | the rest | drop; indoors, when it collides: solid |

*solid* leaves the old walls and floor unseen but solid, so people walk where they did; the new hull then does not collide.
A part others hang on is hidden instead of taken out.

### Checks

Named in words on the page and by the CLI, measured against room the template itself leaves free: the model lies over a
landing place; closes the way to one; reaches into a building place; runs through somebody's place; closes the view from the
helm or the seat (more than half of what the template leaves open ahead); ends before a connection point or stands out past
it; shows its outside to those within; nothing of the floor stays. The 3D view shows these rooms as coloured boxes. The way
to a landing place is tried in 26 straight lines: a bent way a ship could fly is not found, so that check can be too strict.
They are warnings, not refusals.

### Own floors

A dock or yard can get a floor of one's own to walk on, beside or instead of an own hull.

What the game needs (**code**: X4.exe 9.00; **data**: its files):

- **data** The floor of the Argon docks is no part of the dock: its `part_main` is `walk_exclude`, and a room macro (`class="room"`) hangs
  on a connection tagged `room`. X4Kit does the same: component `<ware>_floor`, macro `<ware>_floor_macro`, connection `con_floor_x4kit`.
- **code** All walkable rooms and bays below one dock make one map, so areas join by touching. No waypoint, no connection between them.
- **code** People use `-collision.xmf`, the player both `.jcs` files. X4Kit writes them from the finest mesh, triangle for triangle.
- **code** A step is counted in cells of 0.11 m, rounded up: 0.44 m passes for people. Slopes to 60 degrees; areas under 64 cells
  (1.1 m²) are dropped; a person needs 1.65 m of height, and edges lose 2 cells (0.26 m).
- **code** A component whose half size, children included, is over 500 is left out whole.
- **data** Places for people are connections tagged `npc stand npc_generic` (or `sit`); `md/npc_instantiation.xml` fills them.
- **data** The Argon docks have a wall round their pads (top 3 m above the floor). A floor outside has to go over it, by a ramp.

How: name objects `floor`, `floor_deck` ... or choose "Floor to walk on" on the import page (`--piece <object>=floor|hull`); empties
`npc_stand*` and `npc_sit*` are places for people. A model of floors alone keeps its own size and place, and the template keeps its
skin. `scripts/ships/make_test_parts.py` writes `terrace.glb` as an example for `module_arg_dock_m_01`.

`core/src/walkmap.cpp` reckons the map offline with the figures of `libraries/parameters.xml`. The checks say when nobody gets
from the landing places onto the floor, and how far it is off (aside, up); when it is too steep or too large; when a place for people
cannot be reached. `ship walk <ware|macro>` lists the areas. **Offline**: the ramp, step and deck of `terrace.glb` lie in one area with
the M pad (460 of 35 566 m²). It is a likeness, not the game's own code: it counts the fence round a pad as lowered, and does not know
doors. The import reckons only the ground round the own floor, so it works on every template. `ship walk` takes a whole dock, and
refuses the 13 largest of 82 (the M yards, the Boron, Xenon and venture docks, the showrooms, a trading station).

Whether the game takes such a floor, and whether people come, **only the running game can show**.

### Bridges, cockpits, rooms

| Template | What it becomes | Who gets it |
| --- | --- | --- |
| a bridge (17, `bridge_*`) | `bridge_own_<l\|xl>_<id>`, a macro with its component | ships that choose it: the ship page's field Bridge |
| an S/M ship with a seat | `cockpit_own_<s\|m>_<id>`, a variant of that ship's component | the ships chosen on the page (`--for`), only those with the same hull |
| a room (37) | `room_own_int_<id>`, a macro with its component | the template's groups in `libraries/roomgroups.xml`, unless `--no-factions` |

- An S/M ship's visible cockpit is part of the ship's own component; `cockpit_gen_virtual_01` has no walls. So another ship's
  cockpit cannot be a plain choice: seat, canopy and hull are one piece. An own cockpit is the same ship with other walls.
- A bridge is a macro on the ship's `con_cockpit` (or `con_cockpit_01`); beside it stands the bridge's own connection, called
  either way. The game mixes them (Teladi L four times) and puts XL bridges on L ships (Split, Terran), so the field offers all
  17 and writes both values. Whether the window then lies free of the hull is not checked.
- Rooms are no part of a ship or station: scripts put a corridor and a room behind one of its doors while the game runs
  (`<create_dynamic_interior>`; doors are connections tagged `dynamicroom`), asking `libraries/rooms.xml` by tag and race; its group in
  `libraries/roomgroups.xml` says what is drawn from. Both are forms in the area Stations. So a room is tied to a race and a use, not to one
  ship; for one ship a script of its own names the room (Quasi Stellar's squad room on a carrier does so).
- 85 room macros exist; the 48 no room group names are not offered: nothing found that would place a copy.
- `--keep-cockpit` ("Keep the template's cockpit"): an own S/M ship keeps seat, controls, screens and canopy of the template;
  it was and is without them otherwise.
- Removing a bridge gives the ships that chose it the game's again (a ship of the mod's own: the template's); removing a
  cockpit gives its ships back their component. A module, weapon or cockpit that a copy still uses stays: the removal names the copies.
- Importing again keeps the template (SHIPS.md, "Importing again"); landing pads may change it: the copies made for ships' own ways in and out are built
  anew on the new pad, and what it has no landing place for any more goes, with a word about it.

### A look around inside

"Look at cockpits and rooms" (area Ships) lists the 17 bridges, 37 rooms and the small ships with a seat, and shows each from inside;
"From inside" does so in the 3D view of any ship. Where the eyes are (`x4::inside_view`, `model <macro>` prints it; **data**, not
compared with the running game):

- The connection tagged `cockpit`, where the game hangs the instruments: 1.7 m above the floor of a bridge, on a small ship 0.6 m
  above the middle of the chair's back (124 of 141). `player` is not it: on bridges and in rooms it hangs under the ceiling.
- Bridges that have it at their origin (Boron, Terran L 2, TFM, the expeditionary Paranid): 1.7 m above the place of the pilot.
- Small ships that hang it metres above the hull (17, mostly Boron): from the chair in the middle of the ship.
- Rooms: where the first person stands, with a look at the middle; corridors have nobody, there it is the middle, looking along.

The pilot's chair faces whoever comes in and turns when they sit down; it is hidden in this view. Shells that only keep light out are
never drawn, also under their misspelt name `part_shadwocaster` (19 rooms).

"Walk around" goes on foot (`frontend/src/walk.ts`): the triangles within 60 m, seen parts without light, lie in a grid of 0.5 m; the highest
one flatter than 60 degrees under the foot is the floor, everything between knee and head within 0.25 m pushes back. A foot gets up
0.41 m and down 1.2 m; where no floor is, nobody goes. All 47 bridges and rooms can be walked (measured, 4 to 500 m²).

Where one stands up is the nearest place beside the seat that the eyes see (doors and the seat do not count) and that is closed in (of 48 rays
from the head more than half meet something within 20 m). Without that a narrow cockpit ended on the hull outside (A-wing of the Star Wars mod) or
between cockpit and hull (Theseus). Of 196 S and M ships and bridges measured, 34 lost their place this way; there one stays in the seat and a line says so.
Whoever stops walking gets the view from before back, with the doors shut.

The numbers are the game's, from `libraries/parameters.xml` `<playerfirstperson>` (**data**; X4.exe's reader was not found):

| What | Value |
| --- | --- |
| speed | 4 m/s ahead, 2 back, 2 aside; running times 2, crouched times 0.5; reached with 50 m/s² |
| body | 1.7 m tall, 0.9 crouched (within 0.2 s), `width` 0.25; eyes 1.6 m up |
| jump | 0.5 m, gravity 9.81 |
| steps | slope up to 60 degrees; 0.41 m is `maxclimb` of `<navmesh>` |
| turning | 7 rad/s sideways, 5 up and down |

**Code** (`60ee00`, `d82870`, `d7f1e0`): `width` is the radius of a capsule, `eyeoffset` counts from the top of the head, also when crouched,
and the turning values limit the rate (in one mode the raw movement of the mouse comes on top, without a limit). Space jumps, C crouches. Walking is X4Kit's own on what is drawn, not the game's (which has collision
meshes of its own).

Doors open (`x4::ModelDoor`, `model <macro> --doors` lists them; `frontend/src/doors.ts`). **Data**: a door is a part with a track in its
component's `.ani`; what sets it off stands in the tags of its connection, of the part it is taken from (`<part ref>`: the lift doors of most
ships are `interiors_arg_airlock_01_body`) or of another part of its connection `group`, which moves together. What hangs on it goes along.

| Track | Tag | In the view |
| --- | --- | --- |
| `activating` | `trigger_nearby` | by itself within 2 m (`range_near` 1, `range_far` 5; `<triggerranges>` of `libraries/parameters.xml`) |
| `activating` | `trigger_interact` | with E or a click, at the part with the tag: lockers, showers, the switch of a shutter |
| `activating` | neither | stays shut: a script's |
| `doors_opening` | - | by itself (cabins of lifts) |
| `cockpit_opening`, `dockingbay_opening` | - | with E: cockpit doors, canopies, ramps, hatches. The game opens them by itself; when, was not read |

**Code**: how near is measured from the box of the parts tagged `trigger_nearby` or `trigger_interact`, 2 m sideways and 0.25 m in height by
default (`739f50`); shutting is a track of its own, `deactivating` (`73ab00`). The view plays the opening backwards instead: the same within
5 % for 124 of 141 tracks, plainly different for the bridge of the L terraformer, the Teladi manager's office and the coffee machine. Shut doors are walls, open ones none, but a
ramp let down is ground. Behind many doors is nothing to walk on: the game puts rooms there while it runs.

### How the game lights rooms

Read from the data, the shaders and X4.exe 9.00 (**code**); not compared with a picture of the running game, and X4Kit's view does **not** do
it yet: it has one neutral light, so rooms look flatter than in the game.

- A room or bridge brings its own lamps (`<lights>` in the component: `omni`, `spot`, `arealight`, `box`): 16 to 61 on a bridge, up to 338 in
  a room. Every lamp is added to the picture, none throws a shadow (the attribute `shadow` is read and not used); corners darken by SSAO.
- What comes from around is a cubemap of the running scene per place in `libraries/envmapprobes.xml`; rooms of the DLCs have none.
- Glowing textures light nothing. 9 to 29 lamps of a bridge are animated, for the red alert among others.
- One tone curve (a kind of ACES) inside and outside, no eye that adapts. It lifts the dark: 0.18 becomes 0.32, X4Kit's makes 0.14 of it.
- Unknown: the constant ambient light, how strong the sun is inside, when the animations play.

### The export as a start

`ship export` writes the replaced parts as meshes and all that stays below a node `x4kit_reference`, which an import leaves
out, so the file can be imported again as it is, at its own size and place. Repeated landing bays share their meshes: the M
wharf is 20.5 MB with 60 meshes, not 143 MB with over 4 million vertices. Rename or move your own objects out of that node.
The way through a 3D program and back has not been tried.

### Only the running game can show

That ships land, are built and leave; that people walk on unseen floors (the walking map from `collisiononly` parts); that a
static module's skin from another component collides; that a component may lie elsewhere than its geometry folder; how another
bridge looks in a hull it was not made for.

Not built: own moving parts for docks and rooms (weapons below, ships in SHIPS.md have them); two docks for ventures and the venture platform.

## Landing pads

"Landing pads" in the ships area lists what the ships have (`x4::load_pads`) and the mod's own; `newpad:` is the import page with kind `pad`.
The result is a dock area `pad_own_<size>_<id>_macro` without a ware, chosen on a ship's page (ENTITIES.md, "Landing pads"). Code: `core/src/pad.cpp`.

| Ships land on | What is written |
| --- | --- |
| the game's platform | the template's dock area with its bays, lights and paths; the model replaces only what the dock area itself draws round them |
| my model (`--bare`) | the model, and one bay `<ware>_bay` with nothing but its points: stand (`dockpos_pivot`, `dockpos`), `todock`, `launchpos` |
| nothing visible (`--invisible`) | the same bay without a model, for an opening of the ship's own hull |

- **Size** (`--size s|m`): only for the latter two. A platform of the game has lift, lights and room for one size. No ship of the game has a pad with a single M place,
  so `pad_template` takes one landing place of that size out of a pad with several, moved to the middle and turned ahead. On the page another size changes the template
  when it has none. An own pad keeps its ware when size or template change later: ships name it.
- The stand settles on the ground of the model: the lowest level a ship has room above, so the floor of a hall and not its roof. With "centre" that ground comes to
  the template's height, which is what a click on a ship's hull sets down.
- Checks: ground at the landing place, room for the largest ship of the size, free ways to both points.
- Such a bay has `<room walkable="0">` (no floor to get out on) and a plate of 4 cm as its only part, as no bay without one was seen; an invisible one also `uselandinggear="0"`.
- A pad that is still on a ship cannot be removed. `ship export --bare` writes the whole pad with its platforms.
- The page of a pad can show a ship on every landing place for its size: its "dockpos" on the bay's, landing gear out (`ModelOptions::equip` with `kLandedShip`; CLI `--equip x4kit_ship=<macro>`).
  It also draws each landing place as a frame, with the lines to its approach and departure point (`flightsIn`).
- **Not tried in the game**: own and invisible pads of either size.

## Station plans

`libraries/constructionplans.xml`: a `<plan>` is a list of modules, `<entry index macro connection>`, each with its place in the
station (`<offset>`) and, unless it stands by itself, the joint it hangs at: `<predecessor index connection>` names the module
and its point, the entry's own `connection` the point it docks with. Measured on all 276 plans of the game and its DLCs
(7895 entries, 7533 joints); **offline**:

- **Points:** the connections of a module's component with the tag `snap`, 1 to 11 of them; their +z points outwards. At a joint
  the two points lie on each other and face each other. How the module is turned about the joint is free, mostly a quarter at a time.
- **Turning:** `<rotation yaw pitch roll>` in degrees is yaw about y, then pitch about x, then roll about z, pitch and roll
  negative (`x4::plan_place`). So 7510 joints meet within a metre; any other order or sign meets fewer. X4Kit shows and asks for a
  roll the other way round, as everywhere. The 23 others are in old wharfs and shipyards.
- **What fits:** any point fits any other, except that points tagged `venture` only meet their like (one joint of the game). The
  other tags beside `snap` (`snap_aligned`, `ter_energycells`, ...) meet points without them.
- **Order:** entries are numbered 1 to n without a gap, a predecessor always before what hangs at it. 30 plans have several
  modules without one, so modules that stand by themselves are nothing unusual.
- **Turrets and shields:** `<upgrades><groups>` of an entry (218 entries), `<turrets macro group [path] [exact]>` and `<shields ...>`,
  one for each slot group of the module's component, never two for the same. `exact` is how many of its places are filled. The game's
  own planner writes no `path`; X4Kit writes rows as that does.

`x4kit-cli model <station module> --snaps` lists a module's points. The editor's page of a plan (`frontend/src/stations/`) builds
one: `plan.ts` has the rules above, and the core puts the numbers and the order right on saving (`x4::settle_plan`).

- A module that docks takes, of its own points and the four turns, the one that stands most upright, then the one that faces as
  its neighbour does. "Other side" goes through its other points, "Turn" by quarters about the joint.
- What hangs at a module moves with it. Removing one leaves its neighbours where they are, by themselves.
- Moved by hand, a module leaves its joint. With "Snap" on (the X key switches it) it docks, already while it is dragged, where a free
  point comes near another module's that it faces: 45 pixels as it looks, 80 to 1500 m (80 m where it would have to turn about). The
  rings turn it in steps of 15 degrees or the number entered beside it. Without, it stays where it was let go.
- Dragged from the list into the picture, a module docks at the ring near the mouse, else it stands there at height 0.
- "Copy" and "Mirror" take along what hangs at the module. A model cannot be turned inside out, so a mirrored module stands as the
  one of its own mirrorings (x, z, y) that its docking points take best; joints are made anew where points meet. It is placed whatever stands there: the clash is shown.
- Several modules chosen with Ctrl move, turn, copy and mirror as they are, without what else hangs at them. Any of them may dock: an
  entry names one predecessor only, so the joints between that module and the top of its group are then written from the other side.
- "Duplicate" (Ctrl+D) puts the chosen modules once more on the first side of them where no other module's docking points are.
- Nobody has yet built such a plan in the game.

**Modules that run into each other** (`x4/station_check.h`): each module becomes a grid of 20 m cubes, its collision mesh with what that
encloses, without parts nobody sees (a pier's `bounding_box` is the 6 km ships come in by) and without `fx_` and `anim_` parts. Two
clash when a fifth of the smaller one's cubes lie in the other, or a twentieth behind the other's outermost cubes: neighbours
touch and share their rims. In the game's 276 plans 24 pairs do, most of them connecting structures set into each other on
purpose. The game's planner has a switch that allows it as well, so it is a hint and nothing more.

**Costs and production** (`x4kit-cli station <plan>`, host `station.check`), read from the files, **offline**, not compared with the
numbers the game shows:

- A module's ware (`<component ref>`) has the material and the time under `<production>`: the method `default`, else the first.
  Prices are the average ones. Turrets and shields count by `exact`, one without it.
- The macro's `<production><queue ware method>` names what it makes, by that method of the ware, else by `default`; with several
  `<item>` they take turns. An hour makes `amount * 3600 / time`.
- `<effect type="work" product>` is what workers add at full number; X4Kit takes the share of those needed that can live here.
  What goes in stays the same. `type="sunlight"`: shown for 100 %.
- Workers eat as the ware `workunit_busy` says for their race, for `amount` workers in `time` seconds, all places to live taken.

**Plans from the game's planner:** `constructionplans.xml` in the player's folder (`Documents\Egosoft\X4\<id>`), written as the
library is, with `<patches>` for the mods a plan needs. `station --saved` lists them, `station --import` and "Import from the game" make
one a plan of the mod; modules and equipment the loaded game does not have are left out. The file is only read.

## Gates and highways

"Gates and highways" in the universe area lists the game's six gates and accelerators (`gate_models`), its nine signs, entrances and exits of highways (`highway_models`) and the mod's own; `newgatemodel:` is the import page with kind `gatemodel`
(`gate` is already the entity kind of a gate on the map). The result is a macro `gate_own_<id>_macro` or `accelerator_own_<id>_macro` without a ware, by what the
template is. It is offered as "Model" for every end of a gate on a sector's page and by `map model` (MAP.md). Notes: `.x4kit/gatemodels/<id>.json`.

- **What stays**: the trigger sheet (`triggerpart_eventhorizon`, radius 1.6 to 1.8 km), which takes ships to the other end, the horizon and the other effects. They keep
  their size whatever the model's is. The model takes the place of the frame; the frame's own lights, decals and lamps go with it.
- **Size** goes by width, the larger of width and height: accelerators are up to 12 km long, to one side. The middle of the model comes to the middle of the opening.
- **Checks**: something of the model in the opening, or before and behind it; a width far from the template's.
- **Collision**: the hulls of two halves of a ring together are as large as its disc, so cutting by volume alone would leave a closed, invisible wall. `convex_pieces`
  goes on cutting every piece that closes the opening (`closes`), up to 96 pieces.
- A model that gates on the map still have cannot be removed.
- **Offline**: a ring imported like the jump gate and like the Terran accelerator, chosen for a gate of the game, set back and removed without leftovers; four of the
  game's models exported and imported again have the same size and no false check. **Not tried in the game**: flying through one, its collision, its look from afar.
- **Highways**: a template of class `adsignobject`, `highwayentrygate` or `highwayexitgate` makes a `highwaysign_own_`, `highwayentry_own_` or `highwayexit_own_<id>_macro`. Signs stand along the road only near stations (MAP.md, "Superhighways").
  What stays: the connections pictures hang at (`adspot`, `adsign`) and the effects; the light cones of signs go with the frame. The road, 200 m to each side of its line, is checked like an opening where the template goes round it.
  Only a template whose frame collides gives a hull that collides. A model a highway still has cannot be removed.
- A model's page lists where it stands and gives it to one, several or all gates or highways.

## Weapons

268 weapon wares; 257 are templates: 99 guns and 18 launchers fixed to the hull, 108 turrets and 32 missile turrets. Not:
mines and the bomb launcher (no weapon in a slot), spacesuit weapons, and three main guns without parts (their barrel
is part of the ship's hull: Kha'ak destroyer and battleship, Terran flagship).

### Moving parts

A turret is a chain: a still part, one that turns (`<restriction type="rotation_y">`), one that tilts (`rotation_x` with
limits), often a barrel that recoils, and on it the muzzles (tag `laser` or `rocket`). All turrets and nearly all guns
have it; missile launchers are one still part. The parts' names differ from weapon to weapon, so X4Kit goes by the
restrictions and the muzzles' parents, never by name.

- An object of the model named like a part (also `part_gun.001`, or below such an object) becomes that part and turns
  about its own origin. Others stand still. The page and `--piece <object>=<part>` choose otherwise.
- If no object has such a name, the whole model moves: a gun tilts and turns, a turret only turns, which the checks say.
- `ship export` gives the template in these pieces, named and with their origins: the best start.
- A turning or tilting part without a mesh stays as a hidden box of 10 cm, as the game has them (`detail_xs_rotator`,
  `hidden="true"`, a few triangles), so that what hangs on it still moves.

Steering jets (`p1_effect_unlit`) have no `diffuse_map`, only a `color_glow_map`: the 3D view draws them with that; without it
they are white squares.

### Poses

116 of 140 turrets stand folded in their component and unfold by the animation `turret_active` (formats/ani.md). X4Kit
shows, measures and fits the unfolded one, and an own turret always stands so: its animations keep their names and
lengths and move nothing, except the recoil when firing, which is the template's distance at the new size. "Turrets folded in"
beside the 3D view (`ModelOptions::folded`, `model --folded`) shows them as the component has them, which is how they rest:
`turret_arg_m_laser_02_mk1` is 4.3 m high then and 7.3 m when it may fire. An own turret looks the same both ways.

### Size and shots

A gun is as long as the template, a turret as large along its longest side, standing on the template's foot. The slot it
fits comes from the template's connection tags. `--bullet` (page: "Fires the shots of") takes another weapon's projectile,
but a weapon that fires missiles and one that does not cannot be mixed: a launcher needs ammunition and storage.
