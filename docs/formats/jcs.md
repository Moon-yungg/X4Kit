# Collision shapes (*.jcs)

## Status

Game 8.00 (version.dat 800), 2026-12-21. Writer and reader: `core/src/collision.cpp` (`x4/collision.h`), through **Jolt
Physics 5.0.0** (MIT, pinned in `scripts/setup_deps.py`). Check: `x4kit-cli mesh --check-shapes [text]` (all ship
components: 9 s).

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

## What the game does without them

**Research** (strings and the code that uses them in X4.exe 8.00): the loader looks for `%s\%s-hull` and `-mesh` with the
extension `jcs`, logs "Missing collision hull shape file: %s" / "Missing collision mesh shape file: %s", and has its own
path that builds shapes from the collision mesh ("Error creating collision mesh shape for %s"). Two carriers of a released
total conversion ship no `.jcs`. The order in 9.00 (**code**): both `.jcs`, each only logged when missing, then `<part>-collision1.xmf`,
else `<part>-collision.xmf`. Whether that fallback works in the running game is not tried; X4Kit writes both files.

## Reading is for trusted files only

Jolt believes the sizes in a stream. X4Kit reads `.jcs` only for checks over the game's own files and its own output
(`read_trusted_jcs`); it never reads one from a mod or a user. No fuzz target for that reason.
