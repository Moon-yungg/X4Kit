// How a ship flies and its guns fire, worked out from the game's values (host model.play). The top speeds, turn rates and
// the damage per second are the game's own sums (docs/formats/flight.md), and so is how gently a push sets in ("jerk");
// the start of the travel drive and turning are simplified.
export type Numbers = Readonly<Record<string, number>>;
export type Curve = readonly (readonly [number, number])[];

// what X4 before 9.00 reckons differently (docs/formats/flight.md, "8.00"); game.ts sets it by the game that is open
export const rules = { before9: false };

export interface Shot {
  macro: string;
  missile: boolean;
  attached: boolean;  // a beam
  speed?: number; lifetime?: number; range?: number; amount?: number; barrelamount?: number; chargetime?: number; angle?: number;
  scaled?: boolean;  // stretched to its range
  clip?: number; clip_reload?: number;
  rate?: number; time?: number;
  heat?: number; heat_initial?: number;
  damage_value?: number; damage_shield?: number; damage_hull?: number;
  damage_noshield?: number;  // on top of damage_hull once the shield is down
  disruption?: number;
}
export interface PlayItem {
  macro: string;
  name?: string;
  class: string;
  values: Numbers;  // under the names of its entity form
  braking?: Curve;
  muzzles?: number;  // of a gun's model
  shot?: Shot | null;
}
export interface PlayData {
  macro: string;
  class: string;
  type?: string;  // what it is for: "fighter", "freighter"
  ship?: Numbers;
  steering?: Curve;
  jerk?: Numbers;  // what the ship itself does not say, from its class
  engines?: number;  // places for one
  items: Record<string, PlayItem | null>;
  thrusters: PlayItem[];
}

export interface Flight {
  speed: number; acceleration: number;
  reverse: number; braking: number;   // m/s, m/s²
  boost: number; boostAcceleration: number; boostTime: number; boostRecharge: number;  // 0 without
  travel: number; travelCharge: number; travelAttack: number;  // attack: seconds from the usual top speed to the travel speed
  yaw: number; pitch: number; roll: number;                   // °/s
  yawAcc: number; pitchAcc: number; rollAcc: number;          // °/s²
  strafe: number;
  brakingCurve: Curve; steering: Curve;
  jerk: { accel?: Jerk; decel?: Jerk; boost?: Jerk };
}
// `value` 0 to 1: how suddenly a push sets in; `ratio`: how many times more gently it ends
export interface Jerk { value: number; ratio: number }

const per = (a: number | undefined, b: number | undefined) => (a && b && b > 0 ? a / b : 0);

// `engines`: what hangs in the places for one, empty places left out
export function flightOf(ship: Numbers, engines: readonly PlayItem[], thruster: PlayItem | null, steering: Curve = []): Flight | null {
  if (!engines.length || !ship.mass) return null;
  const sum = (key: string) => engines.reduce((n, e) => n + (e.values[key] ?? 0), 0);
  const forward = sum("thrust_forward"), back = sum("thrust_reverse");
  const e = engines[0].values, j = thruster?.values ?? {};
  const turn = (way: string) => (j[`thrust_${way}`] ?? 0) + sum(`thrust_${way}`);  // (drones and space suits turn by their engines)
  const jerk = (value: string, ratio: string): Jerk | undefined => (ship[value] === undefined ? undefined : { value: ship[value], ratio: ship[ratio] ?? 1 });
  // (a push below 1 counts as 1: X4.exe `7d5e10`, `6d9b90`)
  const least1 = (v: number | undefined) => Math.max(1, v ?? 1), boosts = (e.boost_duration ?? 0) > 0, travels = e.travel_thrust !== undefined, travelThrust = travels ? least1(e.travel_thrust) : 0;
  const speed = per(forward, ship.drag_forward), acceleration = per(forward, ship.mass) * (ship.acc_forward ?? 1);
  return {
    speed, acceleration,
    reverse: per(back, ship.drag_reverse), braking: per(back, ship.mass) * (ship.acc_reverse ?? 1),
    boost: boosts ? speed * least1(e.boost_thrust) : 0, boostAcceleration: boosts ? acceleration * least1(e.boost_acceleration) : 0,
    boostTime: e.boost_duration ?? 0, boostRecharge: e.boost_recharge ?? 0,
    travel: speed * travelThrust, travelCharge: e.travel_charge ?? 0,
    // (the push is top speed * thrust / attack all the way: X4.exe 9.00 `6d9be0`)
    travelAttack: travelThrust > 1 ? Math.max(1, e.travel_attack ?? 0) * (1 - 1 / travelThrust) : 0,
    yaw: per(turn("yaw"), ship.drag_yaw), pitch: per(turn("pitch"), ship.drag_pitch), roll: per(turn("roll"), ship.drag_roll),
    yawAcc: per(turn("yaw"), ship.inertia_yaw), pitchAcc: per(turn("pitch"), ship.inertia_pitch), rollAcc: per(turn("roll"), ship.inertia_roll),
    strafe: Math.min(per(turn("strafe"), ship.drag_horizontal), rules.before9 ? Infinity : 0.95 * speed),  // (parameters.xml, strafespeedlimit)
    brakingCurve: engines[0].braking ?? [], steering,
    jerk: {
      accel: jerk("jerk_forward_accel", "jerk_forward_ratio"), decel: jerk("jerk_forward_decel", "jerk_forward_ratio"),
      boost: jerk("jerk_boost_accel", "jerk_boost_ratio"),
    },
  };
}

