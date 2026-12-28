# Collision shapes (*.jcs)

## Status

Games 8.00 and 9.00, 2026-12-26. Writer and reader: `core/src/collision.cpp` (`x4/collision.h`), through **Jolt
Physics 5.0.0** (MIT, pinned in `scripts/setup_deps.py`), whose files are 8.00's; 9.00's are made from them (`jcs_for`). Check:
`x4kit-cli mesh --check-shapes [text]` (all ship components: 9 s).

- **9.00 has another layout** ("The two layouts" below), same names, no mark: **proven in the running game** by a crash: an
  imported ship with 8.00's files, X4 9.00's dump stands in Jolt's `Shape::sRestoreFromBinaryState` with a shape type out of
  range, read from the wrong place. The same mod with nothing but these files in 9.00's layout loads: **seen in the game**.
- Over all of 9.00, **offline**: 22 568 hulls and 20 297 meshes built from the collision meshes are the game's bytes, and each
  file of the game goes to 8.00's layout and back unchanged. A few files are still in 8.00's layout, among them 20 of the Timelines DLC (start menu,
  one room, two landmarks): **data**: no `<part>` of the components with that geometry has their name, so the game never asks for them. They say
  nothing about old shapes being safe. `shapes` marks such leftovers of any mod (`ModShapes::unused`).
- **Which shapes the game opens**, for each `<part>` of a component:
  - its `name` and its `wreck="..."`, both in lower case: **code** (`884c50` takes the two and opens `-mesh` and `-hull` of each through
    `f52790`); **data**: 402 of the 403 `wreck` names under `assets/units` have a shape.
  - not of a part whose connection is tagged `nocollision`: **code** leaves such parts out where a body is put together (`c1760`; the flag is
    set in `889dd0`), and a user's log of a running game shows 0 of 840 opened. **Data**: 3324 of them have a shape all the same.
  - not under its own name for `<part ref="...">`: that log shows 0 of 33 opened. **Data**: none of the game's 3859 has one.

What follows was counted in 8.00.

- The files are Jolt's own `Shape::SaveWithChildren` streams: **offline, proven**: every `.jcs` of the ships reads with
  Jolt 5.0.0 (built with `JPH_USE_STD_VECTOR`, so array sizes are 64 bits) to its last byte and is written again byte for
  byte. Jolt 5.1 and later write 32-bit sizes and cannot read them; 4.x neither. X4.exe names `JPH::` and
  `XPhys::JoltFileStream` and lists Jolt among its licences.
- Which mesh each comes from, **offline**:
  - `<part>-hull.jcs`: the convex hull (`ConvexHullShapeSettings`, defaults) of the points of `<part>-collision.xmf`:
    3583 of 3924 single hulls the same bytes, 9 more but for up to 8 bytes of rounding (the game's build uses fast
    floating point: with `/fp:fast` the volumes agree to the last bit), 79 the same size with other bytes, 247 another
    size. 253 are compounds (type 7) of 2 to 60 hulls (every L and XL main hull, wings of some S), 25 boxes, 23 rotated.
  - `<part>-mesh.jcs`: a `MeshShape` with 4 triangles a leaf of `<part>-collision1.xmf` (LOD 1's places, welded) when it
    exists, else of `-collision.xmf`, with **the first two corners of every triangle swapped** (Jolt's front faces are
    counter-clockwise, the game's clockwise): in that order 1241 of 1360 S-ship meshes are the same bytes (in file order:
    none); of all 4218 ship meshes 3233 the same bytes, 394 more with the same triangles and box, 591 with another count.
    In 479 of those the game's has fewer triangles than the collision mesh (it drops some X4Kit keeps, by a rule not
    known); in 112 X4Kit drops a few more: Jolt 5.0.0 refuses triangles that collapse when packed, the game's files keep
    them, X4Kit leaves them out.
- `<part>-collision.xmf` is LOD 0's triangles with every place once (same index count), `-collision1.xmf` LOD 1's: seen on
  the Argon fighter's parts; X4Kit writes them so.
- Compounds: how Egosoft cuts a hull is not known (the pieces follow neither the separate parts of the mesh: 8 of 253 do,
  nor LODs). X4Kit cuts its own (x4/collision.h, `convex_pieces`).

## The two layouts

| | 8.00 | 9.00 |
| --- | --- | --- |
| length of every list (points, faces, planes, corners, a compound's children and tree, a mesh's tree), number of child shapes and of materials | 64 bits | 32 bits |
| head of a mesh's tree | box (24 bytes), root node (4), offset and scale of the corners (24) | a word more after the root: the bits the number of a triangle block takes, `bit_width(offset of the last block in words)` (holds for all 2247 meshes of the S ships) |
| offsets of nodes and blocks (low 28 bits, in words from the front) | | one more, for that word |
| first word of a triangle block: the way from it to the mesh's corners | bytes | words |

All else is the same (user data stays 64 bits). `jcs_layout` tells them apart by walking the whole file: every size has to fit and
the last byte has to be the last. Where a version between the two switched is not known; X4Kit takes 9.00 as the border.

What X4Kit does: an import writes the layout of the installed game. A build is for one version (the page asks when the mod has
such files, `pack --for`), its files are written so and the build's content.xml asks for that X4 (`<dependency version>`); the project
keeps its own. "Convert" in My mod and the check, or
`x4kit-cli shapes <dir> --for 9.00`, writes a project's files anew (mods made with X4Kit up to 0.9.15 hold 8.00's).

## What the game does without them

**Research** (strings and the code that uses them in X4.exe 8.00): the loader looks for `%s\%s-hull` and `-mesh` with the
extension `jcs`, logs "Missing collision hull shape file: %s" / "Missing collision mesh shape file: %s", and has its own
path that builds shapes from the collision mesh ("Error creating collision mesh shape for %s"). Two carriers of a released
total conversion ship no `.jcs`. The order in 9.00 (**code**): both `.jcs`, each only logged when missing, then `<part>-collision1.xmf`,
else `<part>-collision.xmf`. From the .xmf comes a mesh shape and ONE convex hull of all points, a box if that fails
(`c8a30`, **code**); with neither there is no shape. X4Kit writes both files.

## Reading is for trusted files only

Jolt believes the sizes in a stream. X4Kit reads `.jcs` only for checks over the game's own files and its own output
(`read_trusted_jcs`); it never gives Jolt one from a mod or a user. The walk through the layouts (`jcs_layout`, `jcs_for`) does
take a mod's files: it checks every size itself and is fuzzed (target `jcs`).
