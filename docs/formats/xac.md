# XAC: character actors (EMotionFX)

## Status

Game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21.

- Reading and writing: **offline, proven**. `x4kit-cli character --check` reads all 602 `.xac` files (601 of the game and
  the DLCs, 1 of the installed mod; 4 more catalog entries are 0-byte deletions) and writes each again **byte for byte**,
  and so the 317 LOD actors inside 106 of them. No difference is left to explain.
- Skin weights, node tree, rigid meshes: **offline, proven** by geometry (node boxes, below) and by a trip through glTF
  and back (`character --roundtrip`, docs/CHARACTERS.md).
- Left-handed space: **offline, strong** (three independent observations, below). An earlier version of this page called it
  right-handed because the corners of a triangle run counter-clockwise around its normal; that holds for the numbers in
  either space and says nothing about which one it is.
- Names of chunks and layers: EMotionFX's own, checked against O3DE's public source (`ActorFileFormat.h`, `Mesh.h`; Apache-2.0
  OR MIT), whose newer format keeps the morph target, node and info structures. Morph targets: **offline, strong** (deltas, below).
- That the game loads what the writer makes from **changed** data: not tried in the game.

Sources: the layout first followed `xac_format.py` of the X4 Character Converter (Nexus Mods, X4 mod 2152, v0.8.7), read as
a reference for facts only (it has no licence; none of its code is used). Reader and writer: `core/src/xac.cpp`; tests
`tests/test_mesh.cpp` (`xac_*`), `tests/test_character.cpp`; measurements `scripts/re/models/xac_space.py`.

## Layout

Little-endian. Header 8 bytes: `"XAC "`, major 1, minor 0, big-endian flag (0 in every file), multiply order (1).
Then chunks until the end of the file, each `int32 type, uint32 length, int32 version` and a body. Strings are
`uint32 length` + bytes (no terminator).

