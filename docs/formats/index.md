# Macro and component index (index/macros.xml, index/components.xml)

## Status

All numbers: game 8.00 (version.dat 800), the 7 Egosoft DLCs active, 2026-12-21, `x4kit-cli macro --check --deep`.

- File format, merge, paths: **offline**. Both files merge as any XML (base `08.cat`, then each DLC's whole file
  appended, `--nondiff append`); 4376 macro and 3444 component entries; every DLC ship macro tried resolves to its
  `extensions/<dlc>/...` file, e.g. `ship_bor_m_miner_solid_01_a_macro` (ego_dlc_boron) reads "Porpoise (Mineral)" /
  "Tümmler (Mineralien)".
- Names compare case-insensitively: **research, strong** (lower-case patterns route mixed-case map macros such as
  `tzoneCluster_408_Sector001SHCon7_GateZone_macro`; every case-only duplicate points to the same file).
- Patterns (`*` in a name), the most specific one winning: **research, strong** (needed for DLC zones; see below).
- Exact duplicates, the first one winning: **research** (one live case decides it: `superhighway01_cluster112_macro`).
- `extensions/<id>/<path>` naming an extension's own file at a base path: **research, strong** (removes 17 of 28
  dangling macro entries; the DLCs ship those files there).
- Macros found in a file no entry routes them to: **research** (78 live map macros; hypothesis below).
- Dangling and stale entries: **offline**, counted below.

## Format

```xml
<index>
  <entry name="ship_arg_s_fighter_01_a_macro" value="assets\units\size_s\macros\ship_arg_s_fighter_01_a_macro" />
  <entry name="character_*" value="libraries\character_macros" />
  <entry name="basegame_map_*" value="maps\basegame_map_*" />
</index>
```

Only `<entry name value>` occurs (no other element or attribute in either file). The DLCs do not patch the index with
`<diff>`: each ships a whole `index/macros.xml` and `index/components.xml` (`ext_03.cat`, ventures `ext_01.cat`) whose
entries are appended. X4Kit reads them step by step like `GameFs::merge_xml` and stamps each entry with the extension
whose step added it (or changed its name/value), so `<diff>` patches from mods are attributed the same way.

## Value -> virtual path

