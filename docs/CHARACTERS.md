# NPCs: own 3D models in the game, and changing the game's own

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21, Blender 5.3.

- Actor files written: **offline, proven**, byte for byte over all 602 (formats/xac.md).
- Actor to glTF and back (`x4kit-cli character --roundtrip`): **offline, proven**. 598 of 602 actors return with every
  triangle, positions within 0.0001 cm, the same texture coordinates, normals, weights and materials. The other four: one
  has no mesh, two Boron test heads have eyeballs that hang on no bone (an import leaves such meshes out and says so), one
  head has 14 triangle corners without any weight, which an import ties to the root.
- Face shapes in that round trip: **offline, proven**. All 5802 morph targets of the 158 actors that have some return by name,
  each point within 0.0009 cm.
- Names of other programs' shapes (`match_shapes`): **offline**, ARKit names tried on a game head whose shapes were renamed, seen
  in renders and in the preview; Oculus, VRM and VRoid names are **from memory**, not tried on real files. The parts of mixed
  movements (anger, fear, sounds) are judged by eye.
- Levels of detail: **offline**, looked at in renders with bent limbs (34702 / 22901 / 11796 / 9020 triangles).
- Exchanged parts and variants: **offline**, a unit test and the editor; the patches apply.
- Through Blender (import, export, X4Kit import): **offline**, one body: every triangle, positions within 0.0001 cm, weights
  exact, normals within 0.011; tangents are worked out anew, since Blender leaves them out unless told otherwise.
- glTF files written: Khronos' glTF Validator 2.0.0-dev.3.10 finds no errors or warnings in the three files tried; Blender
  shows them upright, textured, unmirrored.
- Moving a model of another rig into the game's pose: **offline**, looked at in renders: a full character with Mixamo names,
  T-pose, 25 % larger, longer arms, shorter legs, turned away and off centre came back as good as identical to the original.
- Bone names of Mixamo are tried on that model; Unreal's in a unit test; Rigify, VRM / VRoid, Reallusion and 3ds Max names are
  **from memory of those rigs**, not tried on real files.
- The editor's "NPCs" area: **working** (2026-12-21, background driver, dark and light, German and English): parts exchanged and
  taken back, an NPC duplicated, only a body, two groups and three replaced NPCs at once; before that a model with two unknown bones
  imported, its bones named, joined to a group and replacing a character, listed once in "My mod", read again after the file
  changed, renamed, and removed without a trace in the mod.
- The patches apply without errors (`x4kit-cli check`), and the merged game data names the new files.
- **Not tried in the running game**: everything. What to look at is listed under "In the game".

