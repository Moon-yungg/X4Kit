import { describe, expect, it } from "vitest";
import { atRest, band, braking, drift, Firing, fireOf, flightOf, fly, halfTurn, inSteps, onCurve, rules, runUp, setsInAfter, withShot, type Motion, type Numbers, type PlayItem, type Shot } from "./play";

const gun = (values: Numbers, shot: Partial<Shot>): PlayItem => ({ macro: "g", class: "weapon", values, shot: { macro: "b", missile: false, attached: false, ...shot } });
const heat = (coolrate: number, cooldelay = 1, reenable = 8000): Numbers => ({ overheat: 10000, cooldelay, overheat_cooldelay: 2, coolrate, reenable });

// values of X4 9.00 (S guns), and what players' tables list for them: damage a second in a burst and sustained
const guns: [string, PlayItem, number, number][] = [
  ["Pulse Laser Mk1", gun(heat(2500), { clip: 3, clip_reload: 0.7, speed: 5000, lifetime: 0.7, heat: 165, rate: 6, damage_value: 36 }), 105, 79],
  ["Pulse Laser Mk2", gun(heat(2500), { clip: 4, clip_reload: 0.7, speed: 5000, lifetime: 0.7, heat: 180, rate: 6, damage_value: 46 }), 153, 112],
  ["Bolt Repeater Mk1", gun(heat(1100), { clip: 66, clip_reload: 3.4, speed: 2100, lifetime: 1.3, heat: 69, rate: 14, damage_value: 18 }), 148, 115],
  ["Bolt Repeater Mk2", gun(heat(1100), { clip: 72, clip_reload: 3.4, speed: 2100, lifetime: 1.3, heat: 69, rate: 14, damage_value: 26 }), 221, 167],
  ["Beam Emitter Mk1", gun(heat(1700), { attached: true, range: 4600, lifetime: 1, heat: 1200, heat_initial: 1000, time: 1, damage_value: 82, damage_shield: 28 }), 110, 50],
  ["Beam Emitter Mk2", gun(heat(1700), { attached: true, range: 5000, lifetime: 1, heat: 1200, heat_initial: 1000, time: 1, damage_value: 120, damage_shield: 40 }), 160, 73],
  ["Plasma Cannon Mk1", gun(heat(1000, 1.8), { speed: 1200, lifetime: 3.8, heat: 2600, time: 2.6, damage_value: 720 }), 277, 161],
  ["Plasma Cannon Mk2", gun(heat(1000, 1.8), { speed: 1200, lifetime: 4.2, heat: 2500, time: 2.4, damage_value: 1000 }), 417, 214],
  ["Shard Battery Mk1", gun(heat(2400, 2), { clip: 8, clip_reload: 5, speed: 1800, lifetime: 1.28, amount: 6, rate: 0.9, damage_value: 48 }), 180, 180],
  ["Burst Ray Mk1", gun(heat(1300), { attached: true, range: 2000, heat: 800, heat_initial: 1800, rate: 1, damage_value: 24, damage_hull: 76 }), 100, 49],
  ["Blast Mortar Mk1", gun(heat(580, 4), { clip: 8, clip_reload: 12, speed: 3000, lifetime: 1.25, heat: 490, time: 0.9, damage_value: 376 }), 164, 164],
  ["Blast Mortar Mk2", gun(heat(580, 4), { clip: 10, clip_reload: 12, speed: 3000, lifetime: 1.25, heat: 490, time: 0.9, damage_value: 434 }), 216, 210],
];