// a curve's value: straight between its points, level before the first and after the last
export function onCurve(curve: Curve, at: number): number {
  if (!curve.length) return 1;
  if (at <= curve[0][0]) return curve[0][1];
  for (let i = 1; i < curve.length; ++i) {
    const [x0, y0] = curve[i - 1], [x1, y1] = curve[i];
    if (at <= x1) return x1 > x0 ? y0 + ((y1 - y0) * (at - x0)) / (x1 - x0) : y1;
  }
  return curve[curve.length - 1][1];
}

// the braking curve goes in steps: the value of the first point the speed is still below (X4.exe `6a0470`)
export const inSteps = (curve: Curve, at: number): number => (curve.length ? (curve.find(([x]) => at < x) ?? curve[curve.length - 1])[1] : 1);

// where a speed stands for the curves: up to the usual top speed 0 to 1, up to the slower of boost and travel 1 to 2, up to
// the faster one 2 to 3 (X4.exe `6daeb0`, with its own numbers for a ship that lacks one or where both are close)
export function band(f: Flight, v: number): number {
  const top = Math.max(f.speed, 1e-6), a = Math.max(top, f.boost), b = Math.max(top, f.travel), same = (x: number, y: number) => Math.abs(x - y) < 1e-4;
  let low = Math.min(a, b), high = Math.max(a, b);
  if (!same(top, low)) low = 0.85 * high < low ? Math.max((high + top) / 2, 0.85 * high) : low;
  else if (!same(low, high)) low = (high + top) / 2;
  else [low, high] = [1.25 * top, 1.5 * top];
  if (v < top) return Math.max(0, v) / top;
  if (v < low) return 1 + (v - top) / (low - top);
  return v < high ? 2 + (v - low) / (high - low) : 3;
}

export interface Steer {
  throttle: number;  // -1 to 1 of its top speed
  yaw: number; pitch: number; roll: number;  // -1 to 1; right, up and clockwise are positive
  boost?: boolean;
  travel?: boolean;
}
export interface Motion {
  speed: number;
  push: number;  // m/s², what it gains (or loses) right now
  yaw: number; pitch: number; roll: number;  // °/s
  boost: number;   // seconds of it left
  charge: number;  // seconds the travel drive is on
  boosting: boolean; travelling: boolean;
}
export const atRest = (f: Flight): Motion => ({ speed: 0, push: 0, yaw: 0, pitch: 0, roll: 0, boost: f.boostTime, charge: 0, boosting: false, travelling: false });

const toward = (v: number, to: number, by: number) => (v < to ? Math.min(to, v + by) : Math.max(to, v - by));

// seconds until a push of `acc` m/s² is all there, on the way to a top speed (X4.exe 9.00 `1192460`, the constants are its own)
export function setsInAfter(j: Jerk, top: number, acc: number): number {
  const least = 0.1, slowest = Math.max(least, top / acc / (2.0760443 * (0.6008836 + 0.3991164 * j.ratio)));
  return slowest + (least - slowest) * j.value;
}

