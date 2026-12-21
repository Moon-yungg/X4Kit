# Patch generator research scripts

- `count_positional.py` - counts positional location steps (`set_value[3]`) in `<diff>` patches: the selectors that
  break when another mod inserts a sibling first. Same rule as `x4::count_positional_steps`; steps on a sibling axis
  (`do_if[@value='x']/following-sibling::do_else[1]`) are counted apart as relative.
  - `python -I count_positional.py <patch.xml | folder | ext_01.cat> ...` prints files, ops, ops with a position,
    positional steps and relative steps per top folder.
  - `x4kit-cli diff` and `author` print the same counts for the patch they write (`DiffResult::positional_steps`).

## Measurements (game 8.00, 2026-12-21)

Generated patches: `verify --roundtrip` regenerates base -> merged for every patched file. Its summary line prints
the "after" counts (`roundtrip: 106 ok (1474 ops, 1 positional steps, 4 relative), 0 failed`); the "before" column
was measured with the same counter on the generator before this change.

| Set | ops | positional steps before | after | relative after |
| --- | ---: | ---: | ---: | ---: |
| active set (7 DLCs + stormtrooper_npcs), 106 files | 1474 | 434 (md 128, libraries 299, aiscripts 7) | 1 | 4 |
| `--all-extensions` + Star Wars mod, 576 files | 9592 | 705 (md 213, libraries 428, aiscripts 64) | 5 | 43 |

Before: positions wherever no key attribute (`id`, `name`, ...) was unique. After: any attribute or pair of attributes
unique among the same-named siblings, else the step from a direct neighbour, and insertions anchor `before` the next
sibling when that needs fewer positions than `after` the previous one. What is left is siblings with identical
attributes and no identifiable neighbour (e.g. `libraries/shipgroups.xml` duplicate `<select>` entries).

Reference, hand-written: the DLCs' own patches (`count_positional.py` over `extensions/ego_dlc_*/ext_*.cat`):
186 patch files, 1680 ops, 9 positional steps (all in md).

`--append-new` (DLCs + Star Wars): `libraries/jobs.xml` 556 -> 555 ops and its one anchored `add` becomes an append;
`libraries/wares.xml` 1628 -> 1627 ops, one top-level anchored ware becomes an append (the 17 other anchored adds are
inside wares). The roundtrip with `append_new` on for every file also reproduces all 576 targets.
