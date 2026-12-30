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

**Resource numbers** (`amounts.ts`, since 9.00): count of a sector's areas times what one holds, `libraries/regionyields.xml` (`yield/ware/@yield`, `@respawndelay` in minutes, `gatherspeed/@factor`): amount, mining speed or minutes until a new area
takes the place of an empty one, chosen on the map; from to, where areas differ. A ware without a field is faint. With names where there is room, else numbers, else a dot for each ware. The file's values, not measured in the running game.

**Stations** (`mapStations.ts`, `MapStation::placed`): the start's stations of `libraries/god.xml` with the game's `mapob_*` symbols: zone and `<position>` say where. A sector alone says no place, the game chooses one: those stand faint in a row at the lower edge.

**Lines** run from gate to gate (`MapLink::from_at`, `to_at`: the zone's place and the gate's in it); a sector's farthest gate, at least 200 km, comes near the edge of its hexagon.

**A sector in 3D** (`Sector3d.tsx`, `sector3dScene.ts`): the same items as the view from above, unsaved changes included; a click chooses, editing stays with the page. Things keep their size on the screen, since a gate of 1 km would not be seen
in 400 km; rocks and clouds are only an impression of a field, sector-wide ones flattened. A dashed line shows a height over 500 m: nearly everything of the game lies at 0.

**The galaxy in 3D** (`Galaxy3d.tsx`, `galaxy3dScene.ts`): the same sectors, colours, search and choice as the flat map, which stays the place to edit: moving and adding clusters go back to it. All 127 clusters of the game lie at height 0, so the height
tells a value (`heights.ts`), linear, the largest being the tallest; with the colours of one resource only that one counts. A second click on a sector opens its cluster in 3D, or the sector itself where the cluster has only one (`solid.ts`).

**A cluster in 3D** (`Cluster3d.tsx`, `cluster3dScene.ts`): places and heights to scale (only Cluster_416 has a sector clearly above the other), sectors as discs of one size, inside them gates and stations as on the map. `scene3d.ts` and `Scene3dBox.tsx` hold what the three views share.

Sectors inside a cluster are drawn evenly around its centre: their real distances differ by orders of magnitude.

