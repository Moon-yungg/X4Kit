// From what was recorded to curves of the game's shapes
import type { ArkitTake } from "./arkit.ts";
import { moved, shut } from "./features.ts";
import { FaceMapping, toMix } from "./mapping.ts";
import type { Frame, Turn } from "./model.ts";
import { shapeKind } from "./shapes.ts";
import { resample, type Curves } from "./timeline.ts";
import { relative } from "./tracker.ts";

// pictures of the tracker: each the mixture closest to it (from the one before, so it does not hop between alike shapes)
export function fromFrames(frames: readonly Frame[], neutral: { face: Float32Array; turn: Turn }, mapping: FaceMapping, blinkBy?: (kind: string) => number): Curves {
  const keys = mapping.shapes.map((s) => s.kind.key), values: Record<string, number[]> = Object.fromEntries(keys.map((k) => [k, []]));
  const turns: number[] = [];
  let last: Float64Array | undefined;
  for (const f of frames) {
    last = mapping.weights(moved(f.face, neutral.face), last, shut(f.face, neutral.face), blinkBy);
    const mix = toMix(mapping.shapes, last);
    for (const k of keys) values[k].push(mix[k]);
    turns.push(...relative(f.turn, neutral.turn));
  }
  return resample(frames.map((f) => f.time), values, turns);
}

// the neutral look: the middle of the pictures that move least from the middle of all (a talk seldom rests long)
export function quietest(frames: readonly Frame[]): Frame[] {
  if (frames.length < 5) return [...frames];
  const n = frames[0].face.length, mid = new Float32Array(n);
  for (let i = 0; i < n; ++i) mid[i] = frames.map((f) => f.face[i]).sort((a, b) => a - b)[frames.length >> 1];
  const far = frames.map((f) => f.face.reduce((s, v, i) => s + (v - mid[i]) ** 2, 0));
  const order = frames.map((_, i) => i).sort((a, b) => far[a] - far[b]);
  return order.slice(0, Math.max(3, Math.round(frames.length / 10))).map((i) => frames[i]);
}

// A head's shapes made of ARKit values (x4::match_shapes through capture.shapes)
export interface Match {
  name: string;
  sound: number;
  from: [number, number][];  // ARKit index, how much
}
export function fromArkit(take: ArkitTake, matches: readonly Match[]): Curves {
  const values: Record<string, number[]> = {};
  for (const m of matches) {
    const kind = shapeKind(m.name);
    if (!kind || values[kind.key]) continue;
    values[kind.key] = take.values.map((v) => Math.min(1, m.from.reduce((s, [i, a]) => s + (v[i] ?? 0) * a, 0)));
  }
  // yaw, pitch, roll in radians: about y, x and z of the picture's axes, in this order
  const turns = take.head.flatMap(([yaw, pitch, roll]) => {
    const [cy, sy, cp, sp, cr, sr] = [Math.cos(yaw / 2), Math.sin(yaw / 2), Math.cos(pitch / 2), Math.sin(pitch / 2), Math.cos(roll / 2), Math.sin(roll / 2)];
    return [cy * sp * cr + sy * cp * sr, sy * cp * cr - cy * sp * sr, cy * cp * sr - sy * sp * cr, cy * cp * cr + sy * sp * sr];
  });
  return resample(take.times, values, turns);
}

// the game's shapes by name (a glTF of the recorder, or of a program that took the game's names over)
export function fromNamed(times: readonly number[], names: readonly string[], values: readonly Float32Array[]): Curves | null {
  const out: Record<string, number[]> = {};
  names.forEach((n, i) => {
    const key = n.startsWith("x4kit:") ? n.slice(6) : shapeKind(n)?.key;
    if (key && !out[key]) out[key] = values.map((v) => v[i]);
  });
  return Object.keys(out).length ? resample(times, out) : null;
}
