// From a tracked face to the game's face shapes. A head has some twenty of them: movements (blink, smile, brows) and eleven
// sounds of speech. table.json holds, for each human head of the game, where the tracker sees its points go when one
// shape alone is on (scripts/re/capture); a recorded movement is then the mixture of these that comes closest.
import type { Mix } from "./model.ts";
import { movable, sounds, type ShapeKind } from "./shapes.ts";
import { Mixer, without } from "./solve.ts";
import data from "./table.json" with { type: "json" };

// ---- the measured table ----

interface Table {
  canon: string;       // the common face, 478 x 3 Float32
  turning: string[];   // what turning the head does to the points all the same: directions left out
  heads: Record<string, Record<string, [number, string] | number>>;  // head file -> shape kind -> scale, Int8 values; "~e:blink": how far it shuts the eyes
}
const table = data as unknown as Table;
const raw = (s: string) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0));
const row = ([scale, s]: [number, string]) => Float32Array.from(new Int8Array(raw(s).buffer), (v) => v * scale);
export const canon = new Float32Array(raw(table.canon).buffer);
const turning = table.turning.map((s) => new Float32Array(raw(s).buffer));
const file = (path: string) => path.toLowerCase().replace(/\\/g, "/").split("/").pop()!.replace(/\.xac$/, "");
export const measuredHeads = Object.keys(table.heads);
export const isMeasured = (head: string) => file(head) in table.heads;

// what a shape does to the tracked points on this head, else on average over the heads that have it
// (`except`: leave that head out of the average, to measure how one not measured would fare)
export function response(kind: string, head = "", except = ""): Float32Array | null {
  const own = table.heads[file(head)]?.[kind];
  if (Array.isArray(own)) return row(own);
  const rows = Object.entries(table.heads).flatMap(([name, h]) => (Array.isArray(h[kind]) && name !== except ? [row(h[kind] as [number, string])] : []));
  if (!rows.length) return null;
  return rows[0].map((_, i) => rows.reduce((s, r) => s + r[i], 0) / rows.length);
}

// how far a blink shape at its whole shuts the eyes in the tracker's eyes: of this head, else on average
export function shutBy(kind: string, head = "", except = ""): number {
  const own = table.heads[file(head)]?.["~" + kind];
  if (typeof own === "number") return own;
  const all = Object.entries(table.heads).flatMap(([name, h]) => (typeof h["~" + kind] === "number" && name !== except ? [h["~" + kind] as number] : []));
  return all.length ? all.reduce((a, b) => a + b, 0) / all.length : 0.8;
}

// ---- the mapping ----

export interface Target {
  name: string;      // as the head writes it; "" stands for the sound alone
  kind: ShapeKind;
  column: Float32Array;
}
// the columns of a head's own shapes, or (`names` null) the eleven sounds of any head, as a spoken line needs them, with
// the smile, which takes its part of the movement away from the sounds
export function targets(names: readonly string[] | null, head = "", except = ""): Target[] {
  const kinds: [string, ShapeKind][] = names
    ? [...movable(names)]
    : [...sounds.map((s): [string, ShapeKind] => ["", { key: "p:" + s.key, sound: s.bit, region: "mouth" }]), ["", { key: "e:smile", region: "mouth" }], ["", { key: "e:blink", region: "eyes" }]];
  return kinds.flatMap(([name, kind]) => {
    const r = response(kind.key, names ? head : "", except);
    return r ? [{ name, kind, column: r }] : [];
  });
}

export class FaceMapping {
  private mixer: Mixer;
  private blinks: [number, number][] = [];  // shape, which eye (0 left, 1 right, 2 both) for the blink shapes
  readonly shapes: readonly Target[];
  private clean: (v: Float32Array) => Float32Array;
  constructor(shapes: readonly Target[], clean: (v: Float32Array) => Float32Array = (v) => without(v, turning)) {
    this.shapes = shapes;
    this.clean = clean;
    shapes.forEach((t, i) => t.kind.key.startsWith("e:blink") && this.blinks.push([i, t.kind.key.endsWith(".left") ? 0 : t.kind.key.endsWith(".right") ? 1 : 2]));
    this.mixer = new Mixer(shapes.map((t) => clean(t.column)), shapes.map((t) => (t.kind.sound ? 0.15 : 0.075)), 0.3);
  }
  // `movement`: features.ts moved(); `last`: the answer before, to start from; `eyes`: shut() of this look. A blink is
  // how far the eyes are shut, against how far the head's blink shuts them: the points alone would carry how wide one
  // person's eyes are into another's (a whole blink of one game head reads as half of another's)
  weights(movement: Float32Array, last?: ArrayLike<number>, eyes?: [number, number], blinkBy: (kind: string) => number = () => 0.8): Float64Array {
    const x = this.mixer.solve(this.clean(movement), last);
    if (eyes)
      for (const [i, which] of this.blinks) {
        const amount = which === 2 ? (eyes[0] + eyes[1]) / 2 : eyes[which];
        // (half shut is no blink yet: looking down and squinting close the eyes a little)
        x[i] = Math.max(0, (amount - 0.15) / 0.85) / Math.max(0.2, blinkBy(this.shapes[i].kind.key));
      }
    return tidy(this.shapes.map((t) => t.kind), x);
  }
}
// no shape past its whole, and all sounds together no more than one whole mouth: 99 of 100 moments of the game's lines keep to it
export function tidy(kinds: readonly ShapeKind[], x: Float64Array): Float64Array {
  let spoken = 0;
  kinds.forEach((k, i) => {
    x[i] = Math.min(1, Math.max(0, x[i]));
    if (k.sound) spoken += x[i];
  });
  if (spoken > 1) kinds.forEach((k, i) => k.sound && (x[i] /= spoken));
  return x;
}
export const toMix = (shapes: readonly Target[], x: ArrayLike<number>): Mix => Object.fromEntries(shapes.map((t, i) => [t.kind.key, x[i]]));
