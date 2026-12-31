# Ships: own 3D models as new ships

Station modules and weapons go the same way: what they add is in [MODELS.md](MODELS.md).

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21, Blender 5.3. Test model: "Kestrel"
(`scripts/ships/make_test_ship.py`, made by X4Kit, nothing taken from a game or another model).

- **Proven offline** (by X4Kit against the installed game's files):
  - The game's meshes are written again **byte for byte**: all 63 146 `.xmf` (6.35 GB, 120 s on 3/4 of the cores,
    `x4kit-cli mesh --rewrite`). formats/xmf.md, "Writing".
  - The game's collision shapes (`*-hull.jcs`, `*-mesh.jcs`) are Jolt Physics 5.0.0's own files: X4Kit builds them from
    the collision meshes with the same library and gets 3583 of the 3924 single hulls and 3233 of the ship meshes **byte for
    byte**, the rest with the same triangle count and box (formats/jcs.md).
  - The tangent frame as the game holds it (tangent against u, the sign of `cross(normal, tangent)` in the normal's fourth
    byte): 99.45 % and 91.4 % of 4.4 million triangles of the S ships agree (`mesh --check-frames`); an imported hull 100 %.
  - The same model as `.glb`, `.fbx` and `.obj` reads to the same 926 triangles and the same size to the millimetre.
  - An import writes a mod that `check` applies with 0 errors; the merged game data finds the ware, macro, component,
    meshes, materials, texts and picture; `model` loads the new ship with its docked macros; its own meshes and shapes read
    back; the editor's ship page shows it with its picture and the game's shading.
  - `ship export` and importing that file again places every point exactly where the game has it (30 of 30, the Nova),
    and the hull at the same size.
  - Removing it leaves nothing in the mod (only `content.xml`), from the CLI and from the editor.
- **Only the running game can show** (see "In the game"): that the ship appears, flies, docks, can be boarded and does not
  crash; how the hull looks under the game's lights; whether the collision feels right.

Code: `core/src/scene.cpp` (all formats in), `core/src/ship_fit.cpp` (template, fit, export), `core/src/ship_project.cpp`
(files, mod, removal), `core/src/collision.cpp` (Jolt), `core/src/xmf.cpp` (writer), `host/ships.*`, `frontend/src/ships/`;
tests `tests/test_ship.cpp`; fuzz targets `fbx`, `obj`, `xmf` (now read, written, read).

## How a ship hangs together

```
libraries/wares.xml            the ware: id, price, who makes and sells it (owner), <component ref="<macro>">
index/macros.xml               macro name -> file
assets/units/size_s/macros/ship_*_macro.xml   class ship_s, <component ref>, properties (hull, physics, jerk, storage,
                                              people, software, purpose, thrusters), <connections>: cockpit, docks,
                                              storage, ship storage as macros of their own
index/components.xml           component name -> file
assets/units/size_s/ship_*.xml the component: <source geometry> (its data folder), <layers> (lights, trail emitters,
                               waypoints), <connections>: parts with LODs and materials, and named places with tags
assets/units/size_s/ship_*_data/<part>-lod0..3.xmf, -collision.xmf, -collision1.xmf, -hull.jcs, -mesh.jcs
libraries/material_library.xml collection.material: shader, textures, values
libraries/icons.xml            the pictures in menus: by the macro's identification icon, and "ship_<macro>"
libraries/ships.xml, jobs.xml  which factions fly it (by tags, not by name: a new ship joins by its tags and size)
```

What the component's connections are, by their tags (all 227 S, M, L, XL ship components of the game, `cx` survey,
2026-12-21):

| Tags | What | In every ship of a class |
| --- | --- | --- |
| `part` with `<parts>` | geometry (the hull in pieces; `ref="component.part"`: chairs, thrusters, airlocks of other components) | all |
| `engine <size> ...` | engine slot | all |
| `weapon`, `turret`, `shield` `<size>` | equipment slots | turret and shield in every L; shield in every L/XL |
| `cockpit cockpit_visible` | where the cockpit (S/M: a virtual macro) or bridge (L/XL) hangs | all |
| `dockpos`, `dock_xs`, `dockingbay`, `dockarea`, `launchtube` | where it docks, where drones and ships dock on it | `dockpos` in every S and M |
| `storage` | cargo (a storage macro) | every M |
| `player`, `playercontrol`, `npc pilot ...` | where the player and the pilot are | in most S and M |
| `countermeasures`, `jumpdrive`, `cargotube`, `uianchor`, `impactindicator` ... | effects and interface | |
| `position`, `contents`, `ship ship_s` | the component's own places | all |

