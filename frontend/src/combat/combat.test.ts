import { describe, expect, it } from "vitest";
import type { Numbers, PlayItem } from "../play";
import { holdsEvenly, holdsOut, noShield, shieldEvenly, together, usualGuns, whole, type Shield } from "./endurance";
import { aim, fires, gunGoals } from "./gunGoals";

// the S pulse laser of 9.00
const now: Numbers = { overheat: 10000, coolrate: 2500, cooldelay: 1, overheat_cooldelay: 2, shot_damage: 36, shot_rate: 6, shot_clip: 3, shot_clip_reload: 0.7, shot_speed: 5000, shot_lifetime: 0.7, shot_heat: 165 };
const gun: PlayItem = { macro: "g", class: "weapon", values: now, shot: { macro: "b", missile: false, attached: false } };

describe("how a gun fires", () => {
  it("finds the values for every figure and leaves the others alone", () => {
    const f = fires(gun, now)!;
    for (const g of gunGoals)
      for (const times of [0.8, 1.25]) {
        const wanted = g.of(f) * times, got = fires(gun, { ...now, ...aim(g, gun, now, wanted) })!;
        expect(Math.abs(g.of(got) - wanted) / wanted, `${g.key} x${times}`).toBeLessThan(0.08);  // (heat comes in whole shots)
      }
    const faster = fires(gun, { ...now, ...aim(gunGoals[4], gun, now, 8000) })!;
    expect(faster.range / f.range).toBeCloseTo(1, 2);
  });
  it("changes nothing where nothing helps", () => {
    expect(aim(gunGoals[1], gun, { ...now, coolrate: 0 }, 50)).toBeNull();
    expect(aim(gunGoals[0], gun, now, 0)).toBeNull();
  });
});

describe("how long a ship holds out", () => {
  const f = fires(gun, now)!;
  const small: Shield = { capacity: 1196, rate: 20, delay: 5, stability: 0 }, bare = 1e6;
  it("shares out a hit as the game does", () => {
    const h = holdsOut(f, 2, small, 3100);  // a shot follows before the delay is over: nothing recharges
    expect(h.shield).toBeCloseTo(1196 / (2 * f.shield), 6);
    expect(h.hull).toBeCloseTo(3100 / (2 * f.hull), 6);
    // hull damage goes through a full shield; what counts without a shield comes on top of it
    const p = { value: 0, shield: 0, hull: 10, noshield: 30 }, fire = { ...f, hot: 0, cool: 0 };
    expect(whole(holdsOut({ ...fire, parts: p }, 1, small, 100))).toBeCloseTo(10, 6);
    expect(whole(holdsOut({ ...fire, parts: p }, 1, noShield, 100))).toBeCloseTo(2.5, 6);
    const both = holdsOut({ ...fire, parts: { ...p, value: 100 } }, 1, small, 1000);
    expect(both.shield).toBeCloseTo(11.96, 6);
    expect(both.hull).toBeCloseTo((1000 - 119.6) / 140, 6);
  });
  it("lets a steady shield recharge under fire and in the pauses", () => {
    const fire = { ...f, hot: 0, cool: 0, parts: { value: 100, shield: 0, hull: 0, noshield: 0 } }, big: Shield = { capacity: 1000, rate: 60, delay: 5, stability: 10 };
    expect(holdsOut(fire, 1, big, 1000)).toEqual({ shield: 25, hull: 25 });
    expect(holdsOut(fire, 1, big, 1000, 10)).toEqual({ shield: 10, hull: 10 });  // a gun that disrupts
    expect(whole(holdsOut(fire, 1, { ...big, rate: 100 }, 1000))).toBe(Infinity);
    // 10 s of fire, 10 s of cooling, of which 5 s recharge
    const pausing = holdsOut({ ...fire, hot: 10, cool: 10 }, 1, { capacity: 1500, rate: 50, delay: 5, stability: 0 }, bare);
    expect(pausing.shield).toBeCloseTo(20 + 7.5, 6);
    expect(whole(holdsOut({ ...fire, hot: 10, cool: 10 }, 1, { capacity: 1500, rate: 500, delay: 5, stability: 0 }, bare))).toBe(Infinity);
  });
  it("spreads the pauses, so that the seconds grow with the hull without a leap", () => {
    const one = { capacity: 1196, rate: 52, delay: 10, stability: 0 }, leaps = (of: (x: number) => number) => {
      let most = 0, before = of(50);
      for (let x = 60; x < 12000; x += 10) {
        const s = of(x);
        expect(s).toBeGreaterThanOrEqual(before - 1e-9);
        most = Math.max(most, s - before), before = s;
      }
      return most;
    };
    for (const shield of [noShield, one]) {
      expect(leaps((h) => whole(holdsOut(f, 2, shield, h)))).toBeGreaterThan(f.cool * 0.9);
      expect(leaps((h) => whole(holdsEvenly(f, 2, shield, h)))).toBeLessThan(f.cool * 0.2);
    }
    expect(leaps((c) => shieldEvenly(f, 2, { ...one, capacity: c }))).toBeLessThan(f.cool * 0.3);
    for (const h of [3100, 9000, 40000]) {
      const even = holdsEvenly(f, 2, one, h);
      expect(Math.abs(whole(even) - whole(holdsOut(f, 2, one, h)))).toBeLessThanOrEqual(f.cool);
      expect(even.shield).toBeCloseTo(shieldEvenly(f, 2, one), 6);
    }
    // a gun that never pauses: as it was
    expect(holdsEvenly({ ...f, cool: 0, hot: 0 }, 2, one, 3100)).toEqual(holdsOut({ ...f, cool: 0, hot: 0 }, 2, one, 3100));
  });
  it("takes the ship's own factors", () => {
    expect(together({ capacity: 100, rate: 5, delay: 4 }, 3, { shield_capacity: 2, shield_delay: 0.5 })).toEqual({ capacity: 600, rate: 15, delay: 2, stability: 0 });
  });
  it("picks the usual guns", () => {
    expect(usualGuns([{ id: "weapon_gen_s_plasma_01_mk1" }, { id: "weapon_gen_s_laser_01_mk2" }, { id: "weapon_gen_s_laser_01_mk1" }]).map((g) => g.id)).toEqual(["weapon_gen_s_laser_01_mk1", "weapon_gen_s_plasma_01_mk1"]);
  });
});
