# XMF: geometry (and how components place it)

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21, `x4kit-cli mesh --check` (73 s).

- Writing: all 63 146 files read and written again **byte for byte** (`mesh --rewrite`, below "Writing"), 2026-12-21.

- Header, buffer descriptors, vertex elements, zlib buffers, material ranges: **offline**. All 63 146 `.xmf` files
  the game has parse, decompress (126 292 buffers, Adler-32 checked) and triangulate: 415 million vertices,
  337 million triangles, 6.75 GB read; no error, no note (no size that disagrees, no trailing byte).
- Normals and tangents as signed bytes in a D3DCOLOR (x = byte 2, y = byte 1, z = byte 0): **code** (`104bfe0` maps D3DCOLOR to B8G8R8A8_UNORM; the shader does v * 2 - 1). The
  Argon fighter canopy's normals are unit length within 0.35 % on average this way; with that order 7482 of 7482
  triangles agree with their normals, reading x from byte 0 instead only 2192 (5290 disagree).
- Left-handed (Direct3D) space, clockwise front faces, y up, z forward: **research, strong**. Mirrored (z negated) and
  written in file order, 99.9-100 % of faces wind counter-clockwise around their normals in every export checked
  (Argon fighter 70 744 of 70 774, Boron fighter, a character face, a muzzle flash, a debris hull); ships face +z.
- Placement of parts (`model`): connection offsets composed parent * child, `v' = q v q* + p`: **code** (`d1fb0`)
  (below: the inverse rotation visibly scatters the Terran protein paste station's hub parts; the standard one does
  not). Part LOD files by name: **offline** for the ships tried (Argon fighter 42 of 42 parts, Boron fighter 79 of 79).
- What is attached to a macro (`model`, "Connected macros" below): the macro's own connections: **offline**, all 1762
  on ship macros resolve. Joint placement by the `component`-tagged connection: **research, strong** (a room's window
  lands in the window of its platform, a launch tube in its hull opening). The game itself links the connection that the child
  `<macro connection=...>` names (**code**, `a28650`, `a24c90`); that is the same one for 3643 attachments, and most others have equal
  offsets. Where they differ, which one places the child is **open**: to be looked at in the game. Loadouts' slots and tags: **offline**; a
  group entry without a count is one piece (**code**: `5abd40` presets 1 to 1 before the entry is read).
- `culling_cw`, the byte after it, the "optimization" word, the bounding box: the game copies them from the file, and what builds the
  drawable mesh takes the primitive type and the two buffers' item counts, none of them (`fa5bb0`, `1033cb0`; **code**). The flags
  do not change the winding: a `culling_cw = 1` face mesh winds like the rest. The same goes for the smallest and largest value in
  the descriptors: copied, not used.

Sources: Egosoft's own XR Converters (X Rebirth era; the field names `culling_cw`, `right_hand`, "optimization"
follow its XMF importer as remembered, not re-read for this work), the forum threads "[Research/Tool] The
.XAC to .DAE Converter Project (and .xmf to .obj/.dae)" and "[Tool] .xmf/.xac <-> .dae converter", and
Cgettys/X4Converter on GitHub (Collada import/export). Every offset below was checked against the game's files with
`scripts/re/models/xmf_dump.py`; where a source and the data differ, the data won. Reader: `core/src/xmf.cpp` (and
`core/src/inflate.cpp`, the size-checked wrapper around zlib), tests `tests/test_mesh.cpp` (`xmf_*`, `inflate_*`).

## Layout

Little-endian; nothing is aligned. All numbers below are offsets in bytes.

### Header (0x40 bytes)