// speed and push a moment later: the push grows to `acc` and fades in time to be gone at `goal`
function gain(speed: number, push: number, goal: number, acc: number, top: number, j: Jerk | undefined, dt: number): [number, number] {
  const way = goal - speed, side = Math.sign(way);
  if (!way || !acc) return [speed, 0];
  if (!j || !top) return [toward(speed, goal, acc * dt), side * acc];
  const grows = acc / setsInAfter(j, top, acc), fades = grows / Math.max(j.ratio, 0.01);
  const wanted = Math.min(acc, Math.sqrt(2 * fades * Math.abs(way)));
  const now = Math.min(wanted, push * side + grows * dt) * side, next = speed + ((push * side > wanted ? now : (push + now) / 2)) * dt;
  return (goal - next) * side <= 1e-3 * top * Math.min(1, dt) ? [goal, 0] : [next, now];
}

// a moment later (dt well under a second)
export function fly(f: Flight, m: Motion, s: Steer, dt: number): Motion {
  // boost starts with a tenth of its time in store and runs until it is let go or empty
  const boosting = !!s.boost && f.boost > 0 && (m.boosting ? m.boost > 0 : m.boost > f.boostTime * 0.1);
  const charge = s.travel && f.travel > 0 && !boosting ? m.charge + dt : 0;
  const travelling = charge > 0;
  const goal = travelling ? f.travel : boosting ? f.boost : s.throttle >= 0 ? f.speed * s.throttle : f.reverse * s.throttle;
  // The game flies at its usual top speed until the drive is charged and then speeds up evenly. Here it gains speed from the first moment and is there after the same time:
  // what is left of the charge once it has its usual top speed goes into the rise
  const rise = f.travelAttack + Math.max(0, f.travelCharge - runUp(f).time);
  const up = travelling && m.speed >= f.speed * 0.99 && rise ? (f.travel - f.speed) / rise : boosting ? f.boostAcceleration : f.acceleration;
  const down = (f.braking || f.acceleration) * inSteps(f.brakingCurve, band(f, m.speed));
  const agile = onCurve(f.steering, band(f, m.speed));
  const faster = goal > m.speed && m.speed >= 0;
  // (while travelling its own jerk would only soften the first of many seconds: left out)
  const [speed, push] = gain(m.speed, m.push, goal, faster ? up : down, boosting && faster ? f.boost : f.speed,
    !faster ? f.jerk.decel : travelling && m.speed >= f.speed * 0.99 ? undefined : boosting ? f.jerk.boost : f.jerk.accel, dt);
  return {
    speed, push,
    yaw: toward(m.yaw, f.yaw * s.yaw * agile, f.yawAcc * dt),
    pitch: toward(m.pitch, f.pitch * s.pitch * agile, f.pitchAcc * dt),
    roll: toward(m.roll, f.roll * s.roll * agile, f.rollAcc * dt),
    boost: boosting ? Math.max(0, m.boost - dt) : Math.min(f.boostTime, m.boost + (f.boostRecharge ? (dt * f.boostTime) / f.boostRecharge : 0)),
    charge, boosting, travelling,
  };
}

// How fast the dust passes, in m/s: a fighter does 16 times its own size a second and more, which on a screen is only
// flicker. So no faster than its size (`radius`) allows at its top speed, and boost and travel by the root of what they add
export function drift(speed: number, top: number, radius: number): number {
  const share = top > 0 ? Math.abs(speed) / top : 0;
  return Math.sign(speed) * Math.min(Math.abs(speed), radius * 0.8 * (share > 1 ? Math.sqrt(share) : share));
}

// from a stand to (nearly) the top speed and back to a stand
const runs = new WeakMap<Flight, { time: number; distance: number }>();  // `fly` asks at every step
export function runUp(f: Flight): { time: number; distance: number } {
  let r = runs.get(f);
  if (r) return r;
  r = { time: 0, distance: 0 };
  const dt = 1 / 120;
  for (let v = 0, push = 0; f.acceleration && f.speed && v < f.speed * 0.99 && r.time < 600; r.time += dt) {
    const [next, now] = gain(v, push, f.speed, f.acceleration, f.speed, f.jerk.accel, dt);
    r.distance += ((v + next) / 2) * dt;
    [v, push] = [next, now];
  }
  runs.set(f, r);
  return r;
}
export function braking(f: Flight, from: number): { time: number; distance: number } {
  let v = from, time = 0, distance = 0;
  const dt = 1 / 120, none = { throttle: 0, yaw: 0, pitch: 0, roll: 0 };
  if (!(f.braking || f.acceleration)) return { time: 0, distance: 0 };
  let m: Motion = { ...atRest(f), speed: v };
  while (v > 0 && time < 600) {
    m = fly(f, m, none, dt);
    distance += ((v + m.speed) / 2) * dt;
    v = m.speed;
    time += dt;
  }
  return { time, distance };
}
// half a turn on the spot, starting and ending still
export function halfTurn(rate: number, acc: number, degrees = 180): number {
  if (!rate || !acc) return 0;
  const ramps = rate ** 2 / acc;  // degrees both ramps take
  return ramps >= degrees ? 2 * Math.sqrt(degrees / acc) : degrees / rate + rate / acc;
}

