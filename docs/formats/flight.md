# How ships fly and guns fire

## Status

- Top speed, acceleration, turn rate from thrust, drag, mass and inertia: **code** (X4.exe 9.00, `scripts/re/exe/`), the same as in
  Egosoft's modding guide (JPMFlight, 2025-02) and Roguey's page on engines; not measured in the game by X4Kit.
- Damage per second in a burst: **code**. Sustained: the game's way with cooling between shots added; the sums below give the published figures of 12 S guns
  (9.00 values) within 1 (burst) and 1.5 (sustained). `frontend/src/play.test.ts` holds them.
- Values between a curve's points, `jerk` (how long a push takes to set in): **code**. That `ratio` stretches the end of a push: **inferred**
  from that sum. Boost and travel ramps: **code** ("Boost and travel" below), the start of travel **simplified** in the preview.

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
| travel | `charge` seconds to start, then evenly by top speed · T / `attack` a second (below) |
| turn rate [°/s], its acceleration | thruster yaw / drag yaw, thruster yaw / inertia yaw (pitch, roll alike) |

`decelerationcurve` (engine) multiplies the braking, `steeringcurve` (ship, else its class in `libraries/defaults.xml`) the
turn rate. Their positions: 0 to 1 is the usual top speed, 1 to 2 boost, 2 to 3 travel; with boost the faster one, the
other way round. `steeringcurve` runs in straight lines between its points and keeps the end value outside them (`14e02f0`; **code**).
`decelerationcurve` and `strafecurve` are read in **steps**, with nothing in between: below a point's position that point's value
counts, from the last point on the last value (`6a0470`, `6a0510`; **code**).

The dust that passes the ship is slower than the figures: at most 0.8 ship radii a second at top speed, boost and travel by the
root of what they add (`drift`). In true proportion a fighter's is only flicker.

The preview does not wait for `charge`: the ship gains speed at once and reaches the travel speed after the same time. In the game it keeps its usual speed until the drive is charged.

Sideways the game allows at most `strafespeedlimit` (0.95) of the forward speed and `strafeacclimit` (1.25) of the forward
acceleration (`<spaceflight>` in `libraries/parameters.xml`; **code**).

### Boost and travel

What moves the ship (X4.exe 9.00, `7d5e10`, called from `6dc730`; **code**). T is the drive's `thrust` times the ship's mod:

- **Travel, charging** for `charge` seconds: the usual top speed.
- **Travel, on**: the limit is at once top speed · T (`6d9b90`), the ship flies at least top speed · `startthrust` (`6d9b40`), and speeds up
  **evenly** by top speed · T / max(1, `attack`) (`6d9be0`); below the usual top speed by the usual acceleration when that is more. So from
  the usual top speed to the travel speed in `attack` · (1 - 1/T) seconds. Jerk: `forward_travel`.
- **Travel, off**: the usual limit at once; the ship brakes as usual, times `coast`, for up to `release` seconds (`6d9c80`, `6dbb60`).
- **Boost**: the limit is top speed · `thrust` (`6d8bc0`), the acceleration the larger of the usual and that of the boost (`6d8c20`).
- A throttle above 1 is a mode (`ea77f0`, `d8c770`): 1 boost, 2 travel on or charging, 3 highway.

Beside that the game keeps a factor on the top speed for each drive, 1 when it is off (`54e230`, `54e450`; **code**). It does not set the
speed: it serves the running out, the stopping distance (`6de790`) and the effects.

- **Start** of travel, after `charge` seconds (`54da10`): the factor is `startthrust`, or the speed the ship has as a share of its top speed when
  that is more, but never above T.
- **On**: it grows by (T - 1) / `attack` a second, a **straight line**, so from 1 to T in just `attack` seconds. The most is
  max(1, (throttle - 1) · T), which is T while travelling.
- **Off**: it falls by (T - 1) / `release` a second down to 1. With `attack` or `release` 0 it jumps.
- **Boost** is the same with its own `thrust`, `attack` and `release`; it stays on for `duration` (`54cfb0`).
- `coast` of either multiplies the forces while the factor falls (`6dbb60`).
- Not given, `thrust` and `startthrust` are 1 and the times 0; for `<boost>` `attack` and `release` are 1 (`54ffd0`). A ship's
  `<travelfactors>` multiplies the values, for thrust what is above 1: (T - 1) · factor + 1.

