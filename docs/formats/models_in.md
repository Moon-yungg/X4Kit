# Models from other programs: glTF, FBX, OBJ; and of X4 itself

## Status

2026-12-21. Reader: `core/src/scene.cpp` (`x4/scene.h`); `x4kit-cli scene <file> [--clips]` shows what is read.

- `.glb` and `.gltf` (buffers and pictures as files beside it, `%20` and the like decoded): X4Kit's own reader
  (`core/src/gltf.cpp`, proven with the characters, CHARACTERS.md). Now also the second texture coordinates and the
  first vertex colours.
- `.fbx` (binary and ASCII, FBX 2006 / 6100 to 7700) and `.obj` with `.mtl`: **ufbx v0.25.0** (MIT or public domain, one C
  file), converted into the same scene. **Offline**: 912 of 932 files of ufbx's and Assimp's test corpora read through
  X4Kit, 0 crashes, the other 20 refused with a message; the same test ship as `.glb`, `.fbx` and `.obj` comes out with the
  same 926 triangles and the same size to the millimetre.
- FBX animation stacks, sampled 30 times a second into glTF-shaped clips (for the animation import, ANIMATIONS.md):
  **offline, read only**: a Blender rig's two stacks and Max's take come out with their lengths; that the game's skeleton
  moves right with them is not checked.

- `.xmf` and a component's `.xml` (or its macro's): `core/src/scene_x4.cpp`, see below. **Offline**: the Nova Vanguard imported from its
  XML has the size of the original and looks like it in the editor. Not flown in the game.

## Models of X4

The component XML holds places and names only; the geometry lies in the `.xmf` files of `<source geometry>`. They are looked for in the
mod the file lies in (its root: the folder with `content.xml`), beside the XML, then in the game.

- The finest level (`-lod0`) of every visible part, placed by its connections, x mirrored into glTF's space. Left out: collision, effects,
  shadows, additive materials, parts that belong to other components (named in the notes), the finer levels are made anew.
- Connections without parts become empty nodes, so points of the same name as the template's are placed by them.
- Materials: one of the game with a plain surface or glass shader stays the game's by name; others and those of the mod are copied as
  pictures (smoothness turned into roughness), and their see-through becomes solid. Tint and paint masks of the points come along.

## The scene

glTF's shape and space whatever the format: right-handed, y up, metres, counter-clockwise front faces, texture v down.
ufbx is asked for exactly that (`target_axes` right-handed y up, `target_unit_meters` 1, the change kept in the root and
folded into the top-level nodes), geometric transforms and pivots baked into the meshes. FBX and OBJ count texture v up:
`v' = 1 - v`. Per mesh instance one glTF mesh, one primitive per material; corners split where position, normal,
coordinates, colour or vertex differ. Skins: one joint per cluster, inverse bind = `geometry_to_bone * node_to_geometry`
(the geometry is placed in its node), up to 8 weights by size, normalised.

Materials from ufbx's PBR view of every FBX shading model and of MTL: base colour (times its factor), roughness,
metalness, normal, occlusion, emission (times its factor), opacity. glTF combines roughness and metalness in one picture
(green, blue); FBX and OBJ give one picture each (`GltfMaterial::roughness_image`, `metallic_image`). A layered texture
gives its first picture.

## Rules learned (CDKit's importer, its docs and these tests)

- **Pictures beside the model**: exporters leave texture paths out of OBJ and FBX, or write the path of another
  computer. A path that is not there is looked for by its file name below the model's folder (6 levels, 20 000 files);
  a material without pictures takes those whose name holds the material's name and a word for the slot (`basecolor`,
  `albedo`, `diffuse`, `normal`, `rough`, `metal`, `ao`, `emissive` ...), or, with one material, the model's name; a picture
  named after neither only when it is the single one beside a one-material model. Each such find is named in the notes.
- **Outside the model's folder** nothing is read unless the user allows it (`SceneOptions::allow_outside`, the editor's
  "Read the pictures the model names in other folders"); each refused file is named.
- **See-through**: Blender 2.7x writes `d 0` into every MTL: an opacity of exactly 0 alone does not make a material
  see-through, a value between or an opacity picture does.
- **Limits**: 2 GB a file, 4 million vertices and triangles, 256 MB a picture, 1 GB of pictures, animations of an hour and
  40 million sampled values; ufbx's memory grows with the input (64 MB + 64 x the file, at most 2 GB).
- Not taken over, and said so: FBX shape keys, NURBS, lights, cameras; points and lines.

## ufbx or Assimp

CDKit reads FBX and OBJ with Assimp 6.0.5 and two patches of its own. X4Kit decided by measuring both on the same files
(`scripts/re/models_in`, 2026-12-21; Assimp with CDKit's patches, its FBX, OBJ and glTF importers):

| | ufbx v0.25.0 | Assimp v6.0.5 + CDKit's patches |
| --- | --- | --- |
| ufbx's corpus (734 FBX without the fuzz cases) | 721 read | 497 read: 216 refused as "old format version" (FBX 6100 binary and ASCII, 5800, Blender 2.79's ASCII), 1 crash (stack overflow, `synthetic_id_collision`) |
| Assimp's corpus (69 FBX and OBJ) | 67 | 68 (`number_formats.obj`) |
| both read: same triangles and box | 409 same, 29 differ | |
| the 29 against the `.obj` the authoring tool exported beside it | right in every one that has such a reference | wrong pivots and geometric transforms (Maya pre/post rotation, Max geometry transforms): `maya_post_rotate_order`, `synthetic_geometric_transform`, `synthetic_pre_post_rotate` |
| fuzzing with AddressSanitizer, 12 x 100 s, byte mutations of both corpora | 0 crashes in about 110 000 runs, at most 0.45 s a file | a stack overflow every few hundred runs (30 in 4000-run batches), also from the corpus of files it reads: no recovery in-process |
| time over all files | 0.3 s | 0.6 s (ufbx's corpus), 0.3 s (its own) |
| build | one C file, 6 s | 24 s with three importers |

A stack overflow cannot be caught: one damaged file closes the editor. That and the FBX 6100 files (Blender 2.7x, older Max
and Maya exports, common in modding) decided it. CDKit's two patches fix Assimp's FBX root id and its ignored
"no animations" switch; ufbx needs neither. The traps CDKit describes for its glTF writer (weights cut to 4 without
normalising) do not apply: X4Kit writes glTF itself; ufbx's weights are taken up to 8 by size and normalised.
