// What one feels when flying, and which values of a ship make it: "How it flies" (FlightCard.tsx) shows the first and
// writes the second. The sums are those of "Try out" (play.ts, docs/formats/flight.md).
import { factorFor, four } from "../figures/scale";
import { braking, flightOf, halfTurn, runUp, type Curve, type Flight, type Numbers, type PlayItem } from "../play";

export type GoalKey = "speed" | "up" | "stop" | "turn" | "pitch" | "roll";
export interface Goal {
  key: GoalKey;
  fields: string[];  // of the ship's form; several go together, so that the ship keeps its character
  more: boolean;     // a larger figure is the better one
  digits: number;    // shown
  of: (f: Flight) => number;
}
export const goals: Goal[] = [
  { key: "speed", fields: ["drag_forward"], more: true, digits: 0, of: (f) => f.speed },
  { key: "up", fields: ["acc_forward"], more: false, digits: 1, of: (f) => runUp(f).time },
  { key: "stop", fields: ["acc_reverse"], more: false, digits: 0, of: (f) => braking(f, f.speed).distance },
  { key: "turn", fields: ["drag_yaw", "inertia_yaw"], more: false, digits: 1, of: (f) => halfTurn(f.yaw, f.yawAcc) },
  { key: "pitch", fields: ["drag_pitch", "inertia_pitch"], more: false, digits: 1, of: (f) => halfTurn(f.pitch, f.pitchAcc) },
  { key: "roll", fields: ["drag_roll"], more: true, digits: 0, of: (f) => f.roll },
];

export interface Drive { engine: PlayItem | null; thruster: PlayItem | null }
export interface Hull { ship: Numbers; steering?: Curve; engines: number }
export const flies = (hull: Hull, drive: Drive): Flight | null =>
  drive.engine ? flightOf(hull.ship, Array<PlayItem>(hull.engines || 1).fill(drive.engine), drive.thruster, hull.steering) : null;

// what a field holds; a factor the ship does not name counts as 1 for the game
export const held = (ship: Numbers, field: string): number => ship[field] ?? (field.startsWith("acc_") ? 1 : 0);

// The values that bring a ship to a figure, all of the goal's fields times the same. A figure out of reach (its engines
// give no more, or a push cannot set in any faster) gets the nearest there is; null: nothing here changes it
export function reach(goal: Goal, hull: Hull, drive: Drive, wanted: number): Numbers | null {
  if (goal.fields.some((f) => !(held(hull.ship, f) > 0)) || !(wanted > 0)) return null;
  const times = (k: number): Numbers => Object.fromEntries(goal.fields.map((f) => [f, held(hull.ship, f) * k]));
  const k = factorFor((factor) => {
    const f = flies({ ...hull, ship: { ...hull.ship, ...times(factor) } }, drive);
    return f ? goal.of(f) : 0;
  }, wanted);
  if (k === null) return null;
  const found = times(k);
  return Object.fromEntries(Object.entries(found).map(([k, v]) => [k, four(v)]));
}
