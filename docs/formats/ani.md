# Part animations (*.ani)

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs, 2026-12-22. Reader and writer: `core/src/ani.cpp` (`x4/ani.h`). Check:
`x4kit-cli mesh --rewrite-ani [text]`; unit tests `tests/test_models.cpp`, fuzz target `ani`.

- **Offline, proven**: all 3264 files (26 141 tracks, 105 723 keys) read to their last byte and are written again byte for
  byte.
- **Offline, likely** (it makes the parts meet, nothing the game says): what the values mean, "Turns" below.
- **Not known**: the 24 control floats' exact use for curved keys; how the game treats a file X4Kit wrote.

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

Then the keys of all tracks in their order, 128 bytes each: float3 value, u32 x 3 interpolation per axis (1 holds, 2
straight, 5 curved), float time in seconds, 24 floats of handles, 4 bytes.

A track without keys is common (the still part of most turrets): the part stays where the component has it.

## Turns

Positions are added to the connection's `<offset>`. Rotations are radians about x, y, z. **(-pi, -pi, pi)** stands for no
turn. In the pose `turret_active` 25 parts turn about one axis alone; the sign is the opposite of the component's
quaternions: only then do the Terran turrets' arms rise and does the platform on the arm stay level. X4Kit reads
single-axis turns alone (`ani_pose`) and takes a turn about several axes for none.