const kFlight = /^(mass|drag_|inertia_|acc_|jerk_)/;
export const flightKeys = (v: Numbers): Numbers => Object.fromEntries(Object.entries(v).filter(([k]) => kFlight.test(k)));
// the host's numbers hold the saved changes: a value the game does not have must not stay from there
export const withoutForm = (v: Numbers): Numbers => Object.fromEntries(Object.entries(v).filter(([k]) => !kFlight.test(k)));

// --- guns

// a gun with the values of its form laid over its projectile's (keys: core/src/entities/ships.cpp, section "shot"). The
// form holds all of them, so one that is not in `values` is not in the file
export function withShot(item: PlayItem, values: Numbers): PlayItem {
  if (!item.shot || !Object.keys(values).some((k) => /^(shot|missile)_/.test(k))) return item;
  const v = (key: string) => values[key], kind = item.shot.missile ? "missile" : "shot";
  const damage = (of: string) => (v(`${kind}_${of}`) ?? 0) + (v(`area_${of}`) ?? 0);
  return {
    ...item,
    shot: {
      ...item.shot,
      speed: v("shot_speed"), lifetime: v(`${kind}_lifetime`), range: v(`${kind}_range`), amount: v(`${kind}_amount`), barrelamount: v(`${kind}_barrels`),
      chargetime: v("shot_charge"), angle: v("shot_angle"), clip: v("shot_clip"), clip_reload: v("shot_clip_reload"), rate: v("shot_rate"), time: v("shot_time"),
      heat: v("shot_heat"), heat_initial: v("shot_heat_initial"),
      disruption: Math.max(v("shot_disruption") ?? 0, v("missile_disruption") ?? 0),
      damage_value: damage("damage"), damage_shield: damage("shield"), damage_hull: damage("hull"), damage_noshield: noShieldOf(kind, v),
    },
  };
}

// (only a projectile's own damage has it in the form)
const noShieldOf = (kind: string, v: (key: string) => number | undefined) => (kind === "shot" ? v("shot_noshield") : undefined);

export interface Cooling {
  limit: number; reenable: number; rate: number;
  first: number;                   // what the first shot adds
  between: number; after: number;  // seconds of silence before it cools, and those once it has overheated
}
// how a beam goes: it loads up for `charge` seconds, burns for `life` and pauses until its interval is over. Only while it burns it
// heats (X4.exe `816620`: `heat` a second, asked for while its projectile exists)
export interface Burn { life: number; charge: number; first: number; again: boolean; heat: number }
export interface Fire {
  cooling: Cooling;
  listed: { burst: number; sustained: number };  // what the game's encyclopedia says
  damage: number;      // of one shot, all its pellets, hull and shield damage together; a beam's while it burns once
  burst: number;       // damage a second until it is hot
  sustained: number;   // over whole rounds of heating up and cooling down
  shield: number;      // of `burst`, what shields and hull take
  hull: number;
  perSecond: number;   // shots
  interval: number;    // between two of one clip
  heat: number;        // that one shot adds
  clip: number;        // 0: no pause for reloading
  clipReload: number;
  range: number; speed: number; flight: number;  // m, m/s, seconds to its range
  hot: number;         // seconds of fire until it overheats; 0: never
  cool: number;        // seconds it is silent then, until it has cooled down
  beam: boolean; missile: boolean;
  burn?: Burn;         // of a beam
  parts: { value: number; shield: number; hull: number; noshield: number };  // of `burst`, as the file has them: how a hit is shared out needs all four (combat/endurance.ts)
}