| Offset | Type | Field | Seen |
| --- | --- | --- | --- |
| 0x00 | char[4] | magic `XUMF` | always |
| 0x04 | u8 | version | 3 in every file; from 4 on the game reads bone names behind the materials, and in 0x36 counts and record sizes of bones and morph targets (**code**) |
| 0x05 | u8 | big-endian | 0 in every file (the game takes 1, too: **code**; the reader here refuses it) |
| 0x06 | u8 | descriptor offset (header size) | 0x40 |
| 0x07 | u8 | reserved | 0 |
| 0x08 | u8 | buffer count | 2 in every file |
| 0x09 | u8 | descriptor size | 0xBC (188) |
| 0x0A | u8 | material count | 0 to 11 |
| 0x0B | u8 | material size | 0x88 (136) |
| 0x0C | u8 | culling_cw | 1 in 4251 files (e.g. character faces), else 0 |
| 0x0D | u8 | right_hand | 0 in every file |
| 0x0E | u32 | vertex count | = the vertex buffer's items |
| 0x12 | u32 | index count | = the index buffer's items |
| 0x16 | u32 | primitive type (D3DPRIMITIVETYPE) | 4 (triangle list) in every file; the reader also takes 5 (strip) |
| 0x1A | u32 | "optimization" | 1 in 2388 of the `culling_cw = 1` files, else 0 |
| 0x1E | float[3] | bounding box centre | 0 in every file |
| 0x2A | float[3] | bounding box size | 0 in every file |
| 0x36 | 10 bytes | padding | |

### Buffer descriptor (0xBC bytes each, from the descriptor offset)

