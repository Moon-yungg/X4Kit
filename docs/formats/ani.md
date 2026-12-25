# Part animations (*.ani)

## Status

Games 8.00 and 9.00, the 7 Egosoft DLCs, 2026-12-24. Reader and writer: `core/src/ani.cpp` (`x4/ani.h`). Check:
`x4kit-cli mesh --rewrite-ani [text]`; unit tests `tests/test_models.cpp`, fuzz target `ani`.

- **Offline, proven**: all 3417 files of 9.00 (27 508 tracks, 132 138 keys; 3264 in 8.00) read to their last byte and are written again byte for
  byte.
- **Code** (X4.exe 9.00): the keys' fields, how it goes from key to key, order and direction of the turns, how a part's place
  is put together from its key and the offsets.
- Written for ships: X4Kit makes tracks from a glTF or FBX animation or from two poses (`core/src/own_motion.cpp`, SHIPS.md "Moving parts
  of your own"), read back to the same poses in `tests/test_ship.cpp`.
- Changed for ships of the game (`core/src/ship_motion.cpp`, SHIPS.md "Movements of the game's ships").
- **Not known**: how the game treats a file X4Kit wrote; whether the duration here or the component's frames end a state. In the game's
  files the duration equals the frames or is one frame more. Copied to the animation by `1161a20`.

## Layout

One file per component, beside its geometry folder: `<source geometry>.ani`, so `..._data.ani`. Little endian.

| Bytes | What |
| --- | --- |
| 0 | u32 number of tracks |
| 4 | u32 where the keys start: 16 + 160 x tracks |
| 8, 12 | u32 1, u32 0 |

Per track 160 bytes:

| Offset | What |
| --- | --- |
| 0 | char[64] part, 0-terminated (bytes behind the 0 may hold rests) |
| 64 | char[64] animation, the name the connection's `<animation>` has (`turret_active`, `gun_firing`) |
| 128 | u32 x 5 number of keys: position, rotation, scale, and two more for the scale's axes |
| 148 | float duration in seconds |
| 152 | u32 0, u32 0 |

Then the keys of all tracks in their order, 128 bytes each (`11616f0`; the game compares part and animation without regard to case):

| Offset | What |
| --- | --- |
| 0 | float3 value |
| 12 | u32 x 3 interpolation from this key to the next, per axis: 1 holds, 2 straight, 5 handles, 6 smooth through the neighbours, 7 tension (seen in 9.00: 1, 2, 5, and 7 on 12 axes) |
| 24 | float time in seconds |
| 28, 44, 60 | per axis float4: time and value of the handle after the key, time and value of the one before it |
| 76 | float x 5 for kind 7, tension (76), continuity (80), bias (84), ease to (88), ease from (92); a segment uses 92 of its first key and 88 of its second (`11603a0`, `115eef0`; 0 in every file) |
| 96 | u32 flag, 100 and 112 float3 tangents (0 in every file) |
| 124 | u32: 1 = the next key belongs to this one, a second value for the way out (0 in every file) |

**Between two keys** (`115fee0`), s = (time - t0) / (t1 - t0): straight is v0 + (v1 - v0) s. Kind 5 is the cubic
(1-s)³ v0 + 3 (1-s)² s h0 + 3 (1-s) s² h1 + s³ v1 with h0 the value of the handle after the first key and h1 of the one before the
second. The handles' times are not used: in the game's files they stand at a third, where it makes no difference. Before the
first and after the last key the end values hold.

A track without keys is common (the still part of most turrets): the part stays where the component has it.

## Turns

Rotations are radians about x, y, z. The game (`1160da0`; **code**) turns
**round x first, then z, then y**; x and z go the other way round than a component's quaternion, y the same way. As quaternions:
q = q_y(y) · q_z(-z) · q_x(-x). It fits what the files show: with -x the Terran turrets' arms rise and the platform on the
arm stays level, and (-pi, -pi, pi), which the files write for no turn, comes out as none. `ani_pose` does the same.
On a straight segment a first key at exactly 2 pi or -2 pi counts as 0 when the second differs from it (`115fee0`; **code**).

## Where the part stands

A key is scale, then turn, then position, one matrix, and the connection's `<offset>` is applied to the whole of it (`1160da0`,
`74c890`, `746910`; **code**): place = parent · offset · key, so the offset **turns the key's position, too**:
position = offset position + offset turn · key position. X4Kit does the same. It matters for 244 of 1638 moving tracks
sampled (74 parts in 30 components; data), e.g. `part_barrel` of `turret_bor_m_laser_01_mk1`.

A `<part>` can have an `<offset>` and a `<pivot><offset>` of its own (`8806d0`, `889dd0`; **code**), which X4Kit applies as well. The pivot comes
first: mesh, pivot, the part's offset or the key, the connection's offset. That order is read from long matrix sums and not
proven by a picture; that a key replaces the part's own offset (so X4Kit does it) is less sure still. Of 7685 parts sampled 226 have an offset that
is not zero (`turret_arg_m_shotgun_01_mk1`, `ship_arg_m_trans_container_01`, rooms, bridges) and 109 a pivot, 94 of them of more
than 10 cm (data).

## Which animation plays

The connection's `<animations>` cuts one row of frames, 30 to the second, into animations; a track's duration is
(end - start) / 30 (data). The first one listed is the state the part begins in (**code**, `1169300`). How one follows another is
`libraries/animation_sequences.xml`; what sets them off on a ship is in SHIPS.md, "Moving parts of your own". X4Kit writes the
layout the game's landing gears have: at rest 1-2, there, moved (two frames), back.