Code: `core/src/character.cpp` (macros, materials, export), `core/src/character_rig.cpp` (bones, pose, actor),
`core/src/character_shapes.cpp` (names of face shapes), `core/src/character_parts.cpp` (parts and variants),
`core/src/character_project.cpp` (the mod's files), `core/src/summary.cpp` (what "My mod" lists), `host/characters.*`, `frontend/src/characters/`,
`core/src/gltf.cpp`, `core/src/image.cpp`; tests `tests/test_character.cpp`; fuzz targets `gltf`, `character`, `image`, `xac`.

## How a character hangs together

```
libraries/characters.xml        who: id, tags, skills, owner -> group="argon.marine"
libraries/charactergroups.xml   group -> <select macro="..."/>, or another group
libraries/character_macros.xml  character_*_macro: component, name, race, gender, face and bone changes, models per slot
libraries/character_components.xml  <component>: size, bone root, bones for looking and holding, 100+ named animations (.xsm)
assets/characters/**.xac        a model per slot: skeleton + meshes + weights + material names (formats/xac.md)
libraries/material_library.xml  <collection><material shader="P1_character.fx">: textures and strengths
assets/characters/**.gz         the textures (formats/texture.md)
```

- `index/macros.xml` and `components.xml` route every name `character_*` to those two libraries, so a new macro with such a
  name needs **no index entry**.
- A macro's `<models>` has slots: `head`, `torso`, `props`, `props1` ..., rarely `hands`, `legs`, `tentacles`. A slot has one `ref`
  (a path without `.xac`) or `<select>`s the game picks from; `none` is nothing. `ref="other_macro"` on the macro takes over
  what it does not say itself (316 of 717 macros).
- Every model file brings its **own copy of the skeleton**. The copies agree in names, not in measures: the hand of one male
  Argon body is 15 cm higher than that of another.
- **The skeleton of the model in the slot `head` leads.** Only it is animated; every other model is attached and takes over the
  places of the bones with the same names. A bone without a namesake keeps its own place. Nothing compares the measures, and
  nothing is logged (`12a07d0`, `15c17a0`, `15c19c0`; **code**, X4.exe 9.00). So a body made on other measures than the head's
  deforms at the joints. Of the game's 1179 pairs of head and torso 1140 agree within 0.5 cm; the other 39, in 28 macros, differ
  by up to 7.8 cm (data).
- **No single body is the one the animations are for.** Each motion carries the measures it was made on, and the game fits it to
  the lengths of the character's head model; the angles stay (formats/xsm.md, "In the game"; **code**). The eight
  `anim_idle_a-a_argon_generic_0N` have exactly the measures of the `ch_ar_m_*` family (upper arm 22.9, forearm 21.1 cm),
  `anim_a_walking_ar_02` those of the women's heads `ch_ar_f_face_*`, `anim_a_walking_ar_01` those of `char_arg_m_dyn_blend_head`
  (30.4 / 28.8 cm; data). The best base for a male human of one's own is therefore a `ch_ar_m_*` skeleton. The height of the hips
  is **not** fitted: a body with other leg lengths floats or sinks by the difference.
- Humans, Teladi, Paranid and Split use 3ds Max's biped names (`Bip01 L UpperArm`); Teladi and Paranid have fewer fingers.
  Borons and robots have rigs of their own.
- **One model for the whole character goes into the slot `head`**: `character_story_twin1_macro`,
  `character_argon_female_pilot_01_macro` (`ch_ar_f_complete_swat`) and the Timelines robot do so. It fits that this slot's
  skeleton leads.
- Characters use `P1_character.fx` in all 427 materials: always a `normal_map`, 424 a `diffuse_map`, 416 a `smooth_map`, 264 a
  `metal_map`, 40 a `color_glow_map`. With a map the matching strength (`Smoothness`, `Metallness`) is a factor, usually 1.0.
- **Face shapes** are morph targets of the head, moved by three things, always by name: `<facemods>` (a face's own features:
  `mt_nose_size`, -1 to 1), the component's `<emotions>` and blink animations (`.xpm`: `emote_blink_ar_ma_01` moves
  `arm.emote_blink`), and speech (a target's phoneme bits). The names an animation asks for are spread over the heads of all
  macros of its component, so no single head has them all; female Split heads have none of theirs. Names a head lacks do no
  harm: 410 of 455 macros with `<facemods>` name some of them, 18 only such. A shape that `<facemods>` sets stays as it is:
  emotions and speech skip it from then on (`12a4960`, `15cc190`; **code**).
- `<bonemods>` scale bones ("Bip01 Head" by 0.9), evenly, in the rest pose of that one character (`12a4790`; **code**). Both
  eyes get their rest position times (1 + x, 1 + y, 1 + z) (`37aac0`, `12a4870`; **code**); that these are the x, y, z of `<eyepositions>` is a **guess**.

## The way

```
x4kit-cli character export character_argon_male_cau_base_01_macro -o body.glb     # optional: start from the game's body
  ... any 3D program: File > Export > glTF 2.0 (.glb) ...
x4kit-cli new my_mod --id my_mod
x4kit-cli character import hero.glb --project my_mod --as hero --dry-run          # which bone is which
x4kit-cli character import hero.glb --project my_mod --as hero --group argon.marine.male
x4kit-cli check my_mod
x4kit-cli pack my_mod out
```

"Open in Blender" does the first and last step by itself (MODELS.md, "Live with Blender"). The model needs an armature with weights. Names, pose, size, direction and position do not matter for a known rig. In
Blender: File > Import > glTF, work on the mesh or bind an own mesh to the armature, File > Export > glTF with the default
settings (not "Draco compression"). Shape keys come along by name (below); animations are not taken over.

## Import, step by step

1. **Skeleton.** The game actor behind `--like` (or `--skeleton`) gives its nodes with their bind pose. Trees without weights
   (hundreds of leftover mesh objects) are dropped, look-at targets stay.
2. **Bones** are matched in this order: `--bone`; the same name (case, blanks and signs do not count); a known rig's name; what
   lies between pelvis and neck is spread over the game's three spine bones, however many there are. What is left moves with
   the nearest matched bone above it, and is listed. Under a quarter matched is an error, not a guess.
3. **Pose.** When every weighted joint is within 1 mm of the game's, nothing moves. Else each bone gets a turn (its direction
   and, for pelvis, chest and hands, its side; from the parent outwards), the model's size (all bone lengths together) and a
   stretch along the bone to the game's length; the head keeps its shape. Vertices follow by their weights, so joints lie
   exactly on the game's and the parts between blend. Bones over 1.67 times longer or shorter are named.
