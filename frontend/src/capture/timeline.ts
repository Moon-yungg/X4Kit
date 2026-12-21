// A recording as curves at 30 moments a second, and what one does to them on the timeline. Every change is a pure function
// of the curves, kept as a list, so that strength and smoothing can change under the edits and undo is taking one off
import { smooth } from "./solve.ts";
import type { Region } from "./shapes.ts";

export const fps = 30;
export interface Curves {
  length: number;                      // moments
  values: Record<string, Float32Array>;  // shape kind -> weight at each moment
  turns: Float32Array | null;          // x y z w a moment: the head, x to the person's left, y up, z towards the viewer
}
export interface Settings {
  strength: Record<Region | "head", number>;  // 1: as recorded
  calm: number;                               // 0 to 1: how much the tremble is smoothed away
}
export const defaultSettings: Settings = { strength: { mouth: 1, eyes: 1, brows: 1, head: 1 }, calm: 0.5 };

export type Edit =
  | { op: "trim"; from: number; to: number }                                  // moments [from, to)
  | { op: "scale"; keys: string[]; from: number; to: number; by: number }
  | { op: "clear"; keys: string[]; from: number; to: number }
  | { op: "move"; keys: string[]; from: number; to: number; by: number }      // by moments, later when positive
  | { op: "pull"; key: string; at: number; value: number; reach: number };   // the curve through `value` at `at`, softly around it

export const duration = (c: Curves) => Math.max(0, c.length - 1) / fps;
export const sample = (v: ArrayLike<number>, time: number) => {
  const x = Math.min(v.length - 1, Math.max(0, time * fps)), i = Math.floor(x), f = x - i;
  return v.length ? (f && i + 1 < v.length ? v[i] + (v[i + 1] - v[i]) * f : v[i]) : 0;
};
const clamp = (v: number) => Math.min(1, Math.max(0, v));
const copy = (c: Curves): Curves => ({ length: c.length, turns: c.turns && Float32Array.from(c.turns), values: Object.fromEntries(Object.entries(c.values).map(([k, v]) => [k, Float32Array.from(v)])) });
const span = (c: Curves, from: number, to: number): [number, number] => [Math.max(0, Math.min(c.length, Math.round(from))), Math.max(0, Math.min(c.length, Math.round(to)))];

// curves from moments at any times (a recording's pictures come as they come): linear in between
export function resample(times: ArrayLike<number>, values: Record<string, ArrayLike<number>>, turns?: ArrayLike<number>): Curves {
  const end = times.length ? times[times.length - 1] - times[0] : 0, length = Math.max(1, Math.round(end * fps) + 1);
  const at = (v: ArrayLike<number>, stride: number, k: number) => {
    const out = new Float32Array(length);
    let j = 0;
    for (let i = 0; i < length; ++i) {
      const t = times[0] + i / fps;
      while (j + 2 < times.length && times[j + 1] < t) ++j;
      const a = times[j], b = times[Math.min(j + 1, times.length - 1)], f = b > a ? Math.min(1, Math.max(0, (t - a) / (b - a))) : 0;
      out[i] = v[j * stride + k] + ((v[Math.min(j + 1, times.length - 1) * stride + k] ?? 0) - v[j * stride + k]) * f;
    }
    return out;
  };
  let t: Float32Array | null = null;
  if (turns) {
    t = new Float32Array(length * 4);
    for (let k = 0; k < 4; ++k) at(turns, 4, k).forEach((v, i) => (t![i * 4 + k] = v));
    for (let i = 0; i < length; ++i) {
      const n = Math.hypot(t[i * 4], t[i * 4 + 1], t[i * 4 + 2], t[i * 4 + 3]) || 1;
      for (let k = 0; k < 4; ++k) t[i * 4 + k] /= n;
    }
  }
  return { length, turns: t, values: Object.fromEntries(Object.entries(values).map(([k, v]) => [k, at(v, 1, 0)])) };
}