Example `engine_arg_s_travel_01_mk1`: charge 4 s, T 19.72, attack 34.2 s, release 30 s: the factor grows by 0.547 a second, the ship by 0.577
top speeds a second, the travel acceleration of the encyclopedia (`50c390`).

### Jerk

`<jerk>` of the ship macro, else of its class and then of `ship` in `libraries/defaults.xml`. Three sets for forward: `forward`,
`forward_boost`, `forward_travel` (`accel`, `decel`, `ratio`; a drive without values uses `forward`), and `strafe`, `angular`
(`value`, `ratio`). It counts when the ship has `<jpm allow="true">`, which `defaults.xml` sets for all ships; `<oldjerk>` is for
the model before that and is not used then. An `accel` below -10 counts as not there.

With a: acceleration, v: top speed (of the drive in use), x: `accel` or `decel` (0 to 1), r: `ratio` (`e960d0`, `1192460`; **code**):

    slowest = max(0.1, v / a / (2.0760443 · (0.6008836 + 0.3991164 · r)))
    seconds until the push is all there = slowest + (0.1 - slowest) · x
    jerk [m/s³] = a / those seconds

So x = 1 is a push within 0.1 s, and a small x is felt most on ships that take long to reach their top speed. The bracket is close to
(1 + r) / 2, the jerk at the start of a push that fades r times more slowly than it came: that is how the preview flies it. The
solver that turns it into motion is a library inside X4.exe and was not followed further.

Not in the preview: `jerk` of the travel drive, of strafing and of turning.

Left out: strafe limits, boost `attack` / `release` / `coast`, `strafe`, the pilot's skill, equipment mods, damage.

## Guns

The gun's macro names its projectile (`<bullet class>`), which holds damage, rate, clip and heat per shot; the gun's own
holds the cooling.

- One shot: (`damage/@value` + `@hull` + the larger of `@shield` and `@noshield`, with those of `areadamage` and `explosiondamage`)
  · `amount` · `barrelamount`. A beam (`attach="1"`): that much a second, for its `lifetime` (default 1).
- Interval: `reload/@time`, or 1 / `reload/@rate`; a beam's at least its lifetime; `chargetime` is added for every shot. After a clip
  (`ammunition/@value`) comes `ammunition/@reload` instead, but never less than the interval.
- Burst: shots per second · damage. The game counts at most as many barrels as the gun has muzzles, and at least one (`81f910`, **code**): connections of its component tagged `laser`, for a
  missile launcher or turret `rocket`, for a bomb launcher `bomb`, no other tag. The shot itself makes `amount` · that many projectiles, one after the other from the muzzles (its loop calls `8186d0`), and heat
  (`81f610`) and the encyclopedia take the same number. So does X4Kit (`count_muzzles`). None of the 282 guns of 9.00 has fewer (data), a mod's can: a turret with 8 projectiles, 2 barrels and one muzzle shows half in the encyclopedia (**game**, a user's reading; X4Kit gives the same figure with that mod).
- What is in the way (**code**, not tried in the game). A turret takes a target only if a ray from its present muzzle, in the pose it stands in, meets nothing of
  its own object on the way and does meet the target (`80c040` -> `81ac10` -> `525b70`). Just before each shot it casts another one from the muzzle, along the barrel or to
  the target (`816e40`): it fires only if that meets the target first. The muzzle moves on after each barrel's projectiles (`817e40` -> `7c6ff0`, round all of them); without a
  shot only when the aim is off and the gun's muzzles point different ways (macro `+0x7b8`, set in `81f910`). So a muzzle behind the ship's own hull is not skipped: the gun
  waits there. X4Kit's field of fire counts a direction as blocked when any muzzle is.
- Heat: `heat/@value` for every projectile (`amount` · `barrelamount`), a beam's a second, only while it burns (`816620`: asked for while its projectile hangs on the gun), so not in the pauses of one that pulses; `heat/@initial` for the first shot,
  and again for every one that is charged. Both times the ship's `modifiers/weapon/@heat`, cut to whole numbers. Not written: overheats at
  10000, `coolrate` 200, `reenable` 7500, `reload/@rate` 1; without `cooldelay` the longer of clip reload and interval (a beam 0.1 s).
