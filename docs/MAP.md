# Galaxy map

## Status

**Working** offline (2026-12-21, game 8.00 with 7 DLCs): 126 clusters, 151 sectors, 152 gates and 26 superhighways are
read from the merged game without a note. In the editor (background driver) a cluster was moved and a sector's
sunlight changed and saved. Unit test `map_of_the_galaxy`. **Not tried in the running game**: neither how it takes a
moved cluster, nor whether a running save sees one.

## Where the map comes from

| What | File |
| --- | --- |
| clusters and their place | `maps/xu_ep2_universe/galaxy.xml`: connections `ref="clusters"`, `offset/position` (none: 0, 0) |
| sectors, superhighways, regions | the cluster macros (`clusters.xml` and the DLCs' own files, found through the macro index) |
| zones | the sector macros |
| gates | `galaxy.xml`: connections `ref="destination"`; both paths name cluster and sector connections |
| names, sunlight, economy, security | `libraries/mapdefaults.xml`, one `dataset` per macro |
| resources, until 8.00 | `libraries/region_definitions.xml`: the regions placed in the cluster, and `globalregion_<sector macro>` |
| resources, since 9.00 | `libraries/mapdefaults.xml`, the sector's `properties/resourceareas/resourcearea`: `ref` is `<size>_<ware>_<yield>_<speed>`, `amount` how many such areas; `resourcebounds` is the box they lie in. The map links them to the sector's form; `map.addRegion` refuses |
| stations at the start | `libraries/god.xml` |
| faction colours | `libraries/factions.xml` through the mappings in `libraries/colors.xml` |

Names in paths and macros compare without case.

**Grid.** All 126 clusters lie on a hexagonal grid: x is a multiple of 15 000 000 m, z of 8 660 000 m, and both counts
are even or both odd (`kClusterWidth`, `kClusterHeight`).

**Derived, not written in the data:**

- The owner of a sector is the faction with most of the stations placed there, a defence station counting ten times.
  The game decides ownership while it runs; stations of `ownerless` and `civilian`, of the player and of single game
  starts are left out.
- Sunlight, economy and security: what a sector's own `dataset` leaves open, its cluster's says. The game writes it so for
  clusters of one sector (11 in 9.00, the Boron ones among them), the Star Wars mod for all of its own.
- A region hangs on its cluster, not on a sector: it is told for the nearest sector.

## In the editor

`frontend/src/map/`: the area "Universe" opens the map. Colour by owner, sunlight, economy, security or the best yield
of one resource; search; a click shows owner, conditions, resources, the stations at the start and where the gates lead, with the way to the
forms. "Move clusters" drags a cluster to a free cell; the moves are drafts like any edit until Save. The edits are
entity kinds (`core/src/entities/universe.cpp`): `sector`, `cluster`, `region`, and `clusterposition`, which has no
area and is changed on the map.

Sectors inside a cluster are drawn evenly around its centre: their real distances differ by orders of magnitude.

`map.addCluster | copyPlace | addSector | addGate | addRegion | ownRegion | removeRegion` change it (`entity.remove` takes out a
`gate`, `sector` or `cluster`). `map.get {lang}` gives `{clusters:[{connection, macro, name, x, z, sectors:[{macro, name, x, z, sunlight, economy,
security, owner, stations:[{id, owner, type}], resources:[{ware, yield, region}]}]}], links:[{from, to, highway}], factions:[{id, name,
color}], notes[], clashes[]}`. `clashes`: clusters of mods on top of each other, marked on the map ([REPORTS.md](REPORTS.md)).

## Adding to the map

`x4/map_edit.h`, on the CLI `map new-cluster | new-sector | gate | region ...`, in the editor on the map itself. The
pattern is Egosoft's own: `ego_dlc_mini_01` adds exactly one cluster. A new cluster is

- a connection in `galaxy.xml`, on a free cell of the grid;
- a cluster, a sector and a zone macro in files of the mod's own (`maps/xu_ep2_universe/<mod>_clusters.xml` ...), named
  `Cluster_<number>...` as the game's, the number (10000 up) derived from the mod's id;
- one exact entry per macro in `index/macros.xml` (exact entries win over the game's `cluster_*`);
- its `dataset`s in `mapdefaults.xml`; music, suns and planets are copied from the cluster that lends its sky;
- the scenery: the `content` component of that cluster. **No two clusters of the game share one**, so this is the part
  most worth a look in the game.

Own skies: [SKIES.md](SKIES.md).

"Change the sky" (map and cluster page; `set_sky`, host `map.sky` / `map.setSky`, CLI `map sky`) swaps that component later on, with the planets of
the cluster's defaults, and its picture and music unless they were changed since. Planets a sector named as its own and that are gone are taken out.
All sectors of a cluster share one sky.
A cluster of the game gets only another component (one replaced `ref` in `clusters.xml`) and picture: its `<system>` and its sectors' `<worlds>` stay, as terraforming, stories and
the workforce count on them (a part that is not drawn is only logged: SKIES.md). "Original" (`entity.revert` with the field `sky`) brings its own back. A cluster always lends
the sky it has *without* the mod, so that what was given up can be chosen again. Not tried in the running game.

A gate is a zone with a gate object in both sectors and a `destination` connection. Measured over the game's 304 gates:
158 km from the sector's middle (median), 247 of 294 on the side of the other cluster, 266 of 294 turned to the middle;
new ones follow that and keep 40 km from other gates. No gate of the game joins two sectors of one cluster, so X4Kit
refuses it. A further sector lies 60 000 km from its neighbours (the game: 20 000 to 176 000), three to a cluster at
most, as in the game.

Taking a cluster out takes its sectors, gates (both ends), index entries, defaults and the mod's own stations there; it
is refused while a station of the game stands there. A connection of the game can be taken out (its gates stay, dead)
and put back in "My mod". "Change it only here" gives one place of a resource region its own copy of the definition.

### Resources need a field

Since 9.00 a `resourcearea` says what and how much, but it is only filled where a region (`region_definitions.xml`, placed in the cluster, nearest to the sector) holds the same ware: an `asteroid`
whose group in `regionobjectgroups.xml` has that `resource`, or a `nebula` with it in `resources`. Evidence: in the game all 262 pairs of sector and ware have such a region; X4.exe logs "Could not place
resource area for resource '%s' ... are there no compatible regions?", "No overlap between %s resource area at %s and any compatible region" and "No yield density in overlap ...". A user's mod with
five wares and no region had miners that never filled their hold.

How much an area holds does not depend on the field: X4.exe multiplies the natural yield of the overlap by (amount of the area) / (that yield), so a small field is only denser. Areas have a radius of
20 (tiny), 30, 50, 100 or 200 km (huge), the game's ready fields one of 25 km; it places up to five of a kind in a sector, 18 to 208 km from the middle, often 30 to 40 km apart.

So saving a sector's resources or its bounds places the game's own `p1_40km_*_field` for each ware that no other region holds, `p1_wreckfield_station_10km` for scrap (`settle_fields`, `<mod>_field<n>` in the
cluster's macro): one for tiny and small areas, two for medium, three for large, four for huge ones. They lie 40 to 170 km from the middle, away from zones and other fields, inside `resourcebounds` where the
sector has one; the second and later ones only with 30 km of room. Placed fields stay where they are, unless they lie outside the bounds, or closer than 30 km to another while there is room elsewhere. They go
with the last resource they hold. Kha'ak scrap has no field that fits everywhere: that is only told.
`resources_without_field` finds sectors without (map, checks of "My mod", CLI `map fields`). **Not tried in the running game.**

### A sector from above

The sector's page shows it in metres from its middle (`frontend/src/map/SectorView.tsx`, `map.sectorPlan`, `core` `sector_plan`). What one changes there is part of the page's draft, under the key `places`: only
what was moved, added and taken out, so that what came into the sector meanwhile is left alone (`host/map.cpp`, `arrange_sector`; `map.arrange` for other programs).

- **Fields** (`arrange_fields`): only the project's. A field belongs to the sector nearest to it, so it may lie half way to the next sector of the cluster at most, 500 km where there is none. The first time by
  hand `<mod>_field<n>` become `<mod>_region<n>`, which `settle_fields` never moves or takes out, and which count as the ware's field. A ware without any still gets one. `arrange_fields_anew` takes them all out
  and lets `settle_fields` place them. Until 8.00 a field is the resource itself, and its place is changed the same way.
- **Gates** (`arrange_spots`), the game's too: the zone moves where it holds nothing but the gate and no station is placed in it, else the gate within its zone. Taking one out is `remove_gate`: a gate of the game
  stays there and leads nowhere. A new one is `add_gate` with a place of its own at this end.
- **Stations** with a place in `god.xml`, the game's too. A new one is a copy of the game's first with the same faction and design tag, in a `location` of class sector, with `matchextension="false"` where the
  sector is not the mod's. Stations without a position are only counted: the game finds a place for them.

`god.xml` is read when a new game begins. Whether a saved game takes over a moved gate is not known; the page says to look at it in a new game.

### Where miners go

`find_closest_resource` (X4.exe 9.00, `Scripts::FindClosestResourceAction`) compares the distance to the middle of each resource area and gives back that middle, not an asteroid; `order.mining.routine` flies there. A
saved game keeps each area with its place (`<resourceareas><area yieldid yield><offset>`), so in a game begun before a sector had its fields miners still go to the old, empty place, but mine something as soon as a field
lies within the area. In a saved game of the plain game all 105 areas compared (small to large, `p1_40km_*` fields) reached their field, 72 had their middle in it, the others at most 10 km beside.

### Using a place as a template

"Use sector as template" and "Use cluster as template" on the map (`copy_place`, CLI `map template` / `map copy`, host `map.template` / `map.copyPlace`) make a new cluster on a free cell from a
cluster with all its sectors, or from one sector.

- Sectors, zones, the highways in a sector (`zonehighways.xml`) and the superhighways between them (`sechighways.xml`) are copied as they are, geometry included, into the mod's files. Every
  macro of the game has its cluster in its name (`Zone001_Cluster_01_Sector002_macro`): the new cluster's takes its place in names, references and paths. A name without it gets the new one in front.
- Gates (`ref="gates"` in a zone) are left out, their zone stays: the other end leads to the original. From a single sector the ends of superhighways are left out, too.
- `mapdefaults.xml`: each dataset is copied but for name and description; the planet of a sector only where the new cluster has it. Untick "Sunlight, economy and security" and `area` and `access`
  stay behind, "Resources" and `resourceareas`, `resourcebounds` and the regions placed in the cluster do.
- Stations (`god.xml`) and jobs (`jobs.xml`) whose `location` names the place or one of its zones, only when asked for. A station stays where it is when its design is used by no other station of the
  game, when it is the player's or a headquarters, belongs to one game start, or has `startactive="false"` (a script turns on the game's own, never a copy). The same goes for jobs. What a script does
  to a station by its id, e.g. blueprints it sells, the copy does not get. Objects, `products` and `globalregion_<sector>` definitions are not copied.

Removing such a sector takes its jobs, highways and the superhighways that ended in it. Checked offline over 18 clusters and sectors of the game and its DLCs: every reference and path resolves, the
map reads without a note, and removing them leaves nothing. **Not tried in the running game.**

### Deleting a cluster

"Delete cluster" on the map and on the cluster's page takes out a cluster of the game, a DLC or another mod (`take_out_cluster`,
CLI `map take-out`, host `map.takeOutCluster`): its connection, the gates to it with their objects on both sides, the stations
placed in it, and the project's own sectors there. The macros stay, so nothing that names them reads a missing file. What else names
it stays, too, and may break: the dialog shows it first (`cluster_uses`, CLI `map uses`): game starts that begin there, scripts, jobs, clusters that
lose their only way, the clusters its gates lead to, the project's own things in it, each by name and with a link. Of the game's 126 clusters 116 are named in mission scripts. **What the game does then is not tried.**
"My mod" puts the cluster back with its gates and stations in their old order, so that nothing is left in the patch
(`put_back_with_cluster`, CLI `map put-back`); a gate to a cluster that is gone as well comes back with that one. Swept over all
126 clusters.

The Star Wars mod deletes none: it brings a galaxy of its own (`maps/swgalaxy`), its game starts name that one, and the stories
of the game are replaced by empty scripts.

**All of it is checked offline only**: the merged game with the mod has the cluster, gate and region, no patch fails.

## Not covered

- Superhighways and the highways inside a sector, and moving a sector inside its cluster: superhighways are splines
  with fixed ends in the cluster, which a moved sector would tear off.
- A new station at the start: duplicate one and move it.
- The maps of scenarios (Timelines) and demos.
