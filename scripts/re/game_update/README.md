# A new version of the game

`compare.py <old X4 folder> <new X4 folder> <x4kit-cli.exe> <out>` says what an update changes for X4Kit: files added, gone and
changed (by the catalogs' MD5), names that came or went in the game's own schemas, and every read-only sweep of the CLI over
both. About 4 minutes a side.

It needs a copy of the version before: the whole folder without `*_sig.*`, outside the repository (about 32 GB).

8.00 against itself (23 Dec 2026): everything good but `voice --check`, which counts 3 problems in 72175 files. That is the
state to compare 9.00 with.

## 8.00 to 9.00 (23 Dec 2026)

25288 files came, 13447 went, 58231 changed; the schemas brought 250 names and dropped 31. Every sweep is as good as before.
What had to change in X4Kit:

- Resources left the regions (`region_definitions.xml` has no `<resources>`) for `properties/resourceareas/resourcearea` of the
  sector in `mapdefaults.xml`. The `ref` is `<size>_<ware>_<yield>_<speed>`, its parts are lists in `regionyields.xml`.
- Jobs give their equipment as `quantity` and `quality` instead of `level`; the schema still knows `level`.
- New properties: `heat/@overheatcooldelay`, `recharge/@disruptionstability`, `traveldrivestability/@maxvalue`,
  `explosiondamage/@shielddisruption`, a job's `@friendgroup`.

`since` and `until` of a kind, section or field (`core/include/x4/entity.h`) say which version has it. Not tried in the running
game.
