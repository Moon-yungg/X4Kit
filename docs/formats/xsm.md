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
- How the game blends, retargets (`retargetanim="false"` exists, so it does by default) and extracts root motion: **not
  known**; only the running game shows it.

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
  are those of the 3ds Max scene at export, not the actor's bind pose (they differ in the legs of a walk).
- 1089 files give mirrored finger and toe tips (`*Nub`, scale -1) and scaled helpers (`te_body02`, x10): nothing visible
  hangs on them; X4Kit leaves them out of glTF and writes them as they are.
- `Bip01` carries the travel over the floor: the walk goes 1.31 m forward in its 1.1 s, a sitting down moves 43 cm down.
  The game's names `reposition="false"` and `<offset>` of components belong to that.
- Mixed animations (`mix="1"`, gestures like `anim_mix_nod_ar_01`) hold only the bones they move: one bone for a nod.
- Morph tracks are face shapes by their name in the head (`Ter_m_cau.mt_smile`, `arm.emote_blink`): heads differ in
  their names, and a motion moves only heads that have them. The game's `emote_blink_ar_ma_01` and most `*_ar_fe_01`
  emotions name shapes (`arm.*`, `arf.*`) that no head used by a character macro has now: they move nothing.
- Lip sync files name no shape: each track is a **sound** (phoneme set, one bit: 1 rest ... 2048), and moves every shape
  of the head whose phoneme mask shares the bit (`arm.phon_m_b_p_x`). Their keys are not on 30 frames a second.

## Into glTF and back

`clip_of`: rotations with x and y negated, positions with z negated, metres (a mirror along z on both sides, as for
actors), sign of each key chosen so that every program takes the short way. Keys go 1:1 into a LINEAR glTF animation;
face shapes as the mesh's `weights`, at the union of their key times. Back (`import_clip`): the game's own skeleton is
recognised by equal rest places and parents and taken key for key; any other rig is moved over (docs/ANIMATIONS.md).