Minimum that is known to work: the Star Wars total conversion's `hyena` (S, read only, not run): one hull part
(`part_main` with 3 LODs, `-collision.xmf`, `-hull.jcs`, `-mesh.jcs`), engine, weapon and shield slots, `con_dockpos`,
`con_cockpit`, `con_storage01`, `con_control01` (`npc pilot control sit`), `con_countermeasures_01`, `space`, `position`,
`container`; no chair, no airlock, no animation, no lights. 186 of its 190 ship data folders bring `.jcs` files; two
carriers without them exist in a released version. X4.exe names a missing one ("Missing collision hull shape file: %s",
"Missing collision mesh shape file: %s") and then builds shapes from the collision mesh (strings and their uses read in
the executable): **code**: a mesh shape from it and one convex hull round the whole part (`c8a30`), so a hollow hull would be closed; X4Kit writes the files.

## The way

```
x4kit-cli new my_mod --id my_mod
x4kit-cli ship templates                                      # the game's ships one can build on (257)
x4kit-cli ship points ship_arg_s_fighter_01_a                 # its points
x4kit-cli ship export ship_arg_s_fighter_01_a -o nova.glb     # optional: a game ship as a start, points as empties
  ... any 3D program: export .glb, .gltf, .fbx or .obj ...
x4kit-cli --project my_mod ship import kestrel.fbx --as kestrel --like ship_arg_s_fighter_01_a --dry-run
x4kit-cli --project my_mod ship import kestrel.fbx --as kestrel --like ship_arg_s_fighter_01_a --name Kestrel \
          --description "..." --picture kestrel.png [--forward +z] [--up +y] [--scale 1.2] [--no-fit] [--point con_engine_01=1,0,-5]
x4kit-cli check my_mod && x4kit-cli pack my_mod out
x4kit-cli --project my_mod ship remove kestrel
```

## Import, step by step

1. **Read** (formats/models_in.md): any of the four formats into one scene; textures beside the model, also found by
   name; files outside its folder only when allowed.
2. **Axes.** The model's front and top (defaults +z and +y: what Blender's glTF and FBX exporters write for a model whose
   front is Blender's -Y). Game = (right, top, front) with right = front x top in the file's right-handed space: a mirror,
   which is exactly the change to the game's left-handed space, so the triangles keep their order and their faces stay
   outwards (proven by the export -> import round trip and by `obj_check`: 100 % of the faces wind outwards).
3. **Size and place.** As long as the template's hull (along z), times the slider; its middle to the template's hull's
   middle, then moved by hand. The template's hull is its visible own parts (not effects, not other components' parts).
4. **Points.** Every connection of the template with a place, and its trail emitters, keep their share of the hull's box;
   engines, weapons, turrets, docks and trails are then moved onto the nearest place of the new skin, keeping the distance
   they had from the template's (an exhaust behind, a docking point below). Moved by hand, or by an empty node named like
   the connection in the model (as `ship export` writes them): exactly there. A point keeps the way the template has it
   (until 0.9.0 a moved one lost it), unless it is turned on the page in degrees. Pairs (the same kind mirrored in x within 1 % of the
   length) move together in the editor.
5. **Checks in words**: no engine point; inside out (the hull's signed volume against the template's); more than four times
   the template's hull triangles; pictures without texture coordinates; a point far outside; a size far off.