// `aboard`: how many main guns with heat the ship carries, and its factor for their heat
export function fireOf(gun: PlayItem, aboard: { guns?: number; heat?: number } = {}): Fire | null {
  const b = gun.shot;
  if (!b) return null;
  // (no more barrels fire than the model has muzzles, X4.exe 9.00 `81f910`)
  const pellets = Math.max(1, b.amount ?? 1) * Math.max(1, Math.min(b.barrelamount ?? 1, gun.muzzles ?? Infinity));
  // (a bullet's own `value` hurts both; `shield` and `hull` come on top)
  const beam = b.attached, life = b.lifetime ?? 1;
  // a beam's damage and heat are for a second, and it burns for its lifetime (the game's own sum, docs/formats/flight.md)
  const times = pellets * (beam ? life : 1), extra = Math.max(b.damage_shield ?? 0, b.damage_noshield ?? 0);  // (never both: one needs a shield, the other none; X4.exe `52a220`)
  const value = b.damage_value ?? 0, damage = (value + (b.damage_hull ?? 0) + extra) * times;
  const reload = b.time || 1 / (b.rate || 1);
  const pause = beam && reload > 0 ? Math.max(reload, life) : reload, charge = Math.max(0, b.chargetime ?? 0);
  const interval = pause + charge;
  const shots = interval > 0 ? 1 / interval : 0;
  const clip = b.clip && b.clip > 0 && b.clip_reload ? b.clip : 0;
  const clipReload = clip ? Math.max(pause, b.clip_reload!) + charge : 0;  // (never shorter than between two shots)
  const perSecond = clip ? clip / ((clip - 1) * interval + clipReload) : shots;
  const speed = b.speed ?? 0, range = b.range && (b.attached || b.scaled || !(speed > 0)) ? b.range : speed * (b.lifetime ?? 1);
  const burst = damage * perSecond;
  // the heat of the first shot comes again with each that is loaded up, and with each burst of a beam that goes out between
  const again = charge > 0, factor = rules.before9 ? 1 : (aboard.heat ?? 1), first = Math.trunc((b.heat_initial ?? 0) * factor);
  // (a beam's: for each second)
  const heat = Math.trunc((b.heat ?? 0) * factor) * pellets + (again ? first : 0);
  const g = gun.values, cooldelay = g.cooldelay ?? 0, slow = beam ? 0.1 : Math.max(b.clip_reload ?? 0, reload), between = !rules.before9 && cooldelay > 0 ? cooldelay : slow;
  const cooling: Cooling = {
    limit: g.overheat ?? 10000, reenable: g.reenable ?? 7500, first: again ? 0 : first,
    rate: (g.coolrate ?? 200) / (rules.before9 ? Math.max(1, aboard.guns ?? 1) : 1 + 0.32 * Math.max(0, (aboard.guns ?? 1) - 1)),  // (parameters.xml, coolingpenalty)
    between, after: rules.before9 ? cooldelay : between + (g.overheat_cooldelay ?? 0),
  };
  const burn = beam ? { life, charge, first, again, heat: heat - (again ? first : 0) } : undefined;
  const { hot, cool, fired } = heatRound(cooling, heat, interval, clip, clipReload, burn);
  // the encyclopedia's sums: averages, without the cooling between shots (X4.exe `81f820`)
  const average = interval + (clip ? (rules.before9 ? (clip > 1 ? b.clip_reload! : 0) : Math.max(0, b.clip_reload! - pause)) / clip : 0), plain = average > 0 ? damage / average : 0;
  const till = heat > 0 && cooling.rate > 0 ? ((cooling.limit - cooling.first) / heat) * (beam ? 1 : average) : 0, silent = cooldelay + (rules.before9 ? 0 : (g.overheat_cooldelay ?? 0)) + cooling.limit / cooling.rate;
  return {
    damage, burst, perSecond, interval, heat, clip, clipReload, range, beam, missile: b.missile,
    speed: beam ? 0 : speed || (b.lifetime ? range / b.lifetime : 0), flight: beam ? 0 : speed ? range / speed : (b.lifetime ?? 0),
    hot, cool, sustained: hot ? (fired * damage) / (hot + cool) : burst, cooling, burn,
    listed: { burst: plain, sustained: till > 0 ? (plain * ((rules.before9 ? 0 : charge) + till)) / (till + silent) : plain },
    parts: { value: value * times * perSecond, shield: (b.damage_shield ?? 0) * times * perSecond, hull: (b.damage_hull ?? 0) * times * perSecond, noshield: (b.damage_noshield ?? 0) * times * perSecond },
    shield: (value + (b.damage_shield ?? 0)) * times * perSecond, hull: (value + (b.damage_hull ?? 0) + (b.damage_noshield ?? 0)) * times * perSecond,
  };
}