4. **Vertices.** At most 4 weights each and 50 bones a submesh (more are cut into several), as in the game's files; original
   vertices, tangents (the file's, or worked out; seams of mirrored textures get a vertex for each side), a box per bone.
   A mesh without weights moves with the bone it hangs on.
5. **Face shapes.** What to make is told by the heads of every macro of the component (`character_face`), each sound of speech
   once. A shape under the game's own name is used as it is; others through one table, `match_shapes` in
   `core/src/character_shapes.cpp`: ARKit's 52, Oculus' visemes, VRM 0 and 1, VRoid. One game shape may add up several
   (`eyeBlinkLeft` + `eyeBlinkRight`), a minor part may be missing. What the game does not know is listed. A model without
   shapes whose head is nearly the game's (the middle distance both ways under 1.5 cm) gets an offer to keep the game's head
   (`--game-head`: what moves with the head is left out); shapes are never invented.
6. **Levels of detail.** Three more actors with 66, 34 and 26 % of the triangles (the middle of the game's 111 larger ones,
   formats/xac.md), from 2000 triangles on, by meshoptimizer. Only vertices of the full model are used, so weights, texture
   seams and shapes stay; edges between two materials do not move. `--no-lods` leaves them out. The game (9.00) never shows
   them (formats/xac.md, "Levels of detail"; **code**), so a character without them loses nothing.
7. **Materials.** One named like a game material (`collection.material`, as an export has it) uses that and writes no
   textures. Others become `<id>.<name>`: base colour (with its factor) to BC1, or BC3 with see-through parts; normal map to
   BC5, a flat one when there is none; roughness and metalness to a smoothness (1 - roughness) and a metalness map in BC4;
   emission to a glow map. Sides become powers of two, all mip levels, header fields as in the game's own files. A picture over
   256 pixels gets a `-small.gz` twin with a longer side of 256, as 2225 of the game's 2356 have (nothing was found in 9.00
   that draws it: formats/texture.md).
8. **Project.** Files under `assets/characters/<id>/`, addressed as `extensions/<mod id>/assets/...`; the three libraries are
   edited as merged documents and their patches written anew, as for every entity (ENTITIES.md). Before that, what an earlier
   import of the id did is taken back: replaced macros get the game's own parts again. `.x4kit/characters/<id>.json` in the
   project remembers the model's file and every choice, for reading it again; packing leaves dot folders out.

An NPC whose model variants of the project wear, or that some are based on, is not removed: they are named. Importing it again leaves them their looks.

Materials count as the game's own only when Egosoft made them: a name another mod defines is copied, not referred to.
`character remove <id>` (and "Remove from mod") takes out the files, the patches, the notes and the text of the name.

`--replace` swaps a macro's whole `<models>` and removes its `facemods`, `bonemods` and `eyepositions`, which are made for the
head that goes; macros built on it by `ref` should follow (research). `--body-only` replaces the torso alone and keeps the rest.
A list that changes in more than two places is patched as a whole (`<replace sel=".../models">`): one that names each old model
fails when another mod has exchanged one of them, which happened between two installed mods.

## Parts of the game's NPCs

```
x4kit-cli character character_argon_male_cau_pilot_01_macro --parts               # what it wears, and what fits
x4kit-cli character set character_argon_male_cau_pilot_01_macro props1=<model> torso=<model>,<model> --project my_mod
x4kit-cli character reset character_argon_male_cau_pilot_01_macro --project my_mod
x4kit-cli character duplicate character_argon_male_cau_pilot_01_macro --as my_pilot props2=<model> --group argon.marine.male --project my_mod
```

- **What fits** is told by the game's own macros of the same component (same bones, same animations), in three steps:
  *worn together* (with this very head or, for heads, hands and gear, this very body), *same people, untested* (same race and
  gender, but not with these parts), *others, untested*. Nothing else is offered. The numbers of `props` slots mean nothing;
  what a prop is (hair, beard, glasses, headwear, gear) is read from its file name.
- An installed mod that changes the game's macros changes the evidence, too: a pair it broke up counts as untested. The editor
  never offers another mod's models, and warns where an NPC already wears one.
- A macro that takes its models over by `ref` gets the whole list when one part changes, as the game's own variants have it.
- **A variant** (`duplicate`) is a macro of its own, `ref` to the original, with its own list, as the game writes
  `character_argon_male_cau_pilot_01_macro`. It replaces nobody; groups bring it into the game.