`map.addCluster | copyPlace | addSector | addGate | addRegion | ownRegion | removeRegion` change it (`entity.remove` takes out a
`gate`, `sector` or `cluster`). `map.get {lang}` gives `{clusters:[{connection, macro, name, x, z, sectors:[{macro, name, x, z, sunlight, economy,
security, owner, stations:[{id, owner, type}], resources:[{ware, yield, region, holds, factor, respawn}], bare[]}]}], links:[{from, to, highway, fromAt, toAt}], factions:[{id, name,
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

**Star systems.** Clusters whose `dataset` has the same number in `identification/@system` are one system for the game (Second Contact: 13; 14 of them
with several clusters in 9.00, numbers up to 730). What it does with the number (**code**, 9.00, and the game's Lua): the galaxy map draws one border around
them (`dfb100`), the encyclopedia lists them as one entry under the name of the first one it meets (`menu_encyclopedia.lua`), and a cluster without terraforming
or system data of its own takes that of another one (`3c1f40`, `3c24d0`). In all of the game's systems the clusters lie side by side and have the same
name (their sectors differ), and every gate between them is a `props_gates_orb_accelerator_..`: 34 pairs, against none among the 119 that lead to another
system. `set_system` (host `map.system`, CLI `map system`) keeps to that: the number, the name of the cluster joined, and the kind of the gates between
them; a gate built inside a system is an accelerator at once. It goes by where each gate leads: 25 sectors of 9.00 hold gates and accelerators (same distance from
the middle and same turn as gates, so nothing but the object changes). The view of a sector tells them apart by the object that stands there
(`properties/gate/@accelerator`). "My mod" lists the change with the cluster (field `system`) and takes it back with name and gates (`reset_system`); a cluster
left alone in a system the mod started leaves it, too; gates that come back fit the systems of then (`fit_gates`). A new system's number (100000 up) comes from the mod's id and the cluster. Not tried in the
running game.

A gate is a zone with a gate object in both sectors and a `destination` connection. Measured over the game's 304 gates:
158 km from the sector's middle (median), 247 of 294 on the side of the other cluster, 266 of 294 turned to the middle;
new ones follow that and keep 40 km from other gates. No gate of the game joins two sectors of one cluster, so X4Kit
refuses it. "Leads to" on a sector's page leads a gate or accelerator to another sector (`lead_gate`): the own end keeps its place, the other one goes and
is made anew. Each end's object can be chosen, one of six of the game's (`gate_models`) or an own 3D model (MODELS.md, "Gates and highways"; page "Model", CLI `map model`). Without a choice it is a gate or an
accelerator by the star systems; a chosen one stays when these change. Which were chosen is noted in the project, `.x4kit/gates.xml`: it is not packed.
**Direction**: the front (+z) of a gate is where ships come out; the sector's view draws it as an arrow, 0 north and 90 east, and turns it by its handle, by a number or to the sector's middle (`SpotPlace::yaw`, CLI `map turn`). All 178 gates of the base game carry a
`<quaternion>`; a turn goes on top of it, and the game's own comes back to the last digit. A new gate looks to the middle, a moved one keeps its turn. Not tried in the running game.
A further sector lies 60 000 km from its neighbours (the game: 20 000 to 176 000), three to a cluster at
most, as in the game.

### Superhighways

A superhighway joins two sectors of one cluster: ships enter at one end and come out at the other. Each direction is a connection `sechighways` of the cluster with a macro of its own in `sechighways.xml` (component `standardsechighway`, a
`splinetube`), and its two ends are zones of the sectors that hold the slot `SHCon<n>_gate`. Measured in 9.00: both directions side by side, 10 km apart, about 200 km from the sector's middle, 20 000 to 268 000 km long. `Cluster_50` has each
direction twice at the same ends (shown once, changed together), `Cluster_112` only one direction.

- **Added** (`add_way`) with both directions and four zones: on the map, on the pages of sector and cluster, or with a new sector to the nearest one. Two sectors are joined once.
- **Ends** move in the sector's view (`arrange_spots`, kind `highway`), and it can lead to another sector there; its other ends and the course follow.
- **Course** (`arrange_ways`), on the cluster's page (`frontend/src/map/ClusterView.tsx`, draft key `places`): straight by itself, or bent through points; both directions keep beside that line. Whether a longer one takes longer to fly is not known.
- "My mod" lists changes of the game's with the cluster (field `ways`) and takes them back (`reset_ways`); taking out a sector or cluster takes its superhighways along.

The highways *inside* a sector (`zonehighways.xml`) get their objects from `libraries/highwayconfigurations.xml`. X4Kit changes which ones, not the course. What the game does (X4.exe 9.00; **code**, not tried in the game):

- Each highway macro names its own configuration (`<configuration ref="ringlocalhighwayconfiguration" ring="1"/>`), without one it is `defaultlocalhighwayconfiguration` or `defaultsuperhighwayconfiguration`.
  No superhighway of the game names one. The base game's 41: 24 ring, 14 default, 3 Xenon (these also with the ring's sign holder).
- The rings are advertising: `adsignmacroname` of the tube configuration, class `adsignobject`. `adsign_gen_signholder_02` stands round the road, 9.7 km long; the default one, `..._01`, is a mast beside it.
- They have no fixed spacing. The game takes the sector's stations closer than 30 km to the road, leaves out those whose nearest point is less than 25 km from an end, puts stations within 25 km of each other
  (along the road) on one sign, and sets it 5 km before the first of them. The pictures follow from the stations' owners and wares (`libraries/adsigns.xml`). So no station, no ring; a superhighway never has any.
- Entry and exit are `entrygate` and `exitgate` of the configuration, one pair for all highways of the game inside sectors. The road itself is drawn along the course (`<mesh>`, `material`), it is no object.

**Look** (`highway_looks`, `choose_highway_looks`): signs (highways inside a sector only), entrance and exit of every highway, the game's, a mod's and own ones, each the game's or an own model ([MODELS.md](MODELS.md), "Gates and highways").
Chosen on the pages of sector and cluster (`LookFields.tsx`), on a model's page for one or all highways (`ModelUses.tsx`; host `map.looks`, `map.setLooks`) and with `map highway-look`. The galaxy map's side panel lists a sector's highways and leads there.

- Written as a configuration of the mod, `<mod>_highway<n>_<the one it was made of>`, with a tube and a gate configuration beside it; highways with the same look share one, one without users goes. The `ring` flag stays as it is.
- "My mod" lists each highway (kind `highway`; fields `sign`, `entry`, `exit`) and takes it back; without a choice left nothing of it stays in the mod.
- Checked offline over all 81 highways of 9.00 and its DLCs, changed and taken back. **Not tried in the running game.**

Swept over every cluster with several sectors (move an end, bend, straight, take out, add again, lead elsewhere, take all back): every path resolves and nothing stays behind. **In game** (2026-12-29): a new superhighway with three bends is flown as written, sharp bends included; the game's map shows one flat bow. It draws no superhighway along its course (**code**, X4.exe 9.00, `dd4c80`): one Bezier curve from entrance to exit, whose two handles lie a third of the distance along the directions of the two ends; the points between are not looked at. Highways inside a sector are drawn along their own course (`dd4050`). Taking out and leading elsewhere: not tried.

### Taking places out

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

- **Fields** (`arrange_fields`), the game's too: a patch moves the region's connection in the cluster or takes it out; `SectorPlan::gone` lists those taken out, which come back to where they stood among the
  others, so that nothing is left to patch. One that already lies farther out than the limit may stay there. A field belongs to the sector nearest to it, so it may lie half way to the next sector of the cluster at most, 500 km where there is none. The first time by
  hand `<mod>_field<n>` become `<mod>_region<n>`, which `settle_fields` never moves or takes out, and which count as the ware's field. A ware without any still gets one. `arrange_fields_anew` takes the project's out
  and lets `settle_fields` place them. Until 8.00 a field is the resource itself, and its place is changed the same way.
- **Gates** (`arrange_spots`), the game's too: the zone moves where it holds nothing but the gate and no station is placed in it, else the gate within its zone. Taking one out is `remove_gate`: a gate of the game
  stays there and leads nowhere. A new one is `add_gate` with a place of its own at this end.
- **Stations** with a place in `god.xml`, the game's too. A new one is a copy of the game's first with the same faction and design tag, in a `location` of class sector, with `matchextension="false"` where the
  sector is not the mod's. Stations without a position are only counted: the game finds a place for them.

`god.xml` is read when a new game begins. A saved game very likely takes over a moved gate (**data**: one save holds no place for any of its 322
gates, only that it is the default one); it was not watched; the page says to look at it in a new game.

### What a field holds

The view sets a field's contents and, where its boundary has a radius, its size (`FieldPlace::wares`, `radius`; page: `made` in `plan.ts`; CLI `map fill`). They belong to the region definition, not to the place:
a definition that only this field uses is changed in place, any other (and the ready ones X4Kit places itself) gets a version `<mod>_fieldkind<n>`; two alike are one, one that no field uses goes, and a field of
the game with its own contents and size again has its own definition again (`fill_field`, `drop_field_kinds`). A ware taken out loses its `asteroid`, `debris` and `nebula` parts and a gas its `volumetricfog`; a mist
that is there for its looks stays without its `resources`. A ware put in takes the parts of the ready field that holds it, or those the game's own field had. Groups in `regionobjectgroups.xml` hold one ware
each, so a field can hold ore alone. **Not tried in the running game.**

### Belts

66 definitions of the game are belts (`boundary class="splinetube"`, 2 to 34 `splineposition`): a Bezier curve through the points, whose handles lie `inlength` and `outlength` metres from the point along its
direction `tx ty tz`; `size/@r` is half the thickness, one for the whole belt. Measured over all of them: the handles are a third of the way to the next point (median 0.32), the direction of a point between two
others is that of the line from the one before to the one after and its handles a sixth of that line (median, 430 of 446 alike on both sides), the ends look at their neighbour's handle over about half the way.
That is what `smooth_way` (core) and `smoothWay` (`frontend/src/map/course.ts`) make; a point that curves so goes on doing so when its neighbours move, one bent by hand keeps its handles.
The plus at either end (`beyond`, `extendWay`) adds a point straight on from there.

The points are the definition's, turned by the connection's `offset` (`rotation` or `quaternion`: five of the 53 belts placed). `SectorPlan::Field::way` has them in the sector's axes from the field's place, and
`fill_field` writes them back in the definition's own; points that stay keep their text. A round field becomes a belt with another `boundary` and, for a ball, a `lateral` falloff; without points it is a cylinder
again, or what the game had. **Not tried in the running game.**

### Resources beside the view

A deposit (`resourcearea`) has no place in the file, only a size, ware, yield, speed and count; the game puts it into any field that holds the ware, drawn by chance (X4.exe 9.00). So the page says at the field what
is in it, and below, for the whole sector, how much of it there is (`frontend/src/map/SectorResources.tsx`). A ware put into its first field gets deposits, one taken out of its last field loses them (`rowsFor`).
`arrange_sector` settles the fields once more after placing, so that one `settle_fields` placed for a new ware before goes again.

`resourcebounds` (center, max: half a box) is new in 9.00: X4.exe 8.00 does not know the word, and its `mapdefaults.xml` has none. Four sectors of the game have it, each with a field that reaches far beyond the
sector: Cluster_01_Sector002 (tubes out to some 1,700 km), Cluster_425_Sector001 (500 km radius, box 200 km below the middle), Cluster_108_Sector003 (Saturn's rings, 195,000 km) and a mining map of Timelines. So it
keeps deposits near the middle; other sectors need none.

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

- The course of the highways inside a sector, and moving a sector inside its cluster.
- A new station at the start: duplicate one and move it.
- The maps of scenarios (Timelines) and demos.

## How the 2D map moves

`map/MapView.tsx` draws the galaxy as SVG, a third wider than it is seen on every side. While one drags or turns the wheel only that picture is
moved and stretched (a CSS transform; `goto`, `stretch`), without React and without drawing. It is drawn anew when the movement rests, leaves
the picture or grows past 1.8 times (`look`). `now()` is where the view stands in between: clicks and drags count from it. Measured at
1892 x 1276 with all stations shown: zooming near took 21 ms a frame before, 7 ms after (the screen's own pace).