6. **Meshes.** LOD 0 as fitted, LOD 1-3 with 60, 35, 15 % of the triangles (meshoptimizer 1.3, each material alone, its
   border kept). Vertex layout as 5849 of the game's files: position, normal, tangent, uv, tint, masks, 36 bytes; tint
   white (the textures' own colours), masks 0 (no paint, no dirt); 16-bit indices up to 65 535 vertices. The game changes the
   LOD by the size on the screen, for ships from 300 (S, M, L) or 400 pixels (XL) down (formats/xmf.md, "Which LOD").
7. **Collision** as the game's files are made (formats/jcs.md): `-collision.xmf` = LOD 0's places welded, `-collision1.xmf`
   = LOD 1's; `-mesh.jcs` from collision1; `-hull.jcs` one convex hull, or a compound of hulls when cutting the shape
   gains a seventh of its volume (the game's own L and XL hulls are compounds of up to 60; the Nova is one hull, and so is
   an imported Nova). How Egosoft cuts is not known.
8. **Materials**: one per model material on `P1_complex_surface.fx`, the game's hull shader, with the model's pictures:
   base colour times its factor (BC1), normal map (BC5; flat when there is none), smoothness = 1 - roughness and metalness
   (BC4; from glTF's combined picture or FBX/OBJ's single ones), glow (BC1); dirt, fine detail and strengths as
   `generic.generic_p1_hulltexture` has them. Under `assets/textures/<ware>/`.
9. **The mod.** The template's ware duplicated (EntityStore::duplicate: own macro, index entry, name, picture), the
   macro's component changed to the new one; the component in a file of the mod's own (`assets/units/size_s/<ware>.xml`):
   the template's without its parts, lights and animations, connections that hung on removed parts placed in the
   component, one part `part_main` for the new hull; its `index/components.xml` entry; the material collection; the
   picture (`assets/textures/ui/shipicon/<ware>.gz`, 128 x 128 uncompressed as the game's) under the macro's icon name and
   `ship_<macro>`. `.x4kit/ships/<id>.json` keeps the file and every choice for reading it again.
10. **My mod** lists it once, as the ship. Its values (price, sellers, hull, speed, cargo) are edited in the ship's page as
    for every ship. Removing it (CLI, the page's "Remove from mod", My mod's take back) takes out ware, macro, component,
    index entries, materials, pictures, texts, files and notes. While a copy of the ship still wears the model it is refused, with the copies named.
11. **Places for equipment** are changed, added and taken out on the ship's page as for every ship. Importing again keeps that: the notes hold where the import had set them
    (`places`), and what stands elsewhere since counts as a point moved by hand (`project_ships`), so the import's page shows it there and has the last word; new places
    and those taken out are carried over from the old component (`keep_places`). "Reset the places for equipment" on the import's page (`reset_places`, for that one import) leaves all of it out. Movements and landing pads of an imported ship are still set in the import alone.
12. **Importing again** keeps the template and brings copies up to date: one with a component of its own (its places were changed) gets the new levels of detail, sizes and
    materials. Where the new model has other parts than the one before, that cannot be done, and the import is refused with the copies named. `x4::join_movement` lets a copy
    move as the original does (the script names both macros) and takes its name out again with it.

The ware id is `ship_own_<size>_<id>`: the ships area groups by the third word.

## Moving parts

Landing gear, canopy, ramp and ladder, docking and turret hatches move by the template's animations (`<source geometry>.ani`,
formats/ani.md). 190 of the game's ship components have such parts, 1775 in all (data, 9.00). `ship points` lists them with
what moves them ("moves with landinggears"). A piece of the model takes one over:

- An object named like the part (also `anim_canopy.001`, or below such an object) becomes it and turns about its own origin. The page
  ("Moving parts") and `--piece <object>=<part>` choose otherwise. All other objects are the hull. An object whose origin is the
  file's gets the template's joint, at its share of the new hull; the point `part:<name>` moves it.
- Build them as they are in flight: gear in, hatches closed. In rest (`_inactive`, `_closed`, `deactivated`) the game's parts stand
  where the component has them (1770 of 1775). `ship export` gives them in this pose, named, at their origins: the best start.
- The part keeps the template's connection (without `detail_*`, so that it does not vanish from afar), its animations' names and
  lengths; turns stay, ways grow with the ship. A part it hangs on and that moves too, but has no piece, stays as a hidden box of
  10 cm. An animation the template names higher up (`anim_main` for landing gears) is named at the first part that is left.
- Engines, lamps and other points that hang on a part go with it.
- Not offered: doors, lifts, buttons and effects, which belong to the inside. With "Keep the template's cockpit" the hull is a component
  of its own, in one piece: nothing of it moves then; the kept parts of the template do.
- **Not tried in the game.**

## Movements of the game's ships

Every ship page plays and changes what its model moves (section "Movements" below the 3D view). Core: `core/src/ship_motion.cpp`; CLI `motion
<ship>`, `model <ship> --moves`; page `frontend/src/entities/Motions.tsx`. 193 models, 1552 rows (9.00 with DLCs): landing gear 812, way into the
cockpit 340, docking hatch 253, turret hatch 107, always moving 38, scrap hatch 2. Way there and back match in 1957 of 2025.

- A row is a movement and a part: seconds there and back, the way in metres and the turn in degrees between rest and end, on the part's axes.
- A change is written twice, so that both agree: the keys to `subst/<geometry>.ani` of the mod (only a substitute takes the place of a file of
  the game, formats/extensions.md; for a DLC's ship the mod depends on the DLC to load after it) and the frames to `<animations>` of the component,
  as a patch. Each key keeps its share of the way and of the time. Which of the two lengths the game goes by when they differ is not settled.
- A ship your open mod brings itself has only the mod's own `.ani`: it is changed in its place, without a way back to an original, so a part
  has to keep some of its way. Checked with the Star Wars mod (152 models, 659 parts, X-wing wings among them); some of its frames and
  `.ani` lengths differ by a factor from the start and keep it.
- All ships with the model share it. Values set back to the game's take both files away again.
- Checked: `motion --check` (unchanged rows leave all 193 files byte for byte; changed ones come back as typed), `ship_motions` in
  `tests/test_mesh.cpp`; in the page the time a movement takes and where its parts end. **Not tried in the game.**
- New movements for parts that stand still in the game: not offered; import the ship with an animation of its own instead.

What sets a movement off (**code**, X4.exe 9.00; the game posts an event to the ship's parts, which run the animation of that name):

| Movement | When |
| --- | --- |
| landinggears | out on docking, in on undocking; a script action |
| cockpit | open once attached to a dock whose macro allows it, closed on other docks and on undocking; a script action |
| dockingbay (hatch of a hangar) | bay assigned, docking, undocking, launching |
| turrethatch | two virtual functions of the turret; who calls them was not found |
| scraphatch | event 67; not looked up further |
| loop, active | runs by itself |

## Moving parts of your own

Objects of the model that the template does not know can move, too: folding wings, a ramp, a dish. Core: `core/src/own_motion.cpp`;
page: "Movements of your own"; CLI: `--move-clip`, `--move`. Not with "Keep the template's cockpit" (the hull is one piece then).

**How a modder does it.** Either an animation in the file (one per movement; `.glb`, since Blender's FBX export writes every action
for every object): it begins as the ship flies and ends as it should be on the occasion ("The other way round" turns that about).
Or no animation: choose the object, say by how much it turns and shifts about its origin, and how long that takes. Both then ask when:

| When (CLI) | What happens in the game | How sure |
| --- | --- | --- |
| On landing, with the landing gear (`landing`) | the engine plays it itself, on every ship, whoever flies it | **code**, **data** |
| Always, over and over (`always`) | an endless `loop` | **code**, **data** |
| While the travel drive runs, while it boosts (`travel`, `boost`) | the engine has no such trigger; the import writes a Mission Director script that asks for it, for the ship the player is in | parts **code** and **data**, the whole not seen |
| When a script asks for it (`script`) | `<trigger_animation object="$Ship" group="'x4kit_script'" trigger="activate"/>`, back with `deactivate` | **code** |

**What the engine does** (X4.exe 9.00, addresses in scripts/re/exe/README.md):

- `libraries/animation_sequences.xml` is the state machine: `landinggears_inactive` - `activate_landinggears` -> `_activating` -
  end -> `_active` - `deactivate_landinggears` -> `_deactivating` -> `_inactive`; the same with `deactivated`, `activating`,
  `active`, `deactivating` for `activate`/`deactivate`; `loop` follows itself (data). The first `<animation>` a connection lists is the
  state it begins in (code).
- A trigger counts only for the state a part is in; one that comes while it is on its way is lost, not kept (code). So the script
  asks again and again what the ship does, and waits until the part has arrived.
- Landing gear: out when the ship enters the inside of a station or larger ship, in again when it leaves; it stays out in
  a bay unless the bay's `<dock uselandinggear="0">` (17 bay macros) says otherwise (code, data).
- A connection with a `group` does not hear a trigger for the whole object, only one for its group (code). X4Kit's parts for
  `travel`, `boost` and `script` have the groups `x4kit_travel`, `x4kit_boost`, `x4kit_script`, so nothing else of the ship moves with them.
- Such a trigger reaches parts above and below the one it is for (code): a flap on a wing cannot have another of these three
  occasions than the wing. X4Kit says so. Landing and always mix with everything.
- **No ship of the game folds anything for travel drive or boost** (data), and the triggers are a fixed list without them (code).

Looked at and not offered: canopy (who opens it was not found), turret hatches (tied to a turret's slot), docking bay doors
(tied to a bay), `activate_cockpit` (4 Xenon ships only), `flaps_*` (nothing found that plays them), stances (the library is
empty in 9.00), and flames that follow the thrust (`scaling_range`: understood for XS ships, not verified for S to L).

**What is written**: a part `part_own_<object>` at the object's origin, its connection with the frames, its tracks in the ship's own
`.ani` beside the template's; for `travel` and `boost` also `md/x4kit_<ware>.xml`. Points below a moving object (a gun on a wing) go with
it. A ship can have 64 such parts, each up to 60 s one way. Collision stays as in flight.
The choices are in the notes of the import, so "Read again", "Change the import" and "Open in Blender" keep them; objects and
animations are found by their names. The page's 3D view plays exactly the way that is written ("Show it moving").

**Proven offline** (2026-12-24): each step of a clip moves the part where the model itself stands at that moment, with turned and
mirrored parents, other axes and scale, and through the written file (tests/test_ship.cpp); fuzz target `shipmoves`; the
Kestrel with two folding wings, a flap on one, a gun below the other, a ramp and a dish (`make_test_ship.py -- <folder> --moving`)
imports, `check` finds 0 errors, the editor shows it moving.

## In the editor

Ships area: "Import a ship" (also Start page "Your own ship", command "Import a ship"); below it the mod's imported
ships with "Read again" when the file changed and a pen to change the import. The page: file, name, description; "Built
like" with the template's picture and a picker of all 257; front, top, size switch and slider; the 3D view with the
model's own pictures, the template beside it or over it, every point as a coloured dot, a click chooses one and a gizmo
moves it (both sides together); the points listed by kind with "back to the template's place"; checks and notes in words.
"Add to my mod" renders the ship's picture from the view and imports in the background with progress, then opens the
ship's page. Checked in the background driver, 2026-12-21: import, page, My mod (one row), read again after the file
changed, removal from My mod without leftovers.

## Equipment the game picks itself

For ships and stations without a loadout of their own (X4.exe 9.00, generator `5060d0`; **code** unless marked). A macro's default
loadout is used as it is; only where a ship is built, a ware with the tag `allowloadoutoverride` gets a new one all the same
(`50aa80`).

- **How good and how much**: `<quantity>` and `<quality>` of the loadout, else its `level` and `variation`, else `<loadout>` in
  `libraries/parameters.xml` (0.5 and 0.3; `4c5c80`, `62fe90`). The shipyard's presets are 0, 0.1 (low), 0.5 (medium) and 1 (high) for
  both, without variation; about 1100 jobs have quantity 1, a quality from 0.3 to 0.99 and a variation from 0.4 to 0.6 (data).
- **What comes into question**: a ware with the tag `equipment` and a `<component ref>` (`8ee6d0`); that the faction may have
  (`9dd3e0`: no licence or no owner = everybody, else owners and holders of the licence, with `onlyownerbuild` owners only) and the
  shipyard can build (`435600`); that fits the slot by class and tags (`11fb30`); and of which one `<use>` matches (`8f9490`, `500e70`):
  `threshold` not above the quality, `factions` and `purposes` empty or naming the ship's. **Equipment without `<use>` is never
  picked**, only the player will use it. `<use>` on a ware without the tag `equipment` does nothing.
- **Which one** (`501410`): those with a `<use>` for the ship's purpose first, then the dearest by average price. With a probability of
  the root of the quality's variation the next price step is added, again and again; among these the choice is even. Quality has
  no other effect than to open thresholds, so "high" is the dearest piece that fits.
- **How many**: engines always, one type for all. A group of turrets or shields gets one type, with the probability
  c + (1 - c) · quantity (c: its `chance`, 0.9 without), and at least one piece. Single slots need a quantity above 0 or the tag
  `mandatory`. Mirrored slots get the same piece (`59bc40`); once a weapon is a launcher, the other `missile` slots get it, too. Each
  fitting software with 0.9.
- The group threshold (0.5) of `parameters.xml` is held against a constant 1 (`5112c0`): it always passes, and only 1 or more leaves the
  groups empty (`5060d0`).
- **Numbers** (all **code**; Q: the quantity with its variation, 0 to 1): a group has max(1, slots · Q, rounded) pieces. Drones: capacity · Q
  with Q from 0.2 on, cut off (`503570`), spread by the `<unit>` rules of `libraries/loadoutrules.xml`: one for each `important` rule, the rest by weight
  (`503000`). Deployables and countermeasures: storage · Q, cut off (`5045a0`, `5060d0`), countermeasures all of one type. Missiles: (storage + what
  the launchers hold themselves) · Q, cut off (`504a90`), one type for each type of launcher. Without variation each type gets its
  weighted share, at least 1; with it each is there with 0.9 and gets 0.8 to 1 of its share, which comes from a division of whole
  numbers, so that of several types each often gets 1 missile.

## In the game

Tried once (2026-12-26, X4 9.00, a ship imported onto a Terran corvette): the game crashed as it loaded the ship, on collision
shapes in 8.00's layout (formats/jcs.md). X4Kit writes 9.00's since 0.9.16, and with those the ship loads. The points below are still to be looked at.

To be seen only there, in this order (test mod: built from `scripts/ships/make_test_ship.py` + `ship import` on the
Argon Nova, see the report of 2026-12-21):

1. The Kestrel is on sale where the Nova is (same shipyards and owners), with its picture and name.
2. Bought, it appears, textured, the right way round (front forward), not mirrored, not inside out.
3. It flies; the engines' plumes and trails sit at the pods; weapons fire from the hull's front.
4. It docks at a station and on a carrier; the player can board it, sit and get out; the pilot NPC sits somewhere inside.
5. It collides with stations and ships at its hull, not at the Nova's; it can be shot.
6. The log (`x4kit-cli log`) has no complaint about its files, shapes or materials.
7. Moving parts of its own (a Kestrel made with `--moving`): in flight every part stands as built; the left wing folds as it nears a
   dock, stays folded there and opens after undocking; the dish turns without a jerk and the flap goes with the wing.
8. The right wing folds as the player's travel drive starts and opens as it ends, also when it is stopped at once; the ramp the
   same with boost; after loading a saved game, too. The gun below the wing goes with it.

## Open

- Own lights: dropped with the template's parts.
- Moving parts of one's own: collision does not move with them; ships flown by others do not play `travel` and `boost`.
- Paint: masks are 0, so faction paint does not touch an imported hull.
- Cockpit interiors: without `--keep-cockpit` (page: "Keep the template's cockpit") an S/M ship has the template's virtual
  cockpit only, its chair and airlock parts are dropped (as in the known-working Star Wars hulls); with it they stay
  (MODELS.md, "Bridges, cockpits, rooms"). **In game** (2026-12-29, 9.00) without it: the ship flies, shoots, docks and lets its pilot
  out, but not in again. With it both work (**game**); in a hull with no room there the pilot stuck fast and got in only from below.
  So the hull is drawn whole but is not solid (`-collision`, `-mesh`, `-hull`) in the box round the seat's parts and along the ladder
  (`cockpit_room`, `outside_boxes`), and the ladder's two points go with the cockpit (**offline**: nothing solid left there; not tried in the game).
- **Open:** from an imported ship a station is chosen in space only by its name, near; ships and gates can be clicked, and from a ship of the
  game the station, too (**game**, 2026-12-29). Not the hull in the pilot's way: most of the game's pilots sit inside their hull's convex
  shape as well, and the mesh leaves 74 of 77 directions ahead free (**offline**).
- The game's plan `x4ep1_gamestart_trade_playerfactory` has its modules about 1.1 km beside the station's middle, so its mark on the map
  and in space lies beside it (**data**, **game**).
- Hull subdivision into several parts with damage, wreck parts (`wreck=`): not written.