| Offset | Type | Field |
| --- | --- | --- |
| 0x00 | u32 | type: 0 for the vertex buffer, 30 for the index buffer (for a buffer without elements: the usage of its one value) |
| 0x04 | u32 | usage index |
| 0x08 | u32 | data offset, from the end of the material table |
| 0x0C | u32 | compressed: 1 = a zlib stream (RFC 1950), 0 = plain; 1 for all 126 292 buffers |
| 0x10 | u32 | unknown, 0 |
| 0x14 | u32 | format: 30 = 16-bit indices, 31 = 32-bit indices, 32 = vertices laid out by the element list; else a D3DDECLTYPE for a buffer of single values (2 = FLOAT3 positions of collision meshes, 16 = FLOAT16_4 for 8 area-light boxes) |
| 0x18 | u32 | stored size (the zlib stream's length) |
| 0x1C | u32 | item count |
| 0x20 | u32 | item size |
| 0x24 | u32 | sections: 1 in every file |
| 0x28 | double[2] | smallest and largest value in the buffer (data, 5998 files, no exception): of indices 0 and vertices - 1; of the positions of collision meshes over x, y and **-z** (the axes before the export); 0 and 0 for vertices laid out by the element list |
| 0x38 | u32 | element count (at most 16) |
| 0x3C | 16 x 8 | elements: `u32 D3DDECLTYPE, u8 D3DDECLUSAGE, u8 usage index, 2 pad`; unused slots `0xFFFFFFFF, 0` |

Elements have no offsets: each starts where the previous one ends, and together they fill the item size exactly in
every file. The decompressed size is item count x item size.

### Materials (0x88 bytes each, after the descriptors)

`u32 first index, u32 index count, char[128] name` (NUL-terminated, `library.material` as in
`libraries/material_library.xml`, e.g. `generic.generic_p1_hulltexture`). The ranges are triangle-list index ranges.
In 34 881 of the 34 883 files with materials they tile the index buffer in order; 2 Terran destroyed-gate files leave
a gap (e.g. `props_ter_gate_01_destroyed_data/detail_m_ring_01-lod0.xmf`: indices 103 854..103 998 belong to no
material); the reader puts uncovered triangles into an unnamed group. 28 263 files have no materials (all 28 072
collision meshes among them).

### Data

The buffers follow the material table at their data offsets, in descriptor order, and end exactly at the end of the
file.

## What the game files use

130 vertex layouts, every one a vertex buffer + an index buffer. The most common (counts of files):

| Files | Vertex elements (D3DDECLTYPE:usage) | Item | Indices |
| --- | --- | --- | --- |
| 28 072 | FLOAT3:POSITION (no element list, format 2): collision meshes `*-collision*.xmf` | 12 | 32-bit |
| 7 938 | FLOAT3:POSITION, D3DCOLOR:NORMAL, D3DCOLOR:TANGENT, FLOAT2:TEXCOORD0, D3DCOLOR:COLOR0 | 32 | 16-bit |
| 5 849 | ... the same + D3DCOLOR:COLOR1 | 36 | 16-bit |
| 4 573 | FLOAT3:POSITION, D3DCOLOR:NORMAL, D3DCOLOR:TANGENT, FLOAT2:TEXCOORD0 | 28 | 16-bit |
| 2 620 | ... + FLOAT2:TEXCOORD1, D3DCOLOR:COLOR0 | 40 | 16-bit |
| 859 | FLOAT16_4:POSITION (w = 0), D3DCOLOR:NORMAL, D3DCOLOR:TANGENT, FLOAT16_2:TEXCOORD0, D3DCOLOR:COLOR0 (character faces, in centimetres) | 24 | 16-bit |

Types seen: FLOAT2, FLOAT3, D3DCOLOR, FLOAT16_2, FLOAT16_4; up to four TEXCOORD and three COLOR sets. 23 more layouts use
32-bit indices for visible meshes (large parts, e.g. cut-scene stations). `mesh --check` prints the full list with an example
file each.

Decoding: FLOAT16 is IEEE half. D3DCOLOR normal/tangent: `c = byte / 127.5 - 1` per channel, x from byte 2, y from
byte 1, z from byte 0, w (byte 3 of the NORMAL: the sign of the binormal, cross(N, T) * sign(w), in the game's `common_vert.glsl`) 0 or 255. UV v runs down (Direct3D).

File names: a component's `<source geometry="...\ship_arg_s_fighter_01_data">` folder holds
`<part>-lod<N>.xmf` (35 073 files), `<part>-collision[N].xmf` (28 072), plus `.jcs` collision hulls and an `.ani`
beside the folder. One file in the game breaks the pattern (`assets/wares/ware_inventory_preciousring_data.xmf`).

What the game looks for there, for each part (`f51480`; **code**):

1. `<part>-lod0.xmf` to `-lod3.xmf`, none higher. It **counts** how many of the four there are and takes LODs 0 to count - 1. So **a gap
   breaks it**: with lod0 and lod2 it asks for lod0 and lod1.
2. `<part>-mesh.jcs` and `<part>-hull.jcs`; one without the other is logged.
3. `<part>-collision1.xmf`, and only without it `<part>-collision.xmf`.

A mesh that cannot be loaded is logged ("could not find a valid meshsource for mesh", `1032f10`). Another loaded LOD is drawn instead,
the coarser ones first for LOD 0 and 1 (`f52160`); without any, nothing is.

### Which LOD

By the **size on the screen**, not by distance (X4.exe 9.00; **code**). The rules are data: `<lodrules>` in
`libraries/renderparam_library.xml`, `<rule name range sizecontrib speed priority lodradius0..3>` with the connection tags it is for (reader
`f8bec0`; `lodradius` sets all four, without any 150, 50, 25, 5). Without a rule for its tags a connection takes `default_lodtag`; of two
the higher `priority` wins (`750090`). For each part (`fb3960`, `f8bb70`):

    r = scale of the projection · radius of the bounding sphere / max(1, distance) / F      [pixels, as on 1920 x 1080]
    F = f² - 2.5 f + 2, f the player's option `lodfactor`: 0 gives 2 (half the size), 0.5 gives 1, 1 gives 0.5 (double)

r from `lodradius0` on is LOD 0, from `lodradius1` on LOD 1, and so on; below `lodradius3` the part is **not drawn**. It never gets
coarser than the last LOD the part has, and fades in just above `lodradius3`. (The file's comment speaks of 1280 x 720; the
number in the code is that of 1920 x 1080.) The object as a whole gets a LOD by the same sum, which decides whether small parts
(`detail_*`) are looked at. `range` (3000 without),
`sizecontrib` (kept as 1 - value / 100) and `speed` (2) are stored (`f8bec0`), but the choice of a LOD does not read them (**code**).

| Tag (data) | lodradius0 to 3 |
| --- | --- |
| ship_xl, ship_l, ship_m, ship_s | 400 / 200 / 100 / 10, 300 / 150 / 35 / 7, 300 / 125 / 20 / 5, 300 / 100 / 10 / 3 |
| station modules | 200 / 100 / 35 / 5 |
| turret and engine, weapon | 100 / 50 / 20 / 10, 60 / 30 / 10 / 5 |
| detail_xs, _s, _m, _l, _xl | 500 (three times) / 400, 400 / 300, 300 / 200, 200 / 50, 25 / 20 |
| `npc_lodtag`: a whole person (xac.md) | 200 / 100 / 40 / 10 |

## Models: components to placed parts

`x4kit-cli model <macro|component>` (core/src/model.cpp):

- A macro names its `<component ref>`; `index/components.xml` names the component's file; the component's
  `<source geometry>` is the folder of its parts' files.
- Each `<connection>` with `<parts><part name>` places its parts by its `<offset>` (`<position x y z>`,
  `<quaternion qx qy qz qw>`, both optional). `parent="<part name>"` makes the offset relative to that part's
  connection, recursively (the Argon fighter's chair is a chain of 8 parts, its ladder 3). The game takes the numbers as they
  stand, and `<rotation yaw pitch roll>` in an `<offset>` wins over `<quaternion>` (`4846b0`, `49db30`, `49d880`; **code**).
- A `<part>` can have an `<offset>` and a `<pivot><offset>` of its own; how they join with the connection's and with an animation:
  [ani.md](ani.md), "Where the part stands".
- `<part ref="component.part">` takes the geometry from the other component's `<source geometry>` and that
  component's part of that name (thrusters, chairs, airlocks are such shared "xref" parts).
- The part's file is `<geometry>/<part>-lod<N>.xmf`. `<lods><lod index>` lists the LODs, but a part without `<lods>`
  can still have them: the Boron DLC's xref parts (`thruster_ship_s_02`, `interiors_bor_chair_01`) list none and ship
  `-lod0.xmf`; X4Kit therefore looks for the files by name, the wanted LOD or the nearest lower one.
- Parts named in `wreck="..."` are the destroyed variants and are not exported.

Rotation convention, evidence: `prod_ter_proteinpaste` (Terran DLC) chains algae parts with child offsets of
50-82 m under parents rotated by 60-120 degrees. Exported with `v' = q v q*` its hub is clean and 6-fold symmetric;
with the conjugate quaternion the same parts land scattered across the hub (back faces everywhere in the top view).
Searched for in all 8090 XML files (224 parent/child pairs with a rotated parent and an offset child); the airlock
door and landing gears tried first were inconclusive (symmetric shapes).

## Connected macros

`model` also takes what is attached to a macro (`--no-connected` leaves it out; in the core it is
`ModelOptions::connected`, off by default). Two sources:

1. **The macro's `<connections>`**: `<connection ref="con_cockpit"><macro ref="bridge_arg_l_01_macro"
   connection="con_cockpit"/>`: `ref` is a connection of the macro's component. On ships: bridge or cockpit, docks and
   docking bays, launch tubes, storage; almost never equipment (6 turrets, 4 shields, 1 engine in 360 ship macros).
   Recursive: a destroyer's dock area holds docking bays (2 levels deep in every L/XL ship).
2. **Equipment** (engines, weapons, turrets, shields) comes from a loadout:
   - `<properties><loadouts><loadout id="default">` in the ship macro: 112 of 360 ship macros (all 77
     `ship_xs`, 19 S, 9 M, 1 L, 6 XL; e.g. drones and the Kha'ak destroyer).
   - `libraries/loadouts.xml`: `<loadout id macro="...">`, 50 entries in the base game, 237 with the DLCs; used by name
     (`<loadout ref="par_corvette_elite"/>` in `libraries/ships.xml`, game starts, scenarios).
   - all other ships have **no fixed equipment**: `ships.xml` / `jobs.xml` give a quality range (`<loadout><level min
     max/>`) and the game picks at run time from the wares and the ship's slots. X4Kit does not imitate that: the slots
     stay empty and `model` says so (92 of the 133 L/XL ship macros).

   `model` uses the macro's own default, else the macro's first entry in `loadouts.xml` (a stand-in: some scenario's
   equipment, not a "standard" one); `--loadout <id>` picks another, `--loadout none` leaves the slots empty.

A loadout's `<macros>` entries name one slot (`path="../con_engine_01"`: the last segment is the ship component's
connection). `<groups>` entries (`<turrets macro group="group_mid_top" exact="2"/>`) name the `group` attribute shared by
several connections: they fill the group's free slots that offer every tag the item asks for, in file order, up to
`exact` (or `max`); without a count one. Tag rule, evidence: the item's connection tags (less `component`)
are contained in the slot's in 1724 of the 1728 single-slot entries; the 4 others are missile turrets on slots without
the `missile` tag. `<virtualmacros>` (thrusters) name no connection: a ship's visible thrusters are its own parts.

**Which connection of the equipment counts** (**code**, 9.00): the first one with the tag of its kind, `engine`, `weapon`, `turret` or
`shield` (missile launchers `weapon`, missile turrets `turret`). The defaults of each class look it up when they load (`54ffd0`,
`81e3f0`, `80d080`, `60b520`, `790ce0`, by filters like `TemplateConnectionFilterByIsEngineSlot`, whose flags come from the tags,
`889dd0`) and keep it at `+0x4c8`; without one the equipment fits nowhere (`2225d0`). The word `component` plays no part: it is taken
out of the tags as they are read (`881ed0`), on slots as well. 8.00 does the same (its exe: `84ccbf` takes the word out, `519167`,
`7effd6`, `7de79a`, `5cee8a`, `7667e1` look the joint up by the tag and keep it at `+0x4a0`, `4c1900` compares). So mods may leave it out: 90 of 94 engines, 58 of 127 turrets and 7
of 37 shields of the Star Wars mod do ("engine mc75 large").

**Joint.** The child's connection tagged `component` (never more than one) meets the parent's connection:
`child = slot * joint^-1`. The connection named by `connection="..."` counts only when the child has no tagged one.
Evidence:

- `ventureplatform_gen_cross_01_macro` attaches a room by `con_window`, which sits 16.7 m from the room's origin and is
  turned by 180 degrees. Placed so, the room's window ends at x = 94.4, behind the platform's glass at 97.5, and the room
  lies inside; without the joint's offset it reaches x = 107, out through the glass. The Paranid and Split bridges also
  come closest to their hulls this way.
- `ship_tfm_xl_carrier_01_a_macro` attaches launch tubes naming `Connection02`, a part's connection 13 m off, while the
  tube has a tagged `con_launchtube_01`. The hull plate at x = -583.4 is open from about y = 237 to 261; joined by the
  tagged connection the tube spans y 234 to 264 with its mouth at x = -585, by the named one y 247 to 277. The two
  differ in 58 placements of the game (launch tubes).

Left open by the data: 79 attachments on L/XL ships name a connection their component lacks
(`buildprocessorconnection`, for a macro without geometry); they are reported and skipped.

## Equipment slots

`x4kit-cli model <ship> --slots` lists them, `--equip <slot>=<macro>` fills one (core: `equipment_slots`,
`equipment_fits`, `ModelOptions::equip`). Status: rule **offline**, against every loadout of the game.

- A slot is a connection of the ship's component tagged `engine`, `weapon`, `turret` or `shield` (and not `part`); its
  size is the tag `extrasmall` ... `extralarge`. Equipment is a macro of class `engine`, `weapon`, `turret`,
  `shieldgenerator`, `missilelauncher`, `missileturret` or `bomblauncher` whose component has a connection tagged
  `component`; all 575 of them have exactly one.
- **Fit rule: every tag of that connection, less `component`, is among the slot's tags.** Kind, size (`small`), make
  (`standard`, `advanced` Boron and some Terran, `xenon`, `khaak`), `missile` / `mining` / `highpower`, `hittable` /
  `unhittable` turrets and a ship's own gun (`arg_destroyer_01`) all follow from this one rule. Tags only the slot has
  (`symmetry_left`, `platformcollision`) do not matter.
- Evidence (8.00, base and DLCs, 237 loadouts of `libraries/loadouts.xml` and the ships' own): 1696 of the 1700
  single-slot entries fit, and so do the 11 pieces ships attach through their own `<connections>`; 946 of 982 group
  entries find enough fitting slots. The exceptions: the 4 missile turrets of `flightschool_m_bomber` sit on turret
  slots without the tag `missile`; the 36 group entries belong to 4 story loadouts written for older ships
  (`story_mellerd_destroyer`, `story_alliancehubship`, `story_gate_arg_carrier`: all but one name groups the ship does
  not have; `story_paranid_buccaneer_flagship_carrier` and that one: a large turret in a group that has none). A loadout
  still places the 4 turrets; `--equip` refuses a misfit.
- The rule must not ask for an equal size: drone, police and missile engines carry no size tag (`engine standard`), and
  66 small ships have one of them in a slot `engine small standard` by default. So they "fit" every standard engine
  slot. No ware sells them: `--slots` marks them `*`, the editor leaves them out.
- Thrusters (`component small thruster`) have no slot: `<virtualmacros>` names them, `<component virtual="1"/>` marks
  them, none has a model. A ship's visible thrusters are its own parts.

## Parts the game does not show as solids

`x4kit-cli model` marks them `effect` or `never drawn`; exports keep them, the editor unticks them.

- **Drawn as light**: every material of the part has the blend mode `ADDITIVE`, `ADDITIVE_SINGLE`, `SCREEN` or
  `DISTORTION` in the material library (`libraries/material_library.xml` **and** `material_library_1.xml`, which holds
  the `p2...` materials most ships use), so it only brightens or bends what is behind it. In the component files: 2504 of
  14 386 parts with materials, among them all 215 parts named `*flame*` and 100 of the 116 named `*lightcone*` (the
  others mostly share the part with a lamp), thruster jets (`anim_thruster_*`), cockpit holograms, docking bay signs.
- The same rule per material group, for light inside a part with hull. Measured on the LOD 0 meshes of every ship and
  station module component: ships (360 macros, 278 components) 2309 of 13 884 groups are light, 268 of them inside
  mixed parts; modules (333 macros, 312 components) 854 of 5311, 333 inside mixed parts; 6.2 % and 0.7 % of the
  triangles. The groups in mixed parts are light cones, displays, signs, holograms and position lights (`p1_lightcone_soft`,
  `p1_terminal_displays_01`, `fx_p2_lightcones_01`, `masstraffic_lights_fx` ...), once a pool's water. Glass is not
  touched: canopies and windows are `ALPHA8...`; the only additive glass shader (`XU_tinted_glass.fx`) wears the flight
  mode trim inside cockpits, and no component loses its only glass.
- **Never drawn**: the connection is tagged `collisiononly` (3294 parts, `part_main_collision_box` ...) or
  `geometryinvisible` (127 parts: `bounding_box`, dummies, triggers), or the part is a
  trigger volume named `triggerpart_*` (an 80 x 35 x 90 m box on the Argon destroyer's docks) or `damagearea*` (behind
  engines), or a box against stray light named `*shadow_box*`, `*shadowcaster*`, `*shadowcatcher*` (18 of the 20 looked
  at are tinted pure magenta, 255 0 255, one nearly: nobody is meant to see them).
- `detail_xs_lookat_target` of engines, a 0.2 m cube 12 m behind them for the camera, sits on a connection with
  `hidden="true"`, as all 137 such parts do. That attribute alone is no rule: guns that unfold (`part_gun`) carry it too.

## Materials

The game ships its shaders as GLSL source (`shadergl/`, 575 files): `high_spec/<shader>.ogl` names the source and the
defaults, `shaders/p1/high/*.f` the code. Status: what is said here is **offline** (read there), and **checked by eye**
against the game's own pictures of eight ships and two modules (docs/EDITOR.md, "Models"). Reader: `core/src/material.cpp`.

- **Names**: a mesh names `collection.material`; `libraries/material_library.xml` and `material_library_1.xml` (both, the
  extensions' patches merged) give shader, blend mode and properties: 2789 materials. Property names ignore case. Texture
  paths have no extension or an old one: `.gz`, else `.dds`. Of the textures ships, modules and equipment use, 6 are missing.
- **UV**: `TEXCOORD0` as Direct3D reads it, v down the picture; nothing is flipped. The word on a character's sign and the
  Paranid platform numbers read the right way round.
- **Tint** (`COLOR0`): sRGB, multiplied onto the diffuse texture. The hull textures are shared trim sheets, nearly white
  on average; the tint carries the colour.
- **Masks** (`COLOR1`): red: where paint goes. Blue: how strongly `color_dirt_map` is multiplied in (P1 shaders). The P2
  surface shaders take alpha instead, to the power 2.2 and times the hollowness of the relief (1 - height, or 1 -
  diffuse where there is no `height_map`), and lay the dirt's colour over it; read as P1, painted hulls turn brown.
- **Detail** (`diffuse_detail_map`, tiled): red times the diffuse colour, green and blue overlay smoothness and metalness.
- **Smoothness, metalness** (`smooth_map`, `metal_map`, red): roughness = 1.01 - smoothness.
- **One-channel diffuse** (BC4, e.g. Xenon hulls): grey. Taken as red, a Xenon fighter is red; its picture is olive, the tint.
- **Normal maps**: red along +u, green along +v, so **down** the picture; blue is rebuilt. Three witnesses: the files'
  tangents point against u (99.9 % of triangles) and binormals along v, and the shader takes `-T * red + B * green`; and
  in 23 of 26 materials with a height map red and green follow its slopes in just this sense (1 has both reversed, a
  height map turned inside out, and 2 old asteroids have green up; correlation 0.23 to 0.98). Characters differ (xac.md).
- **Multimat** (`p1_multimat.fx`, `p2_multimat.fx`): no textures of its own; each vertex names a layer of a texture array
  (blue x 255) and gives smoothness (red) and metalness (green), in `COLOR1`, for P2 in `COLOR2`.
- **Blend modes**: `NONE` solid; `ALPHA1`, `ALPHA1NOG` cut out at an alpha of a half (decals); `ALPHA8...` glass, whose colour is
  `diffuse_map` times `diffuse_color`; `ADDITIVE`, `SCREEN` light; `P1_logo.fx` and `P1_idcode.fx`: see Marks.
- **Paint**: `libraries/themes.xml`, theme `painttheme_race_default`, gives a faction its paint mod, `libraries/paintmods.xml` the
  values. On masked places the shader scales brightness and saturation by 1 + value, turns the hue by that many degrees
  around the grey axis, and adds to metalness and smoothness. So a painted hull keeps its own tint underneath.
  Theme `painttheme_race_ship` lists what the game picks among for each ship. A paint's `pattern` is laid over the painted
  places from three sides by the position in the part, once every `scale` metres, blended by the normal to the power
  `sharpness`, times its colour (sRGB both). `U_pattern_class_scale` enlarges it by ship class; its values are not in the files.
- **Laid dirt** (`diffuse_paint_map`): by the third coordinates (`TEXCOORD2`), only on meshes that have them (15 to
  35 % of those with the common hull materials). P1: before the other dirt, dulls to 15 %; P2: after it, dulls fully.
- **Fine normals** (`normal_detail_map`, tiled): red and green add to the normal map's before the blue is rebuilt.
- **Light** (`complex_unlit.f`, `complex_unlit_uvdistort.f`, `simple_unlit.f`): `diffuse_map` times `diffuseStr`; `diffuse2_map` by the
  second coordinates, blended as `dblend1` says (2 add, 3 subtract, 4 screen, 5 overlay, 6 mean, else multiply); times tint
  and `color_emissive`; then brightness, contrast, saturation and hue (`base_*_shift`). `uvoffset_map` bends the coordinates, itself
  moving by `uvoffsetspeed_u/v` a second.
- **Moving coordinates**: `<part><uv_animations><uv_animation mapchannel="1"><uv_property name="u_offset"><key frame value>` in
  the component: channel 1 is the first set; also `v_offset`, `u_tile`, `v_tile`, `rotation_angle` (degrees); 4505 in 1280
  components. The connection's `<animation name="loop" start end>` gives the frames, 30 a second (the `.ani` beside it
  lasts 1.0 for 30 frames). The offset is **added** to the coordinates: so the pictures of 77 of 80 engine plumes run backwards,
  and only 3 (Kha'ak) forwards. The way `v_offset` runs is less sure: no plume uses it alone.
- **Marks**: a logo's picture is its owner's icon (`<icon active>` in factions.xml, `faction_argon_diffhq`; **research**: the
  player's icon alone also has `_normal` and `_glow`, the shader's three run-time textures). A ship's code: six quads, told apart by
  their tint's alpha (0, 38, 76, 114, 152, 191), each shifted to its glyph on a sheet of 8 x 8, columns first: A to Z, 0 to 9.

## To OBJ

`ObjWriter` (core/src/mesh.cpp): z negated for positions and normals (left-handed -> right-handed, which also turns
the clockwise front faces counter-clockwise with the index order kept), `v = 1 - v`, one OBJ object per part, one
`usemtl` per material range, degenerate triangles left out, an MTL with the materials' textures (docs/CLI.md, "Models").

| Export | Parts | Vertices | Triangles | Bounds (OBJ, metres) | Check |
| --- | --- | --- | --- | --- | --- |
| `ship_arg_s_fighter_01_a_macro` (base) | 42 of 42 | 119 010 | 70 866 | 35.7 x 7.0 x 15.1 | 0 bad refs, 100.0 % CCW |
| `ship_bor_s_fighter_01_a_macro` (ego_dlc_boron) | 79 of 79 | 151 258 | 191 966 | 26.1 x 13.0 x 54.5 (the hull `part_main` 16.8 x 4.4 x 29.5; a 25 m headlight cone part `anim_lightcone_01` sets the rest) | 0 bad refs, 99.9 % CCW |
| `prod_ter_proteinpaste` (ego_dlc_terran) | 69 of 69 | 355 682 | 202 662 | 1200 x 399 x 1200 | 0 bad refs, 99.9 % CCW, rendered: symmetric |

Checked with `scripts/re/models/obj_check.py` (counts, bounds, references, winding against the normals) and
`obj_render.py` (three orthographic views).

With what is attached (the fighter: 9 attachments; the destroyer: 15; both 0 bad refs, 100.0 % CCW, rendered):

| Export | Loadout | Parts | Triangles | Bounds |
| --- | --- | --- | --- | --- |
| `ship_arg_s_fighter_01_a_macro` | `flightschool_s_fighter_01` | 71 of 71 (42 own) | 113 808 | 35.7 x 7.0 x 25.4 (the engines' exhaust plumes reach 10 m back) |
| `ship_arg_l_destroyer_02_a_macro` | `flightschool_turret_shooting_target` | 296 of 296 (6 own) | 663 904 | 424.0 x 232.2 x 1050.3 (own parts: 424.0 x 228.0 x 916.9) |

## Writing

`write_xmf` (core/src/xmf.cpp) writes a file from its fields and its buffers' data; sizes, offsets and counts are worked out
anew. **Offline, proven** (2026-12-21, `x4kit-cli mesh --rewrite`, 120 s on 3/4 of the cores): all 63 146 files of the game
read and written again come out **byte for byte**. What it took:

- zlib at level 9 (`compress2`, `Z_BEST_COMPRESSION`, the zlib 1.3.2 X4Kit builds): the streams start `78 DA` and are the
  same bytes.
- The header's flags (`culling_cw`, "optimization"), the bounding box fields, the descriptors' unknown words and section
  count are kept as read.
- 238 older files (adverts of `assets/legacy`, among them) leave something else than `0xFFFFFFFF, 0` in unused element slots
  or non-zero padding after an element: the reader keeps such slot tables whole (`XmfBuffer::odd_slots`), the writer puts
  them back.

The ship import writes hulls in the layout of 5849 game files (position, normal, tangent, uv, tint, masks; 36 bytes) and
collision meshes as the game's (positions only, 32-bit indices); docs/SHIPS.md.

**Tangent frame**, `x4kit-cli mesh --check-frames`: in 99.45 % of 4.4 million triangles of the S ships the tangent points
against u, and in 91.4 % `cross(normal, tangent)` times the sign in the **normal's** fourth byte points along v (8.6 % the
other way: mirrored texture islands that share corners, research). The shader rebuilds the binormal exactly so
(`shadergl/shaders/common.vh`, `ReconstructTangentFrameFromColorSign`); the tangent's own fourth byte is not read there.

## Open

- Whether the game draws X4Kit's own hull files right: written like its own, not yet seen in the game (SHIPS.md).
