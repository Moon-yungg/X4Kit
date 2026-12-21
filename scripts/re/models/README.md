# Model research scripts

Aids for docs/formats/xmf.md and docs/formats/xac.md. They read files extracted to a scratch folder
(`x4kit-cli extract <text> <scratch>`) or written by `x4kit-cli mesh/model -o`; never point them at the game folder.

| Script | What | Needs |
| --- | --- | --- |
| `xmf_dump.py <file.xmf> [--verts N] [--normals]` | header, buffer descriptors with their D3D9 vertex elements, materials, the first N decoded vertices; `--normals` compares candidate decodings of D3DCOLOR normals by how unit-length they come out | standard library (`python -I`) |
| `xac_chunks.py <file.xac>` | the chunk list (type, version, declared length) by declared lengths only; shows where a material's texture layers run past its chunk length (the walk derails right after the first material) | standard library |
| `xac_space.py <file.xac> ...` | where the left hand and the toes are, texture directions against normals (handedness), tangent signs, node boxes against the vertices weighted to them | numpy (run without `-I`) |
| `obj_check.py <file.obj>` | counts, bounds, references in range, non-finite values, and how many faces wind counter-clockwise around their stored normals (a mirrored export shows up as mostly clockwise) | standard library |
| `obj_render.py <file.obj> <out.png> [--size N]` | three orthographic views (top, side, front), flat shaded, back faces red: are parts where they belong | numpy, Pillow (run without `-I`) |

Findings and how they were reached are in the format docs; the scripts are kept so they can be rerun on a new game
version.
