# Model importers compared: ufbx and Assimp

The evidence behind using ufbx (not Assimp, which CDKit uses) for FBX and OBJ: docs/formats/models_in.md.

| File | What |
| --- | --- |
| `CMakeLists.txt` | builds `ev-ufbx` and `ev-assimp` from `ev.cpp` against checkouts beside this folder (`../ufbx`, `../assimp`: copy the folder to a scratch place with ufbx v0.25.0 and Assimp v6.0.5 plus CDKit's two FBX patches there); `-DASAN=ON` for the fuzz runs |
| `ev.cpp` | `scan <list> [from]`: per file read or not, ms, triangles, materials, textures, bones, UV and colour sets, area and world box; `fuzz <list> <seconds> <seed> <keep>`: byte mutations as x4kit-fuzz makes them, the input at hand kept on disk |
| `scan.py` | both programs over both corpora (ufbx's `data/`, Assimp's `test/`), restarted after a crash: `*-on-*.tsv` |
| `cmp.py` | where both read a file: same triangles and box, and why one did not read it |
| `truth.py` | boxes against the `.obj` references exported by the authoring tools beside the FBX files |

Assimp needs `ASSIMP_BUILD_USE_CCACHE OFF` when an msys ccache is on the PATH, and its resource file left out (`rc` fails
through ccache). Run the Python with `python` (no `-I`: the scripts sit beside the data they read, all written here).