describe("damage a second", () => {
  it.each(guns)("%s", (_, g, burst, sustained) => {
    const f = fireOf(g)!;
    expect(Math.abs(f.burst - burst)).toBeLessThan(1);
    expect(Math.abs(f.sustained - sustained)).toBeLessThan(1.5);
  });
  it("takes over what the form says about the projectile", () => {
    const [, g] = guns[0], form: Numbers = { ...g.values, shot_damage: 72, shot_rate: 6, shot_clip: 3, shot_clip_reload: 0.7, shot_speed: 5000, shot_lifetime: 1.4, shot_heat: 165 };
    const now = fireOf(withShot(g, form))!, was = fireOf(g)!;
    expect(now.burst).toBeCloseTo(was.burst * 2);
    expect(now.range).toBe(7000);
    expect(fireOf(withShot(g, { ...form, shot_damage: 36, area_damage: 36 }))!.burst).toBeCloseTo(now.burst);
    expect(withShot(g, g.values)).toBe(g);  // a form without them: as the file has it
  });
  it("reckons as the game does where guns differ", () => {
    const of = (values: Numbers, shot: Partial<Shot>) => fireOf(gun(values, shot))!;
    // a turret's beam burns 4 of its 11 seconds, and its damage is for each of them
    expect(of({}, { attached: true, range: 8600, lifetime: 4, time: 11, damage_value: 375, damage_shield: 125 }).burst).toBeCloseTo(500 * 4 / 11);
    expect(of({}, { attached: true, range: 1000, lifetime: 3, time: 2, damage_value: 100 }).burst).toBeCloseTo(100);
    // a clip never reloads faster than the gun shoots
    expect(of({}, { clip: 3, clip_reload: 0.5, time: 2.4, barrelamount: 2, damage_value: 367 }).burst).toBeCloseTo(734 / 2.4);
    // no more barrels fire than there are muzzles
    const scatter = gun({}, { amount: 8, barrelamount: 2, time: 1, damage_value: 49 });
    expect([1, 2, 0, undefined].map((muzzles) => fireOf({ ...scatter, muzzles })!.burst)).toEqual([392, 784, 392, 784]);
    // loading up counts for each shot, and so does the heat of the first
    const rail = of(heat(1000), { chargetime: 0.5, time: 3.8, heat_initial: 8000, damage_value: 820 });
    expect(rail.burst).toBeCloseTo(820 / 4.3);
    expect([rail.heat, rail.hot]).toEqual([8000, 4.3]);
    // each projectile heats the gun
    expect(of(heat(2000), { amount: 4, rate: 2.5, heat: 124, damage_value: 56 }).heat).toBe(496);
    // what only counts with a shield and what only counts without one never come together: the larger one stands in the total
    expect(of({}, { time: 1, damage_value: 10, damage_hull: 5, damage_noshield: 20 })).toMatchObject({ burst: 35, hull: 35, shield: 10 });
  });
  it("knows what the encyclopedia says", () => {
    const listed = (i: number) => fireOf(guns[i][1])!.listed;
    expect(listed(0).sustained).toBeCloseTo(78.3, 0);
    expect(listed(2).sustained).toBeLessThan(fireOf(guns[2][1])!.sustained * 0.8);  // it cools while it reloads
  });
  it("cools more slowly beside others, and heats as its ship says", () => {
    const g = guns[0][1], one = fireOf(g)!, four = fireOf(g, { guns: 4 })!, cool = fireOf(g, { heat: 0.5 })!;
    expect(four.cooling.rate).toBeCloseTo(one.cooling.rate / 1.96, 6);
    expect(four.burst).toBe(one.burst);
    // a beam that loads up 2 s and burns 1 s: 1500 for the start and 500 burning, and of each pause it cools 1 s (1000)
    const beam = fireOf(gun(heat(1000), { attached: true, chargetime: 2, lifetime: 1, time: 1, heat: 500, heat_initial: 1500, damage_value: 900 }))!;
    expect(beam.hot).toBeCloseTo(8 * 3 + 3, 6);
    expect(beam.sustained).toBeCloseTo((beam.damage * 9) / (27 + 13), 6);
    // one that burns on overheats without a pause; one that burns 4 s of 6 in its first burst, or never when the pause is long enough
    const burning = (heat_: number, time: number, values = heat(1780, 2.5)) => fireOf(gun(values, { attached: true, lifetime: 4, time, heat: heat_, damage_value: 100 }))!;
    expect(burning(2520, 4).hot).toBeCloseTo(10000 / 2520, 6);
    expect(burning(2520, 6).hot).toBeCloseTo(10000 / 2520, 6);
    expect(burning(2000, 4).hot).toBeCloseTo(5, 6);
    expect(burning(2000, 6, heat(1000, 0)).hot).toBeCloseTo(6 + 10000 / 2000 - 4 + 1.0 * (1.9 * 1000) / 2000, 1);
    expect(burning(2000, 14).hot).toBe(0);
    // moment by moment the same: how long until it overheats while the trigger is held
    for (const f of [beam, burning(2520, 6), burning(2000, 4), burning(2000, 6, heat(1000, 1))]) {
      const shown = new Firing(gun(heat(1000), {}), f);
      let at = 0;
      while (!shown.overheated && at < 100) shown.step(0.005, true), at += 0.005;
      expect(at).toBeCloseTo(f.hot, 1);
    }
    expect(beam.listed.sustained).toBeCloseTo((beam.burst * 7) / 18, 6);  // (the game reckons as if it burned on, and forgets the loading in the length of a round)
    expect(cool.heat).toBe(82);  // whole numbers
  });
  it("reckons as 8.00 does for a game of that version", () => {
    rules.before9 = true;
    try {
      const f = fireOf(guns[4][1])!, bolt = fireOf(guns[2][1], { guns: 2 })!;
      expect(f.cool).toBeCloseTo(1 + 10000 / 1700, 6);  // no delay of its own once it is hot
      expect(bolt.cooling).toMatchObject({ rate: 550, between: 3.4, after: 1 });
      expect(flightOf({ ...nova, drag_horizontal: 1 }, [engine], { ...thruster, values: { thrust_strafe: 200 } })!.strafe).toBe(200);
    } finally {
      rules.before9 = false;
    }
    expect(flightOf({ ...nova, drag_horizontal: 1 }, [engine], { ...thruster, values: { thrust_strafe: 200 } })!.strafe).toBeCloseTo(0.95 * 121.2, 0);
  });
  it("fires as it is reckoned", () => {
    for (const [name, g] of guns) {
      const f = fireOf(g)!, run = new Firing(g, f);
      let t = 0;
      for (; t < 60 && !run.overheated; t += 1 / 60) run.step(1 / 60, true);
      if (f.hot && f.hot < 55) expect(Math.abs(t - f.hot), name).toBeLessThan(0.3);
      if (!f.hot || f.hot > 60) expect(Math.abs(run.shots - f.perSecond * 60), name).toBeLessThan(10);
    }
  });
  it("is silent once hot, until it may fire again", () => {
    const run = new Firing(guns[0][1], fireOf(guns[0][1])!);
    while (!run.overheated) run.step(1 / 60, true);
    const n = run.shots;
    for (let i = 0; i < 100; ++i) run.step(1 / 60, true);
    expect(run.shots).toBe(n);
    for (let i = 0; i < 300; ++i) run.step(1 / 60, true);
    expect(run.shots).toBeGreaterThan(n);
  });
  it("takes a gun without a projectile or without numbers", () => {
    expect(fireOf({ macro: "g", class: "weapon", values: {}, shot: null })).toBeNull();
    const f = fireOf(gun({}, {}))!;
    expect([f.burst, f.sustained, f.range, f.hot]).toEqual([0, 0, 0, 0]);
    expect(f.interval).toBe(1);  // the game's own default
  });
});