## In the editor

- **Side bar**: your own NPCs on top, then the game's by race. The game names few of them; the others are called by the
  words of their macro ("Pilot 1", "Everyday look 2"); A, B, C stand for the artists' cau, afr, asi. Station computers and
  Kha'ak have no page.
- **An NPC of the game**: 3D view; "Made of": a click on a part shows the person with it, parts are exchanged, added (the game
  picks one) or taken off, each offer seen on the whole person first and marked when untested; the groups the game picks it
  from. "Export" saves the body, or the part looked at, as `.glb`; "Duplicate" makes an NPC of your own of what is shown;
  "Use as a base" starts an import on its skeleton.
- **Import**: one page, previewed after every change without writing (`character.preview`: the fitted model with its own
  pictures, beside the game's NPC, with the triangles of every level and each face shape to try). Only bones that are not matched for sure are listed. A model without weights asks
  which bone carries it.
- **An imported NPC**: name, random or fixed names in the game, groups, replaced characters (Save, Undo as elsewhere);
  read again when the file is newer; change model or bones; remove.
- **My mod** and `x4kit-cli entity --changes` name it once, with what it replaces and joins (`x4::project_summary`). Groups and
  exchanged parts of the game's NPCs are listed by NPC.

Changed groups of the game are described by who joined or left. A change X4Kit cannot put so stays listed by its file.

## Compared with the X4 Character Converter

The add-on (v0.8.7, "DiCrash, Orion", no licence in the folder: read for facts, nothing copied) edits an imported game
actor inside Blender and exports it.

| | Add-on | X4Kit |
| --- | --- | --- |
| Programs | Blender 4.2+ with the add-on and all game files unpacked to a folder | any program that writes glTF; reads the game's catalogs |
| Own rig | bind the mesh to the game's armature and re-weight by hand | known rigs are matched and moved into the pose |
| Mirroring | turns the axes only: left and right change sides in Blender, pictures with text show reversed | z negated, left is left |
| Textures | finished DDS in the right format required | PNG/JPEG in the model are converted |
| Mod files | material library with a path placeholder to fill in; no macro | materials with paths, macro, replacements, groups |
| 50 bones a submesh | not looked after | kept |
| Original vertices | by equal weights only | by place and weights, as the game |
| Face shapes | kept and rebuilt | carried both ways, also from ARKit and VRM names |
| Levels of detail | none | three, as the game's |

## In the game

To be seen only there, in this order:

1. The character appears at all, animated, the right way out, not mirrored, feet on the floor.
2. Joints bend in the right places (elbows, knees, fingers) in standing, walking and sitting animations.
3. Textures: colours, normal map up/down, smoothness; `ALPHA8_SINGLE` for see-through materials.
4. The log has no complaint about missing face shapes, eyes or bones.
5. Blinking, talking and moods on a model with face shapes.
6. Many of them on one platform: the frame rate, since the game does not use the levels of detail.
7. Exchanged parts that the list calls untested: gaps at the neck and wrists, hair through hats.

`--group argon.marine.male` or `--replace` of a common macro shows it on any Argon station.

## Open

- What distance does to a character (`382b90`, `129fae0`, `380ef0`; **code**): the pose is worked out for every frame up to 20 m, then
  every 33 to 100 ms, rising up to 100 m, and every 100 ms beyond; from 150 m on it is not drawn. `blink01` plays by itself only
  under 8 m. The levels in the actor file are not used at any distance. Not watched in the game.
- `<facemods>` of an imported or changed NPC cannot be edited yet.
- A variant whose notes (`.x4kit/`) are lost stays in the mod, but is listed by its file.
- `extensions/<id>/` paths need the mod's folder to be named by its id. `pack` and `install` always name it so, whatever the
  project's own folder is called (`tests/test_project.cpp`). The game goes by the folder's name, never by the id
  (formats/extensions.md; **code**): a folder renamed by hand breaks the paths, a Workshop item (id `ws_<number>`) keeps its
  author's folder and works.
- A savegame without the mod (`save="0"`, as X4Kit writes it) loads. An NPC with a macro of the mod who stands somewhere is gone,
  and replaced characters of the game show the game's models again (`9ee8c0`, `8e2fe0`; **code**). Crew are kept as
  `<person macro=...>` (data): one whose macro is gone is left out without a word, and the next save forgets it for good; the others stay
  (`448be0`, `7b7dc0`, `6c9230`; **code**). What becomes of a station or ship that names such a person as its manager or pilot was not followed.
