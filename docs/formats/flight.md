# How ships fly and guns fire

## Status

- Top speed, acceleration, turn rate from thrust, drag, mass and inertia: **code** (X4.exe 9.00, `scripts/re/exe/`), the same as in
  Egosoft's modding guide (JPMFlight, 2025-02) and Roguey's page on engines; not measured in the game by X4Kit.
- Damage per second in a burst: **code**. Sustained: the game's way with cooling between shots added; the sums below give the published figures of 12 S guns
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

Sideways the game allows at most `strafespeedlimit` (0.95) of the forward speed and `strafeacclimit` (1.25) of the forward
acceleration (`<spaceflight>` in `libraries/parameters.xml`; **code**).

Left out: that, `jerk`, boost `attack` / `release` / `coast`, `strafe`, the pilot's skill, equipment mods, damage.

## Guns

The gun's macro names its projectile (`<bullet class>`), which holds damage, rate, clip and heat per shot; the gun's own
holds the cooling.

- One shot: (`damage/@value` + `@shield` + the larger of `@hull` and `@noshield`, with those of `areadamage` and `explosiondamage`)
  · `amount` · `barrelamount`. A beam (`attach="1"`): that much a second, for its `lifetime` (default 1).
- Interval: `reload/@time`, or 1 / `reload/@rate`; a beam's at least its lifetime; `chargetime` is added for every shot. After a clip
  (`ammunition/@value`) comes `ammunition/@reload` instead, but never less than the interval.
- Burst: shots per second · damage. The game counts at most as many barrels as the gun has muzzles; X4Kit does not look at that.
- Heat: `heat/@value` for every projectile (`amount` · `barrelamount`), a beam's a second; `heat/@initial` for the first shot, and
  again for every one that is charged or beam that went out before.
- Sustained: one round from cold to overheated, then silent for `cooldelay` + `overheatcooldelay` + `overheat` / `coolrate`. Between
  shots it cools once `cooldelay` has passed (so a long clip reload cools it). The game's own figure
  leaves this cooling out, so it is lower for slow guns; players' tables have it. In a fight a gun fires again from `reenable` on, before it is cold.
- Range: `range`, else `speed` · `lifetime`.