const nova: Numbers = { mass: 6, drag_forward: 3.58, drag_reverse: 11.829, drag_yaw: 2.96, drag_pitch: 2.42, inertia_yaw: 1.229, inertia_pitch: 1.229 };
const engine: PlayItem = { macro: "e", class: "engine", braking: [[1.01, 1], [1.2, 3], [2.5, 10]], values: { thrust_forward: 433.92, thrust_reverse: 433.92, boost_thrust: 8.78, boost_acceleration: 8.65, boost_duration: 12, boost_recharge: 82.8, travel_thrust: 10.87, travel_charge: 6, travel_attack: 40.28 } };
const thruster: PlayItem = { macro: "t", class: "engine", values: { thrust_yaw: 152, thrust_pitch: 152 } };

describe("flight", () => {
  const f = flightOf(nova, [engine], thruster)!;
  it("has the top speeds and turn rates of the values", () => {
    expect(f.speed).toBeCloseTo(121.2, 1);
    expect(f.acceleration).toBeCloseTo(72.3, 1);
    expect(f.travel).toBeCloseTo(1317.5, 0);
    expect(f.pitch).toBeCloseTo(62.8, 1);
    expect(flightOf(nova, [engine, engine], thruster)!.speed).toBeCloseTo(2 * f.speed, 3);
    expect(flightOf(nova, [], thruster)).toBeNull();
  });
  it("gets there and stops again", () => {
    let m = atRest(f), t = 0, way = 0;
    for (; m.speed < f.speed * 0.999; t += 0.01) (m = fly(f, m, { throttle: 1, yaw: 0, pitch: 0, roll: 0 }, 0.01)), (way += m.speed * 0.01);
    expect(t).toBeCloseTo(runUp(f).time, 1);
    expect(Math.abs(way - runUp(f).distance)).toBeLessThan(3);
    const stop = braking(f, f.speed);
    expect(stop.time).toBeCloseTo(f.speed / f.braking, 1);
    expect(braking(f, f.travel).distance).toBeGreaterThan(stop.distance);
  });
  it("sets in as gently as the ship's jerk says", () => {
    // the game's sum: at value 1 always a tenth of a second, at 0 the share of the way up that the ratio leaves
    expect(setsInAfter({ value: 1, ratio: 3 }, 100, 10)).toBeCloseTo(0.1, 6);
    expect(setsInAfter({ value: 0, ratio: 1 }, 100, 10)).toBeCloseTo(10 / 2.0760443, 4);
    expect(setsInAfter({ value: 0.3, ratio: 3 }, 100, 10)).toBeCloseTo(2.6787 * 0.7 + 0.03, 3);
    const soft = flightOf({ ...nova, jerk_forward_accel: 0.1, jerk_forward_decel: 0.8, jerk_forward_ratio: 3, jerk_boost_accel: 0.2, jerk_boost_ratio: 2 }, [engine], thruster)!;
    expect(runUp(soft).time).toBeGreaterThan(runUp(f).time * 1.2);
    expect(runUp(soft).time).toBeLessThan(runUp(f).time * 2.5);
    expect(braking(soft, soft.speed).time).toBeGreaterThan(braking(f, f.speed).time);
    // there exactly, never past it, never above the full push, and the same whatever the frame rate
    const ends = [1 / 30, 1 / 60, 1 / 240].map((dt) => {
      let m = atRest(soft), t = 0;
      for (; m.speed < soft.speed && t < 20; t += dt) {
        m = fly(soft, m, { throttle: 1, yaw: 0, pitch: 0, roll: 0 }, dt);
        expect(m.speed).toBeLessThanOrEqual(soft.speed);
        expect(m.push).toBeLessThanOrEqual(soft.acceleration + 1e-9);
      }
      expect(m.speed).toBe(soft.speed);
      expect(fly(soft, m, { throttle: 1, yaw: 0, pitch: 0, roll: 0 }, dt).speed).toBe(soft.speed);
      return t;
    });
    expect(Math.max(...ends) - Math.min(...ends)).toBeLessThan(0.15);
    // into reverse and back
    let m: Motion = { ...atRest(soft), speed: soft.speed };
    for (let i = 0; i < 2000; ++i) m = fly(soft, m, { throttle: -1, yaw: 0, pitch: 0, roll: 0 }, 0.01);
    expect(m.speed).toBeCloseTo(-soft.reverse, 6);
  });
  it("boosts until the store is empty, and travels at once", () => {
    let m = atRest(f);
    const on = { throttle: 1, yaw: 0, pitch: 0, roll: 0 };
    for (let i = 0; i < 500; ++i) m = fly(f, m, { ...on, boost: true }, 0.01);
    expect(m.speed).toBeCloseTo(f.boost, 0);
    for (let i = 0; i < 800; ++i) m = fly(f, m, { ...on, boost: true }, 0.01);
    expect(m.boosting).toBe(false);
    m = atRest(f);
    const travel = (seconds: number) => {
      for (let i = 0; i < seconds * 100; ++i) m = fly(f, m, { ...on, throttle: 0, travel: true }, 0.01);
      return m.speed;
    };
    // faster from the first moment, without a rest at the usual top speed, and there after the charge and the even rise
    expect(travel(1)).toBeGreaterThan(0);
    const early = travel(4);
    expect(early).toBeLessThan(travel(1));
    expect(travel(f.travelCharge + f.travelAttack - 7)).toBeLessThan(f.travel);
    expect(travel(1.5)).toBeCloseTo(f.travel, 0);
  });
  it("turns", () => {
    expect(halfTurn(60, 1e9)).toBeCloseTo(3, 2);
    expect(halfTurn(0, 10)).toBe(0);
    expect(halfTurn(1000, 45)).toBeCloseTo(4, 5);  // never reaches its rate
    const swift = band(f, f.speed / 2), fast = band(f, f.travel), boost = band(f, f.boost);
    expect([swift, boost, fast]).toEqual([0.5, 2, 3]);
    expect(onCurve([[1, 1], [2, 3]], 1.5)).toBe(2);
    expect(onCurve([], 5)).toBe(1);
    const at = [1, 1.01, 1.5, 2.5, 3].map((x) => inSteps([[1.01, 1], [1.2, 3], [2.5, 10]], x));
    expect(at).toEqual([1, 3, 10, 10, 10]);
  });
  it("knows where a speed stands when a drive is missing or both are close", () => {
    const with_ = (boost: number, travel: number, v: number) => band({ ...f, speed: 100, boost, travel }, v);
    expect(with_(0, 400, 200)).toBeCloseTo(1 + 100 / 150, 6);
    expect(with_(0, 0, 120)).toBeCloseTo(1.8, 6);
    expect(with_(0, 0, 150)).toBe(3);
    expect(with_(380, 400, 340)).toBeCloseTo(2, 6);  // over 85 % of the faster one: the border lies lower
  });
});

it("the dust passes no faster than the eye can follow", () => {
  expect(drift(0, 327, 20)).toBe(0);
  expect(drift(327, 327, 20)).toBe(16);
  expect(drift(4 * 327, 327, 20)).toBe(32);  // boost: more, but not four times
  expect(drift(-100, 327, 20)).toBeCloseTo(-4.9, 1);
  expect(drift(50, 100, 300)).toBe(50);  // a large ship: as it is
});