- N guns with heat on a ship cool at `coolrate` / (1 + 0.32 · (N − 1)) (`parameters.xml`, `coolingpenalty`).
- Sustained: one round from cold to overheated, then silent for `cooldelay` + `overheatcooldelay` + `overheat` / `coolrate`. Between
  shots it cools once `cooldelay` has passed (so a long clip reload cools it). The game's own figure
  leaves this cooling out, so it is lower for slow guns; players' tables have it. In a fight a gun fires again from `reenable` on, before it is cold.
- Range: `range` with `scale="1"` or without a speed, else `speed` · `lifetime` (default 1). A missile's is its `range` as written (the same reader `d4a470`, the same field); it is gone after `lifetime` (`352bd0`).

The encyclopedia's sustained figure (`81f820`): `burst` · (charge + hot) / (hot + cool), hot = overheat / average heat a second. "How it fires" shows it
where it differs from X4Kit's own (70 of 283 guns); burst figures agree for all. It reckons as if a pulsed beam burned on.
Left open: whether a beam with `chargetime` heats while it loads up without `heatwhilecharging="0"` (both of the game's have it). `reload/@timediff` is left out (at most 0.003 s).

## A hit

X4.exe 9.00 `51f910` (8.00 `4be540`, the same sharing out): code. S = shield now, m = share of an area's damage.

- The shield takes min(S, m · (`value` + `shield`)). The hull takes m · `hull` always, also through a full shield; what the breaking shot has left,
  at most m · `value`; and m · `noshield` on top once the shield is at 0.
- Only generators whose connection has no `group` cover the hull; one in a group covers the turrets or engines of that group. Capacity and rate add
  up, the delay is the average, each times the ship's `modifiers/shield` (9.00).
- Every hit starts the delay again, unless its `shielddisruption` is lower than the generator's `disruptionstability` (L and XL: 10): then the
  shield recharges under fire (9.00).

`frontend/src/combat/endurance.ts` adds this up over the rounds of a gun; the page spreads the pauses for cooling evenly (`holdsEvenly`), for the seconds would leap by a whole pause else. Left out: the parts of a shot (so up to one shot off), crew, equipment mods.

Area damage (`87c4a0`, reader `87bc40`) comes from the `<areadamage range falloff duration>` of the impact or explosion **effect** in effects.xml, 9.00; one
without it causes none. Share = 1 − distance / range · falloff, by the distance to the target's bounding box, nothing beyond the range; a direct hit takes all
of it, spread over `duration`. Every group of shields and every part takes its own. 8.00 was not read here: its data has range and falloff at the projectile.
The difficulty does not scale damage: neither `51f910`, `51fdf0` (a factor for asteroids only) nor `51d690` asks for it.

## 8.00

The same sums (code, counterparts found in the 8.00 exe) but for these; `rules.before9` in `play.ts` follows the version of the open game:

| | 9.00 | 8.00 |
| --- | --- | --- |
| Strafing | at most 0.95 of the top speed | no limit |
| Cooling between shots | after `cooldelay` | after the longer of clip reload and interval, so never while firing |
| Cooling once overheated | `cooldelay` + `overheatcooldelay` | `cooldelay` |
| N guns with heat | `coolrate` / (1 + 0.32 · (N − 1)) | `coolrate` / N |
| Encyclopedia, gun with a clip | the clip's reload instead of the interval | on top of it, so 75 of 273 guns are listed too low |
| Shield under fire | see above | every hit starts the delay again |
| Ship's factors for shields and weapon heat | yes | no |

Unlike the game: drones (`jpm allow="0"`, 75 in 9.00) fly by an older sum with `oldjerk` (seconds until a push is there; the files give none, so the exe's defaults, 1 s for the push forward), X4Kit by the usual one. The stopping distance is followed
moment by moment; the autopilot's own estimate (`6de790`, steps of 0.5 s, no jerk) is up to a fifth longer.