// one round: from cold until it overheats, then silent until it is cold again. The pause is both delays and the whole
// heat; so the sums of the published tables come out to the last digit (play.test.ts). In a fight it fires again from
// "ready again at" on, hotter.
function heatRound(c: Cooling, heat: number, interval: number, clip: number, clipReload: number, beam?: Burn): { hot: number; cool: number; fired: number } {
  const none = { hot: 0, cool: 0, fired: 0 };
  const { limit, rate, first, between: delay } = c;
  if (!limit || !rate || (!heat && !first) || !interval) return none;
  const cool = c.after + limit / rate;
  if (beam) {
    let have = 0;
    for (let n = 0; n <= 20000; ++n) {
      have += n === 0 || beam.again ? beam.first : 0;
      const till = have >= limit ? 0 : beam.heat > 0 ? (limit - have) / beam.heat : Infinity;
      if (till <= beam.life) return { hot: n * interval + beam.charge + till, cool, fired: n + till / beam.life };
      const cold = Math.max(0, have + beam.heat * beam.life - Math.max(0, interval - beam.life - delay) * rate);
      if (cold === 0 && n > 0) return none;  // (every pause cools it down)
      have = cold;
    }
    return none;
  }
  let have = 0, time = 0;
  for (let n = 1; n <= 20000; ++n) {
    have += heat + (n === 1 ? first : 0);
    if (have >= limit) return { hot: Math.max(time, interval / 1000), cool, fired: n };
    const gap = clip && n % clip === 0 ? clipReload : interval;
    have = Math.max(0, have - Math.max(0, gap - delay) * rate);
    time += gap;
  }
  return none;
}

// a gun as it fires, moment by moment
export class Firing {
  heat = 0;
  overheated = false;
  shots = 0;
  private wait = 0;      // until the next shot
  private quiet = 1e9;   // since the last
  private inClip = 0;
  private phase = 0;     // of a beam: seconds since it began to load up or to burn
  constructor(readonly gun: PlayItem, readonly fire: Fire) {}

  // how far the next shot is loaded, 0 to 1
  get ready() { return this.fire.interval > 0 ? 1 - Math.max(0, this.wait) / Math.max(this.fire.interval, this.fire.clipReload, this.wait) : 0; }
  get limit() { return this.fire.cooling.limit; }

  // the shots of the next dt seconds, as how long ago each left; a beam: one entry while it burns
  step(dt: number, trigger: boolean): number[] {
    const c = this.fire.cooling, out: number[] = [];
    const delay = this.overheated ? c.after : c.between;
    this.quiet += dt;
    if (this.quiet > delay && this.heat > 0) this.heat = Math.max(0, this.heat - Math.min(dt, this.quiet - delay) * c.rate);
    if (this.overheated && this.heat <= c.reenable) this.overheated = false;
    const warm = (more: number) => {
      if (!this.limit) return;
      this.heat = Math.min(this.limit, this.heat + more);
      if (this.heat >= this.limit) this.overheated = true;
    };
    if (this.fire.beam) {
      if (!trigger || this.overheated) {
        this.phase = this.phase > 0 && this.phase < this.fire.interval - dt ? this.phase + dt : 0;  // (the pause runs on; then it starts anew)
        return out;
      }
      const { burn, interval } = this.fire;
      if (!burn || !(interval > 0)) return out;
      const from = burn.charge, till = burn.charge + burn.life, was = this.phase;
      this.phase += dt;
      const lit = Math.min(this.phase, till) - Math.max(was, from);  // seconds of this step it burns
      if (this.phase >= interval) this.phase %= interval;
      if (lit <= 0) return out;
      if (was <= from && (burn.again || this.quiet > c.between)) warm(burn.first);
      warm(lit * burn.heat);
      this.quiet = 0;
      this.shots += lit / burn.life;
      return [0];
    }
    this.wait -= dt;
    while (trigger && !this.overheated && this.wait <= 0 && this.fire.interval > 0 && out.length < 50) {
      const late = Math.min(dt, -this.wait);
      out.push(late);
      ++this.shots;
      this.quiet = late;
      warm(this.fire.heat);
      const reload = this.fire.clip && ++this.inClip >= this.fire.clip;
      if (reload) this.inClip = 0;
      this.wait = -late + (reload ? this.fire.clipReload : this.fire.interval);
    }
    if (this.wait < 0) this.wait = 0;
    return out;
  }
}
