# Reports

## Status

**Working** offline (2026-12-23, games 8.00 and 9.00 with 7 DLCs; also with the Star Wars Interworlds mod open, which
replaces most of the game). Unit tests `report_*` in `tests/test_entity.cpp`, fuzz target `snapshot`. **Not tried in the
running game**: a cluster taken out by another mod's patch, and what a running save makes of it.

## What there is

The area "Reports" (`frontend/src/reports/`), `x4/report.h`, on the CLI `report ...`, for AI programs `report.*`.

| Page | What | Core |
| --- | --- | --- |
| Mod check | patches that miss, values that contradict each other, what the mod's own things lack, which of them hang on an entry of a DLC or mod it does not require, what it removed and other things still name (docs/ENTITIES.md), clusters of two mods in one place | `find_gaps`, `cluster_clashes`, `project.check` |
| Balance | ships, guns, shields, engines beside those of their class, as a chart and a table | `make_report("balance:ship")`, `:weapon`, `:shield`, `:engine` |
| Costs and profit | a ware's ingredients, the cost of its whole chain, the profit of one line | `"economy"` |
| Factions at a glance | sectors, stations, ships by jobs, enemies and friends | `"factions"` |
| Sectors at a glance | sunlight, security, resources, jumps to the nearest yard | `"universe"` |
| Game versions | what an update changed and whether the mod touches it | `take_snapshot`, `compare_versions` |

A report is a table: columns (label, unit, type), rows (id, group, whether the mod changes it), cells (text or number, what
is usual, the entity it leads to). The page only sorts, filters and draws. Each takes one to two seconds in a worker.

## What the numbers mean

- **Usual** is the median of a class (size and role) over what the mod leaves alone, from three of a kind on. Where the mod
  brings more than half of the class, all of it counts: a mod with a galaxy of its own leaves only remains of the game's.
- **Top speed** is worked out with the median thrust of the engines of that size: a ship has no speed without an engine.
- **Damage per second** counts as the ship page does (`play.ts`): against shields and hull together, without cooling pauses.
- **Costs** are average prices and the default recipe, without workforce and sunlight. An ingredient without a price gives
  no number rather than a wrong one. Station modules are no wares, whatever a mod calls them (tag `module` or a `component`).
- **Stations** are those of `god.xml` at the start ([MAP.md](MAP.md)); what factions build later is in no file. The two
  reports about the map take the galaxy most game starts use, or the one chosen on the map: a mod may bring its own.
  The single start changes next to nothing: in 9.00 ten of 584 entries name one, at most two for each start and mostly the
  player's own; no job does. So there is no choice of the start.

## Clusters of two mods in one place

`cluster_clashes` compares the connections `ref="clusters"` of the merged `galaxy.xml`: two within half a step of the grid,
or the same macro twice. Who brings which is read from the extensions' own patches. A clash between the game and its DLCs is
none. It is shown where one meets it: in the mod check, as a mark on the map, and as a notice once after a mod is opened.

"Take out this one" (`take_out_cluster`, CLI `map take-out <connection> [n]`) leaves both mods as they are. The open project
gets a `<remove>` for the connection, the gates that lead there and the stations placed in it, and an optional dependency
on that mod, so that it loads after it (`load_after`). A gate is two things: its connection in `galaxy.xml` and, at each end,
an object in a zone. The object in the neighbour's zone goes too, else it would stand there dead (a user's report); the game's
own gate stays when only a mod's connection used it, and so does one another connection uses. Mods whose gates went are loaded before as well (`TakenOut::after`).
Without that mod the patch finds nothing and does nothing. When a second cluster of that name is left, its stations stay and
of the gates only those go whose path ends nowhere now. The report offers this for clusters of
mods only; any cluster can be deleted on the map ([MAP.md](MAP.md), "Deleting a cluster").

## Versions

The first time X4Kit sees a version of the game, it keeps that version's values in `<data folder>/versions/<version>.txt`
(3 to 4 s in a worker, about 4 MB, the game and its DLCs alone). The next update is then compared by itself; "Another copy of
the game" reads an older one from a folder. The file is text: `x4kit snapshot 1<TAB>900`, then `k` kind, `e` id and name, `v`
field and value, one per line. Values are compared as the forms show them, so an XML file that is only written differently
is no change.
