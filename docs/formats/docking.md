# Landing pads and hangars

## Status

- What the game reads and how it moves ships between pad and hangar: **code** (X4.exe 9.00, `scripts/re/exe/`, addresses below).
- Which ships have what: **data** (9.00 with all DLCs, 283 ship macros).
- Pads and a hangar added to ships that had none there: **tried in the game** (9.00) by the user, who reports that it works; details below.
- Capacity 0 on a hangar in the running game: **not tried**.

Used by the fields "Hangar: S ships" and "Hangar: M ships" (ENTITIES.md, "Hangars").

## The two sorts of docking bay

Both are macros of the class `dockingbay`; a ship hangs them on its connections, pads mostly by way of a `dockarea`.

| | Landing pad | Hangar |
| --- | --- | --- |
| macro | `dockingbay_*`, mostly inside `dockarea_*`; `launchtube_*` directly on the ship | `shipstorage_*`, directly on the ship |
| `<dock>` | `external="1"`: the ship stays visible | `storage="1"`: the ship is gone from space |
| holds | always 1; `capacity` is ignored with `external` | `capacity`; 0 or no attribute: **not counted, no limit** |
| place in space | yes, with approach and hatch | none: any connection does |

`<docksize tags="dock_s">` says which sizes fit (`dock_xs` drones, `dock_s`, `dock_m`, ...). Defaults (`5465e0`): `dock` `allow`, `allowbuild`,
`allowtrade` and `uselandinggear` 1; `external`, `storage`, `playeronly`, `ventureronly`, `priority`, `hidden`, `showroom` 0; `allowunits` as `allow`;
`undock` `allow` and `rotate` 1.

## How a ship gets in and out

1. It asks for a dock. The search takes **pads only** (`417280` always passes "no storage" to the filter `5339d0`): a pad that takes its size, free, with
   docking allowed. None there: the request waits or is refused.
2. Once landed it stays on the pad. Is the pad wanted by a waiting ship, a docked one is moved into a hangar of its size with room left
   (`418ce0`, `4185d0`); with an `external` pad that is on screen the lift or hatch animation plays, otherwise it happens at once.
3. To leave, it is brought back to a free pad of its size (`417b60`), else it queues for one.

Room left: `capacity` = 0, or fewer ships in it than `capacity` (`53e5f0`). The number shown for a ship is the sum over all its hangars of a size (`4178c0`).

So a hangar without a pad of the same size is of no use, and more room does not make landing faster: the pads do that.
The scripts count the same way: a carrier calling its fleet back adds free pads and `shipstorage.free` (`lib.recall.subordinates.xml`).

## How a ship finds its way to the pad

From `aiscripts/order.dock.xml` and `move.undock.xml` (9.00); what the engine does inside `<dock>` was not looked at.

1. It flies near the target and asks for a dock. A waypoint path of the *ship* (tags `entrypath` + `start`, for the dock's group) comes first; none of the
   dock files looked at has one.
2. The dock area then offers one of: a path tagged `dockpath`, one tagged `entrypath`, an `entrypos`. With an entry path or position, the script
   switches the avoidance of big objects off ("from this point, there should be line of sight to the todockpos"); without, it stays on until step 3.
3. `move_docking` takes it to the bay's connection tagged `todock`, then `<dock>` onto the pad. Nothing plans a way around the hull here: the line from
   that point to the pad has to be free.
4. Leaving: `<undock>`, `move_undocking` to the connection tagged `launchpos` (or along the `dockpath`), then `exitpath` or `exitpos`, if any.

A `dockpath` stands in the dock area's component, `<layers><layer><waypoints>`: each `<waypoint>` has a name, a position, the bay's `group`, the tags
`dockpath` and, on the first and last, `start` and `end`; `<links><link ref>` names the next one. Fewer than two are refused with a message (`811530`), which
collects them per group; the scripts ask for the group of the bay (`grouptag`). The game's lead past the bays from behind to ahead of a carrier.
Bays without a group get one from X4Kit with their first path. Points and paths made with X4Kit are **not tried in the game**.

## What the ships have

At most one hangar per size and ship, and every ship with a hangar has pads or launch tubes of that size, too. Two have tubes only
(`ship_tfm_xl_carrier_02_a` and `_b`, 18 each).

A launch tube is a pad that throws the ship out: `external="1"` with `undock/@speed`. With `allow="0"` ships only leave by it; the Xenon's has
`allow="1"` and lets them in as well.

| Class | S hangar | M hangar | neither |
| --- | --- | --- | --- |
| XL (42) | 37 | 35 | 5 |
| L (70) | 69 | 3 | 1 |
| M (73) | 8 | 0 | 65 |

## Adding a pad to a ship

Test mod on 9.00, a game start with an Eclipse (S, no pad of its own; no S ship of the game has one) and a Behemoth (L):

- The ship's component gets a connection with `tags="dockarea"` and an offset; the macro hangs a `dockarea_*` macro of the game on it
  (`dockarea_arg_s_ship_01_macro`, `connection="Connection01"`). All variants of the hull share the component, each macro hangs its own pad.
- A hangar is a second connection, `tags="dockingbay"`, with a `shipstorage_*` macro (`connection="object"`); its place does not matter.
- **S and XS ships as carriers:** the orders `DockAt` and `DockAndWait` (`aiscripts/order.dock.xml`, `order.dock.wait.xml`) take only stations and
  ships of the classes M, L and XL as a destination for small ships. The test mod adds `class.ship_s` to both; whether it works without was not tried.

X4Kit writes the same (ENTITIES.md, "Landing pads"). A bay's model reaches below its floor: 30 m (S), 115 m (M).

Of the 13 pads the game's ships have, only `dockarea_arg_s_ship_01` has a single landing place (S); every M place shares its pad with others.

The report is about the test as a whole ("worked splendidly"); pads for M ships and other makers' pads were not part of it.

Colossus (`ship_arg_xl_carrier_01_a`): 8 S pads, 10 S launch tubes, 4 M pads, room for 28 S and 8 M.
