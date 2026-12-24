# Catalogs (.cat / .dat)

## Status

- Parsing: **offline**. All 30 catalogs of the game (01-09) and the DLCs (`ext_01`-`ext_03`) parse; 499 639 entries
  before deletions (game version 800, 2026-12-20).
- 0-byte deletions, which catalogs are read and in what order: **code** (X4.exe 9.00, `scripts/re/exe/`).
- md5 = MD5 of the body: **offline** (sampled entries of `08.cat` match). Writing: `x4::write_catalog`, read back by
  the reader and by `verify --ext-dir` on a packed project.
- Not done: md5 check of bodies while reading, signature catalogs (`*_sig.cat/.dat`).

## Format

A catalog is two files with the same stem. The `.cat` is UTF-8 text, one entry per line:

```
<path> <size> <mtime> <md5>
```

- `path` may contain spaces (`assets/some dir/a file.xml`), so the three last space-separated fields are split off from
  the right. Paths use `/`; the game treats them case-insensitively (the Star Wars mod writes `WeaponSystems`).
- `size` in bytes, `mtime` unix seconds, `md5` 32 hex digits of the body.
- The `.dat` holds the bodies back to back in catalog order: an entry's offset is the sum of the sizes before it. There
  is no header and no compression in the catalog layer (some bodies are gzip files themselves: `.gz` textures).

Hostile-input rules in `core/src/catalog.cpp`: every size is checked against what is left of the `.dat`, a malformed
line throws `x4::Error` naming the line.

## Which catalogs

- Game folder: `01.cat` ... `09.cat`, loaded in number order, a later one wins for the same path.
- Extension folder: `ext_NN.cat` (the extension's files) and `subst_NN.cat` (substitutes for base files), see
  [extensions.md](extensions.md).
- An extension's catalogs, in this order: `subst_01`, `subst_02` ..., `subst_v900`, `ext_01`, `ext_02` ..., `ext_v900`. The count stops
  at the first number that is missing. After each NN come its `ext_NN_diff_vXXX.cat` with 100 <= XXX <= the game's version, ascending;
  `ext_vXXX.cat` is read for exactly that version (900 in 9.00). The venture DLC has such ones (`ext_01_diff_v900`, `ext_03_diff_v900`,
  `ext_v610` ... `ext_v710`). `list_catalogs(folder, prefix, version)`; `unpack` reads the plain ones only.
- All of them go into one table by lower-case path, the last one wins. A file is looked up there first and on the disk only when no
  catalog has it; the start option `-prefersinglefiles` turns that
  round (**code**: the switch goes into the file system when it is set up), unless catalog signatures are checked.
- `*_sig.cat` / `*_sig.dat` hold signatures (Egosoft's files are signed; unsigned mods work and mark the game as
  modified). They are not data catalogs and are skipped. Without them the game loads
  the catalog all the same and writes "without a corresponding signature catalog" to its log (`14d3fe0`; **code**).

## 0-byte entries delete earlier files

`07.cat` holds 5443 entries of size 0 for paths that exist with content in an earlier catalog, e.g.
`assets/units/size_s/ship_gen_s_transdrone_container_02.xml` (21 025 bytes in an earlier catalog, 0 in `07.cat`). The
Terran DLC ships those assets under `extensions/ego_dlc_terran/...` and its index points there. Reading: a patch moved
files out of the base game and deletes the old copies with empty entries. X4Kit treats a 0-byte entry over an existing
file as a deletion (`GameFs::tombstones()`); a 0-byte entry for a new path stays an empty file.
The game's own import does the same (**code**): an entry of size 0 removes the path from the table, in extensions' catalogs too.
