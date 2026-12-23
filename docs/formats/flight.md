# How ships fly and guns fire

## Status

- Top speed, acceleration, turn rate from thrust, drag, mass and inertia: **research**, formulas from Egosoft's modding
  guide (JPMFlight, 2025-02) and Roguey's page on engines; not measured in the game by X4Kit.
- Damage per second, burst and sustained: **research**, strong: the sums below give the published figures of 12 S guns
  (9.00 values) within 1 (burst) and 1.5 (sustained). `frontend/src/play.test.ts` holds them.
- How a ship gets to its speed (jerk, curves between their points, boost and travel ramps): **simplified** in the preview.

Used by "Try out" in the 3D view (`frontend/src/play.ts`, `playStage.ts`, `PlayPanel.tsx`; host `model.play`).

## Flight

Ship macro `<physics mass><inertia/><drag/><accfactors/></physics>`, engine macro `<thrust/><boost/><travel/>`, thruster macro
`<thrust strafe pitch yaw roll>`. n: engines.

| What | Sum |
| --- | --- |
| top speed [m/s] | n · thrust forward / drag forward |
| acceleration [m/s²] | n · thrust forward / mass · accfactors forward |
| backwards | the same with `reverse`; also what brakes |
| boost, travel top speed | top speed · `boost/@thrust`, · `travel/@thrust` |
| boost acceleration | acceleration · `boost/@acceleration` |
| travel | `charge` seconds to start, then `attack` seconds to its top speed |
| turn rate [°/s], its acceleration | thruster yaw / drag yaw, thruster yaw / inertia yaw (pitch, roll alike) |

`decelerationcurve` (engine) multiplies the braking, `steeringcurve` (ship, else its class in `libraries/defaults.xml`) the
turn rate. Their positions: 0 to 1 is the usual top speed, 1 to 2 boost, 2 to 3 travel; with boost the faster one, the
other way round. Straight lines between the points are an assumption.

The dust that passes the ship is slower than the figures: at most 0.8 ship radii a second at top speed, boost and travel by the
root of what they add (`drift`). In true proportion a fighter's is only flicker.

The preview does not wait for `charge`: the ship gains speed at once and reaches the travel speed after the same `charge` +
`attack` seconds. In the game it keeps its usual speed until the drive is charged.

Left out: `jerk`, boost `attack` / `release` / `coast`, `strafe`, the pilot's skill, equipment mods, damage.

## Guns

The gun's macro names its projectile (`<bullet class>`), which holds damage, rate, clip and heat per shot; the gun's own
holds the cooling.

- One shot: (`damage/@value` + `@shield` + `@hull`, with those of `areadamage` and `explosiondamage`) · `amount` · `barrelamount`.
- Interval: `reload/@time`, or 1 / `reload/@rate`. A clip (`ammunition/@value`) takes (value - 1) intervals + `ammunition/@reload`.
- Burst: shots per second · damage. A beam (`attach="1"`) deals its damage once per interval while it burns.
- Sustained: one round from cold to overheated, then silent for `cooldelay` + `overheatcooldelay` + `overheat` / `coolrate`. Between
  shots it cools once `cooldelay` has passed (so a long clip reload cools it). A beam heats by `heat/@initial` when it starts and
  `heat/@value` per interval. In a fight a gun fires again from `reenable` on, before it is cold.
- Range: `range`, else `speed` · `lifetime`.