// strength and smoothing over what was recorded (before the edits)
export function dress(raw: Curves, settings: Settings, region: (key: string) => Region): Curves {
  const out = copy(raw), times = Float32Array.from({ length: raw.length }, (_, i) => i / fps);
  // calm 0: 8 Hz, calm 1: 0.8 Hz before the movement itself loosens the filter
  const calm = 8 * Math.pow(0.1, settings.calm);
  for (const [k, v] of Object.entries(out.values)) {
    const s = settings.strength[region(k)];
    // (a blink lasts a fifth of a second: smoothed like the rest it would lose half its depth)
    const blink = k.includes("blink");
    const smoothed = settings.calm > 0 ? smooth(times, v, blink ? calm * 4 : calm, blink ? 40 : 6) : v;
    out.values[k] = Float32Array.from(smoothed, (x) => clamp(x * s));
  }
  if (out.turns) {
    const s = settings.strength.head;
    for (let i = 0; i < out.length; ++i) {
      // a part of the turn: the angle times s, about the same axis
      const [x, y, z, w] = out.turns.subarray(i * 4, i * 4 + 4), angle = 2 * Math.acos(Math.min(1, Math.abs(w))) * s, n = Math.hypot(x, y, z) || 1, sign = w < 0 ? -1 : 1;
      out.turns.set([(sign * x / n) * Math.sin(angle / 2), (sign * y / n) * Math.sin(angle / 2), (sign * z / n) * Math.sin(angle / 2), Math.cos(angle / 2)], i * 4);
    }
  }
  return out;
}

export function apply(curves: Curves, edits: readonly Edit[]): Curves {
  let c = copy(curves);
  for (const e of edits) {
    if (e.op === "trim") {
      const [a, b] = span(c, e.from, e.to);
      if (b - a < 2) continue;
      c = { length: b - a, turns: c.turns && c.turns.slice(a * 4, b * 4), values: Object.fromEntries(Object.entries(c.values).map(([k, v]) => [k, v.slice(a, b)])) };
      continue;
    }
    if (e.op === "pull") {
      const v = c.values[e.key];
      if (!v) continue;
      const reach = Math.max(1, e.reach), at = Math.round(e.at), was = v[Math.max(0, Math.min(c.length - 1, at))] ?? 0;
      for (let i = Math.max(0, at - reach); i <= Math.min(c.length - 1, at + reach); ++i) v[i] = clamp(v[i] + (e.value - was) * (0.5 + 0.5 * Math.cos((Math.PI * (i - at)) / (reach + 1))));
      continue;
    }
    const [a, b] = span(c, e.from, e.to);
    for (const key of e.keys) {
      const v = c.values[key];
      if (!v || b <= a) continue;
      if (e.op === "scale") for (let i = a; i < b; ++i) v[i] = clamp(v[i] * e.by);
      if (e.op === "clear") {
        // down to nothing, with three moments to get there and back: no jump
        for (let i = a; i < b; ++i) v[i] = 0;
        for (let k = 1; k <= 3; ++k) {
          if (a - k >= 0) v[a - k] *= k / 4;
          if (b - 1 + k < c.length) v[b - 1 + k] *= k / 4;
        }
      }
      if (e.op === "move") {
        // what stands out over the line between the edges goes elsewhere; the line stays
        const base = (i: number) => v[Math.max(0, a - 1)] + ((v[Math.min(c.length - 1, b)] - v[Math.max(0, a - 1)]) * (i - a + 1)) / (b - a + 1);
        const bump = Array.from({ length: b - a }, (_, k) => v[a + k] - base(a + k));
        for (let i = a; i < b; ++i) v[i] = base(i);
        bump.forEach((d, k) => {
          const i = a + k + Math.round(e.by);
          if (i >= 0 && i < c.length) v[i] = clamp(v[i] + d);
        });
      }
    }
  }
  return c;
}
