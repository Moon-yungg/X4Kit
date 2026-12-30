import { describe, expect, it } from "vitest";
import type { Numbers, PlayItem } from "../play";
import { beats, figureAt, lineOf, placeOn } from "../figures/scale";
import { flies, goals, reach, type Hull } from "./flightGoals";

const ship: Numbers = { mass: 6, acc_forward: 1.07, drag_forward: 3.58, drag_reverse: 11.829, drag_yaw: 2.96, drag_pitch: 2.42, drag_roll: 2.4, inertia_yaw: 1.229, inertia_pitch: 1.229, inertia_roll: 1.352,
  jerk_forward_accel: 0.3, jerk_forward_decel: 0.8, jerk_forward_ratio: 3 };
const engine: PlayItem = { macro: "e", class: "engine", values: { thrust_forward: 384, thrust_reverse: 384 } };
const thruster: PlayItem = { macro: "t", class: "engine", values: { thrust_yaw: 152, thrust_pitch: 152, thrust_roll: 200 } };
const hull: Hull = { ship, engines: 2 }, drive = { engine, thruster };
const goal = (key: string) => goals.find((g) => g.key === key)!;

describe("how a ship flies", () => {
  it("finds the values for every figure", () => {
    const now = flies(hull, drive)!;
    for (const g of goals)
      for (const times of [0.8, 1, 1.3]) {
        const wanted = g.of(now) * times, values = reach(g, hull, drive, wanted)!;
        expect(Object.keys(values)).toEqual(g.fields);
        const got = g.of(flies({ ...hull, ship: { ...ship, ...values } }, drive)!);
        expect(Math.abs(got - wanted) / wanted, `${g.key} x${times}`).toBeLessThan(0.02);
      }
  });
  it("takes a factor the ship does not name as 1", () => {
    const { acc_reverse: _, ...without } = { ...ship, acc_reverse: 1 };
    const wanted = goal("stop").of(flies(hull, drive)!);
    expect(reach(goal("stop"), { ...hull, ship: without }, drive, wanted)!.acc_reverse).toBeCloseTo(1, 1);
  });
  it("goes as far as it can, and says when nothing helps", () => {
    const most = reach(goal("up"), hull, drive, 0.001)!.acc_forward;
    expect(most).toBeGreaterThan(20);
    expect(Number.isFinite(most)).toBe(true);
    expect(reach(goal("turn"), { ...hull, ship: { mass: 6, drag_forward: 3 } }, drive, 4)).toBeNull();
    expect(reach(goal("turn"), hull, { engine, thruster: null }, 4)).toBeNull();
    expect(reach(goal("speed"), hull, { engine: null, thruster }, 100)).toBeNull();
  });
  it("puts the better end to the right", () => {
    const fast = lineOf(goal("speed"), [100, 200, 300], [250]), stop = lineOf(goal("stop"), [100, 200, 300], [400]);
    expect(placeOn(fast, 300)).toBe(1);
    expect(placeOn(stop, 100)).toBe(1);
    expect(placeOn(stop, 400)).toBe(0);  // (its own is always on the line)
    expect(figureAt(stop, placeOn(stop, 250))).toBeCloseTo(250, 6);
    expect(beats(goal("stop"), [100, 200, 300, 400], 250)).toBe(0.5);
    const alone = lineOf(goal("speed"), [], [100]);
    expect(placeOn(alone, 100)).toBe(0.5);
  });
});
