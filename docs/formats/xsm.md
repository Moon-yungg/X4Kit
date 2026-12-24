# XSM / XPM: motions (EMotionFX)

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21.

- Reading and writing: **offline, proven**. `x4kit-cli motion check` reads every motion of the game and the DLCs and writes
  each again **byte for byte**: 1249 `.xsm` (95.8 MB; 1247 paths, two of them also in ego_dlc_terran), 102 `.xpm` (0.2 MB)
  and 72 175 lip sync `.xpm` (`voice-l044`, `voice-l049`; 165 MB), in 12.8 s. No difference is left to explain.
- Meaning of the tracks (local transform of a bone, same convention as the actor's node; morph weight over [min, max]):
  **offline, strong**. The motions' bind poses equal the actors' nodes value for value (`Bip01 Spine`, fingers, ...), a
  motion exported to glTF and shown on the game's actor walks, sits and smiles as the game's names say (editor, Blender
  5.3), and 1006 of 1037 used motions come back from glTF within 0.022 degrees and 0.01 cm (`motion check --roundtrip`;
  the other 31 are for kinds of character without a body or a face of their own here, or move shapes no head has).
- How the game blends, retargets, moves the character and plays lip sync: **code** (X4.exe 9.00, `scripts/re/exe/`; "In the
  game" below), not watched in the running game.

Names of chunks and fields: EMotionFX's own, checked against O3DE's public source (`Gems/EMotionFX/.../Importer/
MotionFileFormat.h`, `SharedFileFormatStructs.h`, `ChunkProcessors.cpp`; Apache-2.0 OR MIT), whose newer format keeps
the submotion and morph structures. No code of it is used. Reader and writer: `core/src/motion.cpp`; tests
`tests/test_motion.cpp`; fuzz targets `motion`, `animation`.

## Layout

Little-endian. Header 8 bytes: `"XSM "` or `"XPM "`, major 1, minor 0, big-endian flag (0), multiply order (1; 0 in
lip sync files and 4 old `.xpm`). Then chunks `int32 type, uint32 length, int32 version` with a body, as in `.xac`;
strings are `uint32 length` + bytes.

| Type | Name | Version | Body |
| --- | --- | --- | --- |
| 201 | XSM info | 2 | `float importance` (1), `float max error` (1e8), `uint32 fps` (30 in every file), 4 bytes exporter version and unset, 4 strings: source application, original file, export date, motion name |
| 101 | XPM info | 1 | the same without importance and max error |
| 202 | skeletal submotions | 1, 2 | `uint32 count`, then per bone: pose rotation, bind rotation, pose scale rotation, bind scale rotation (quaternions x y z w: v1 4 floats, v2 4 x int16 / 32767), pose position, pose scale, bind position, bind scale (3 floats each), `uint32` position, rotation, scale and scale-rotation key counts, `float max error`, name; keys: position `(float3, time)`, rotation `(quaternion, time)`, scale `(float3, time)`, scale rotation `(quaternion, time)` |
| 102 | morph submotions | 1 | `uint32 count`, per shape: `float pose weight, min, max`, `uint32 phoneme set`, `uint32 keys`, name, keys `(float time, uint16 value, 2 unset)`; weight = min + (max - min) value / 65535 |
| 100 | one morph submotion | 1 | the same for one shape without the count; lip sync files have one chunk per sound |
| 50 | motion events | 2 | 4 old `.xpm` (`ar_f_blink`, `ar_f_subtle-expression`): one event "blink"; kept as bytes |

16 old `.xsm` use version 1 (float quaternions), 1233 version 2.

**Declared lengths of track chunks are wrong.** The skeletal chunk declares more bytes than there are in every file
(by 32 per bone and by a multiple of 24 more in most), and 4 old morph chunks do so too: a walk that jumps by the length
derails. The reader therefore reads track chunks field by field and keeps the declared number as it is; for a motion
made by hand X4Kit declares what the exporter would count for its fixed part (as if it held full quaternions) and the
scale rotations at 20 bytes, which matches 146 game files exactly. The game cannot depend on the number either.

## What the tracks mean

- A bone's keys are its **local** transform, as the actor's node (`formats/xac.md`): the same quaternion convention, the
  same left-handed centimetres. A bone without keys holds its pose value. The pose is the first frame; the "bind" values
  are the rest of the skeleton the keys were made on, which need not be that of the actor who plays them (they differ in the
  legs of a walk). The game works with the difference ("In the game"), so they must be right.
- 1089 files give mirrored finger and toe tips (`*Nub`, scale -1) and scaled helpers (`te_body02`, x10): nothing visible
  hangs on them; X4Kit leaves them out of glTF and writes them as they are.
- `Bip01` carries the travel over the floor: the walk goes 1.31 m forward in its 1.1 s, a sitting down moves 43 cm down.
  What becomes of the travel is told by `reposition` and `<offset>` in the component ("In the game").
- Mixed animations (`mix="1"`, gestures like `anim_mix_nod_ar_01`) hold only the bones they move: one bone for a nod.
- Morph tracks are face shapes by their name in the head (`Ter_m_cau.mt_smile`, `arm.emote_blink`): heads differ in
  their names, and a motion moves only heads that have them. The game's `emote_blink_ar_ma_01` and most `*_ar_fe_01`
  emotions name shapes (`arm.*`, `arf.*`) that no head used by a character macro has now: they move nothing.
- Lip sync files name no shape: each track is a **sound** (phoneme set, one bit: 1 rest ... 2048), and moves every shape
  of the head whose phoneme mask shares the bit (`arm.phon_m_b_p_x`). A shape for several sounds takes the average of their
  tracks. Named tracks would play there, too ("In the game"). Their keys are not on 30 frames a second.

## In the game

**Code** (X4.exe 9.00) unless marked. "Rest" is the actor's bind pose.

- **Retargeting** (`15b9040`), on by default: position = the motion's + the actor's rest - the motion's bind; scale likewise;
  rotations are not touched. So the lengths are those of the character, the angles those of the file. The bone root keeps the
  motion's position (plus the actor file's retarget root offset on the up axis, 0 in all 601 actors: data), so its height is not
  adapted. With `retargetanim="false"` (102 in the merged components: data) the motion's numbers count as they are.
- **Bones without a track** keep the rest pose, or what the layers below gave (`15c1270`, `15b9040`). A bone with one takes
  position, rotation and scale from it.
- **Layers** (`15c0d70`, `15c0ec0`, `15c0f90`) go by priority, a new one above equal ones. One that is not mixed removes at full
  weight what is below it. A mixed one **overwrites** the bones it names, it is not added on top. An actor without the bone root
  plays no skeletal motion at all (`12a4c20`).
- **Travel** (`15cc8a0`, `15c5230`, `37b7d0`): with `reposition` true (the default) it stays in the pose, and `<offset>` moves the
  character afterwards (`initial="1"`: before the start). With `reposition="false"` (54: data) it is taken out of the pose and moves
  the character, on all three axes, but only while the character is an agent of the crowd that walks the room's navigation mesh
  (`37b7d0`, `55e1c0`, `1086af0`) and is an NPC or the player; else it counts as true. So on a seat, in a cockpit or in a room without
  such a mesh it moves nobody (**guess**, from that check). Walking plays the file at the wanted speed / the race's speed in
  `libraries/races.xml` (`6c2cf0`, `6be560`).
- **No inverse kinematics** in the retargeting: with other proportions feet slide and hands miss what they reach for (later steps were
  not followed).
- **Lip sync and faces** (`15cc190`, `1590010`): a shape **without** phonemes takes the track of its name, in a lip sync file as
  well. A shape **with** phonemes takes only sounds: the average of all tracks that share one with it and have keys, 0 when there
  is none. A shape that `<facemods>` sets is skipped. A lip sync file is `.xpm`, shapes only: nothing in it turns the head
  (`37c760`).
- `max error` reduces nothing: the threshold it is held against starts at -1. One flag that might turn it on was not followed.

## Into glTF and back

`clip_of`: rotations with x and y negated, positions with z negated, metres (a mirror along z on both sides, as for
actors), sign of each key chosen so that every program takes the short way. Keys go 1:1 into a LINEAR glTF animation;
face shapes as the mesh's `weights`, at the union of their key times. Back (`import_clip`): the game's own skeleton is
recognised by equal rest places and parents and taken key for key; any other rig is moved over (docs/ANIMATIONS.md).