| Type | Name | Version seen | Body |
| --- | --- | --- | --- |
| 7 | info | 2 | `uint32 repositioning mask` (1), `int32 repositioning node` (-1), 2 bytes exporter version (3.28), 2 unset, `float retarget root offset` (0 in all 601), then 4 strings: source application, original file, export date, actor name |
| 11 | nodes | 1 | `uint32 count`, `uint32 root count`, per node: rotation quaternion (x y z w), scale rotation (16), position (12), scale (12), shear (12, always -1), 2 x uint32 level masks (below), `int32 parent` (-1 at a root; parents always come first), `uint32 children`, `uint32 flags` (1: counts for the bounds), 64 node box (below), `float importance` (1), name |
| 13 | material totals | 1 | `int32 total`, 8 bytes (standard / fx counts) |
| 3 | material | 2 | ambient, diffuse, specular, emissive (4 floats each), shine, shine strength, opacity, IOR, `uint8 double sided, wireframe, transparency` ('F'), `uint8 layers`, name; then per layer 6 floats (amount, u/v offset, u/v tiling, rotation), `uint16` index of this material, `uint8 map type` (2 diffuse, 4 opacity), `uint8 blend`, texture name |
| 1 | mesh | 1 | `uint32 node, original vertices, vertices, indices, submeshes, layers`, `uint8 collision`, 3 pad; per layer `uint32 type, size per vertex`, `uint8 deforms, is scale`, 2 unset + vertices x size bytes; per submesh `uint32 indices, vertices, material, bones`, indices (uint32, relative to the submesh's first vertex), bone ids |
| 2 | skin | 3 | `uint32 node, local bones, influences`, `uint8 collision`, 3 pad; influences (`float weight, uint16 node, 2 pad`); then per original vertex of the mesh `(uint32 first, uint32 count)` |
| 12 | morph targets | 1 | `uint32 count, LOD`; per target `float min, max`, `uint32 LOD, deforms, transforms, phonemes`, name; a deform is `uint32 node`, `float min, max`, `uint32 vertices`, 3 x uint16 position delta over [min, max], 3 x uint8 normal, 3 x uint8 tangent delta, uint32 original vertex; a transform `uint32 node`, rotation, scale rotation, position, scale (60 bytes) |
| 8 | level of detail | 1 | `uint32 level` (1 to 3), `uint32 size`, a **whole actor file** of that size with the simpler meshes |

Every file has the chunks in the order 7, 11, 13, 3, 1, 2, 12, 8. "Unset" bytes hold leftovers of the exporter's memory; the
reader keeps them. 495 of the 601 game files have no level of detail, so one is not required.

**The material chunk's length leaves out its texture layers.** Every material chunk declares only the bytes up to
its name; the layers follow outside it. A walk that jumps by `length` derails right after the first material
(`scripts/re/models/xac_chunks.py` shows it: the next "chunk" reads type 1065353216, the float 1.0). The reader
therefore reads known chunks field by field and uses `length` only to skip unknown ones and to resync when a known
chunk reads short.

Vertex layers by type: 0 position (float3), 1 normal (float3), 2 tangent (float4), 3 UV (float2, several layers), 4 32-bit
colour, 5 original vertex (uint32), 6 128-bit colour. 1501 of about 1600 meshes have exactly 5, 0, 1, 3, 2 in this order.
A mesh's vertices are the submeshes' vertices back to back; triangles are the submeshes' indices plus each submesh's start.

- **Info**: the game does not use the repositioning mask and node. After loading it takes the root with the most descendants itself
  (`12a0c40`, `159a670`; **code**, X4.exe 9.00).
- **Level masks** of a node: bit n says that the bone takes part at level n (`15a9470`; **code**). 90333 nodes have all bits set in
  both words, 4176 have not: (1, 1), (1, all), (7, 7), (1, 7), (3, 7), (3, 3); bit 0 is always set (data). The second is tested
  against the motion level of the character, which is 0 and was never seen written, so only bit 0 matters (`15b9040`, `1593ab0`;
  **code**). Bit 0 of the first says whether the bone is switched on at all
  when a character is made (`1593ab0`; **code**): the level of the skeleton (EMotionFX's name for it: **guess**).
- **Importance** of a node reduces nothing: the threshold it is held against starts at -1 (**code**).
- **Original vertex**: a vertex split at a UV seam or hard edge is one to the skin and to morph targets. The ids are the
  distinct positions of the mesh; the skin's range table has one entry for each.
- **Weights**: at most 4 per vertex in every file; they sum to 1 in all but 7 of 601. A skin finds its mesh by node and collision flag.
- **Morph targets**: `position = min + v / 65535 * (max - min)` in cm; `normal` and `tangent` changes are `(byte - 125.5) / 127.5`
  per axis (fitted on 18000 strong deltas of six heads: the changed normals have length 1 within 0.002; zero is written as 125 or
  126). The vertex numbers are those of the mesh's vertices, **not** the original ones: both sides of a UV seam are listed,
  rising. Points that move less than 0.001 cm are left out. Every target moves one mesh and no node. Range 0 to 1 for
  expressions and sounds, -1 to 1 for the sliders of `<facemods>`; 0 to 0 for three leftover mask shapes. The phoneme word is a bit
  set (2 m, 4 aa, 8 ih, 16 aw, 32 n, 64 iy, 128 uw, 256 f, 512 l, 1024 w, 2048 r). 158 files have targets, 4 to 93 each.
- **Levels of detail**: 116 files counted here (three per file, one has two), nearly all bodies; heads have none but the twins',
  whose levels keep all 17 targets. Each level has the full skeleton and the same meshes. Share of the triangles, middle
  half of the 111 files over 500: level 1 37 to 68 % (median 62), level 2 28 to 38 % (34), level 3 22 to 29 % (27); many files repeat
  level 2 as level 3. No distance is stored. **The game (9.00) never shows levels 1 to 3**: when a character is made, the meshes of
  one level are taken, the smaller of the last level and a global number that is 0 and that nothing in the exe writes (`12a1190`;
  **code**). It does work out a level for the whole person by the size on the screen (`382b90`, rule `npc_lodtag`; xmf.md, "Which
  LOD"), which body parts and tools take over, but there are no other meshes of the actor to change to.
- **At most 50 bones in a submesh**: 45 submeshes have exactly 50, none has more, and large bodies are cut into several
  submeshes of one material for it. X4Kit's import keeps to it. (The list names the node indices its vertices use.) The game does
  **not check** this, nor the 4 weights a vertex: more of either overruns its memory (`12a1190`, `12a41e0`; **code**). It has room
  for 16 submeshes a mesh (the files have at most 4: data) and takes files under 4 GB.
- **Rigid meshes**: a skinned mesh's vertices are in the actor's space; a mesh **without** a skin has them in its node's
  space (eyeballs around the origin with the node at the eye, a jetpack under `Bip01 Spine2`); 17 actors mix both.

## Space

Left-handed, y up, centimetres; the character faces **-z** and its left hand is at **+x**. Evidence:

1. `Bip01 L Hand` lies at x = +43 and the toes at a smaller z than the heel in every body looked at. Facing -z with y up,
   the left side is at -x in a right-handed space and at +x in a left-handed one.
2. Texture directions: dP/du x dP/dv points along the normal for 95 to 100 % of the triangles outside mirrored pieces. With
   v running down the picture, a picture seen the right way round needs that in a left-handed space.
3. Exported with z negated, a Stormtrooper has its knee plate on the left leg and a crew overall its pocket on the left.

So OBJ and glTF need z negated **and** the corners of each triangle turned round (`xac_mesh_right_handed`). XMF is left-handed,
too, but its corners run the other way round, so there the negated z does both.

## Tangents

T runs along +u (mean cosine 0.96 to 0.99) and `w * cross(N, T)` along +v, down the picture. Normal maps: the BC5 ones
(`*_normal`) have green pointing **up** the picture in 33 of 35 looked at (a height field has no curl; the sign that gives less
of it is the right one), as in glTF, so they pass unchanged in both directions. The older BC1 `*_bump` maps are mixed.

## Node boxes

The node's 64 bytes are a box around the vertices weighted to it, in the node's axes: rows 1 to 3 are the box's axes with the
half size as 4th value, row 4 is the centre. Measured against the vertices the difference is below 0.0001 cm in untouched
files, and larger where the mesh was edited after the box was made. A half size of -3.4e38 means no box.

## To OBJ

`x4kit-cli mesh <file.xac> -o out.obj`: one OBJ object per mesh (named after its node), one `usemtl` per submesh (material
name), right-handed as described under "Space", rigid meshes placed by their node, the first UV layer with `v = 1 - v`.
Collision meshes only with `--collision`. For a skeleton, weights and textures use `character export` (docs/CHARACTERS.md).

## Open

- Whether the unused levels of detail stay in memory.
- What the first level mask of a node is for.

Where the bones of a moving character stand (actor, motion or both) is in formats/xsm.md, "In the game"; which of its models leads,
in docs/CHARACTERS.md.