`normalize_path(value)` (`\` -> `/`, lower case, doubled and leading separators dropped), then `.xml` unless the value
already ends in it. The data needs every part of that:

| Quirk | Count (macros / components) | Example |
| --- | --- | --- |
| upper case in the value | 947 / 952 | `maps\XU_ep2_universe\zones` |
| doubled backslashes | 5 / 5 (the `pier_*_harbor_02` duplicates) | `assets\\structures\\dock\\macros\\pier_arg_harbor_02_macro` |
| leading backslash | 1 / 0 | `\maps\basegame_map_tutorial_gates_highways_galaxy_macro.xml` |
| `.xml` already there | 79 / 0 | `extensions\ego_dlc_timelines\maps\test_scenario_mining_universe\zones.xml` |
| `*` in the value | 2 / 0 | `maps\basegame_map_*`: the `*` takes what the name's `*` matched |

No value uses `/`.

## Names: case

44 macro and 146 component names hold upper case (`Cluster_black_macro`, `Cluster_01`). The macro files themselves
mix case (`<macro name="Zone003_Cluster_401_Sector001_macro">`, `<macro name="SuperHighway01_Cluster112_macro">`) while
the patterns that route them are lower case (`tzonecluster_408_*`), and references mix case again
(`<macro ref="Cluster_112_macro">` in galaxy.xml). Components hold 3 case-only duplicates (`Cluster_601` /
`cluster_601`, all ego_dlc_boron) whose values differ only in case, i.e. name the same file. X4Kit compares names with
ASCII case folded.

## Patterns

175 macro entries and 1 component entry (`character_*`) hold `*`, each exactly once and as the last character (two
commented-out lines read `<!-- <entry name="*" value="assets\entry"/>-->`). X4Kit still matches `*` anywhere. They route names to library and map files
that hold many macros (`character_*` -> `libraries/character_macros.xml`, `cluster_01_sector*` ->
`maps/xu_ep2_universe/sectors.xml`).

General patterns come before specific ones, so "first match in file order" cannot be the game's rule:

- base `tzonecluster*` (line 117 of the merged file) -> `maps/xu_ep2_universe/zones.xml`; ego_dlc_split adds
  `tzonecluster_408_*` (line 2896) -> `dlc4_zones.xml`. The `tzoneCluster_408_...` zones exist only in `dlc4_zones.xml`
  (0 in the merged base `zones.xml`).
- `cluster_*` (line 116) -> `clusters.xml`, while `cluster_400_sector*` (ego_dlc_split) -> `dlc4_sectors.xml`, the only
  file holding `Cluster_400_Sector001_macro`.
- `basegame_map_*` (line 47) before `basegame_map_tutorial_default_two_clusters*` (line 48);
  `timelines_map_*` before 49 `timelines_map_<mission>_*` entries.

X4Kit's rule: an exact name wins over every pattern; among matching patterns the one with the most literal characters
wins, on a tie the earlier. Over the 1225 top-level `<macro>` elements in the map files `maps/xu_ep2_universe/*` (base and the 6 DLCs that
have one) and the timelines `test_scenario_trading_universe`, this rule names the file that defines the macro for 1147; first
match in file order would for only 1062.

The other 78 are live, not cut content: every one is referenced from a map file (`Highway01_Cluster606_S1_macro`
.. Boron cluster 606; `Zone005_Cluster_104_Sector002_macro` .. Terran; `Cluster_34_Sector001_macro`), yet no entry
names their file (`highway*` -> base `zonehighways.xml`, the Boron highways live in `dlc_boron_zonehighways.xml`, which
only `highway0N_cluster605_*` names). Hypothesis: the game registers every macro of a file once it loads that file, so
a macro needs an entry only to make its file load. `find_macro` therefore falls back, when the named file lacks the
macro, to the files the patterns name (in index order) and marks the result `colocated` (CLI: "found beside other
macros"). Not confirmed in game.

## Duplicates

Macros: 7 names given twice or more; components: 8. All but two name the same file twice (the `pier_*_harbor_02`
entries with doubled backslashes, the case-only component pairs). The two that differ:

| Name | Entries (index order) | Which holds the macro |
| --- | --- | --- |
| `superhighway01_cluster112_macro` | ego_dlc_terran `dlc_terran_sechighways`, ego_dlc_pirate `dlc_pirate_sechighways` | only the Terran file; Cluster_112 is in galaxy.xml and its connection references this macro |
| `cluster_sm3_background_macro` | base, ego_dlc_split, ego_dlc_terran, ego_dlc_pirate, ego_dlc_boron, ego_dlc_timelines | base file; boron's own file; the split/terran/pirate/timelines paths are their own copies at the base path (below), each with another component |

With "last wins", Cluster_112's superhighway would point to a file without it whenever the pirate DLC is installed;
with "first wins" both names resolve to a file that holds them. X4Kit: the first entry wins (research; the second
case does not decide it: every candidate holds a macro of that name).

## `extensions/<id>/<path>` and an extension's own copy

`cluster_sm3_background_macro`'s DLC entries name `extensions\ego_dlc_split\assets\environments\cluster\macros\...`,
but ego_dlc_split ships the file at the base path `assets/environments/cluster/macros/cluster_sm3_background_macro.xml`
(as do terran, pirate, timelines), which X4Kit's VFS lists as a (non-diff) patch of the base file. The game evidently
addresses an extension's file at a base path also as `extensions/<id>/<path>`. `index_file_exists` /
`read_index_file`: when the VFS has no file at `extensions/<id>/<rest>`, extension `<id>`'s own file at `<rest>`
counts, read whole. That turns 17 of the 28 dangling macro entries into existing files (boron 6, pirate 5, split 1,
terran 1, timelines 4); components were unaffected (78 before and after).

## Dangling and stale entries

| | macros | components |
| --- | --- | --- |
| entries (patterns) | 4376 (175) | 3444 (1) |
| file missing | 11: base 7 (`assets/test/...` dev assets), ego_dlc_ventures 4 (`*_video_macro`) | 78: base 66 (mostly `assets/test/...`, a few typos like `assets/test/markustest_bor_s_scout_01`), ego_dlc_boron 12 (`weapon_ bor_m_railgun_01_mk1` with a space, shields) |
| file there, element missing (`--deep`) | 47: ego_dlc_boron 17, ego_dlc_terran 18, ego_dlc_timelines 12 | 3, all base, `libraries/component.xml` (`testship`, `rendereffect_showwaypoints`, `region_dummy`) |

The 47 are cut map content: entries for clusters, sectors and zones whose definitions are gone or commented out
(`<!--macro name="Cluster_103_macro" class="cluster">` in `dlc_terran_clusters.xml`; no `Cluster_600_macro` in any
map file), and three timelines test-scenario regions. None is referenced outside XML comments by the merged galaxy
or the map files (galaxy.xml still names `Cluster_103_macro`, inside a comment). `--check` takes about
1.5 s, `--deep` about 3 s (7536 files parsed).

## Macro files

A macro file is `<macros>` with one or more `<macro name class>` (library and map files hold hundreds); X4Kit also
takes a lone `<macro>` root. `read_macro` takes from the named macro: `class`, `<component ref>`, `<properties>
<identification name basename description>` (text references, resolved with `TextDb`), and each `<connections>
<connection ref>` with its `<macro ref connection>`. Component files are `<components><component name>`; the
component's file comes from `index/components.xml`. A macro file at a VFS path is read merged (with its patches); an
extension's own copy (above) is read whole.

## Open

- Duplicate rule: one live case; a mod that re-adds a name could tell first from last in game.
- Whether the game registers all macros of a loaded file (the 78), and when it loads which file.
- Whether an extension's own copy at a base path (`cluster_sm3_background_macro`) is also merged into the base file
  as `--nondiff append` assumes; the index naming it separately suggests the game keeps the copies apart.
