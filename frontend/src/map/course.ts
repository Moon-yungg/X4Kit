// The course of a belt: a curve through its points, as the game draws it (core map_edit.h, WayPoint). Metres from the field's place, in the
// sector's axes. Handles lie `before` and `after` metres from the point along its direction
export interface WayPoint { x: number; y: number; z: number; tx: number; ty: number; tz: number; before: number; after: number }
export const mostPoints = 64;

type Vec = [number, number, number];
const aim = (p: WayPoint, [x, y, z]: Vec): number => {
  const far = Math.hypot(x, y, z);
  if (far > 0) [p.tx, p.ty, p.tz] = [x / far, y / far, z / far];
  return far;
};
// Smooths the points for which `which` holds, as the game's own belts are (core smooth_way)
export function smoothWay(way: WayPoint[], which: (i: number) => boolean = () => true): WayPoint[] {
  const out = way.map((p) => ({ ...p })), n = out.length;
  for (let i = 1; i < n - 1; i++) {
    if (!which(i)) continue;
    const a = out[i - 1], b = out[i + 1];
    out[i].before = out[i].after = aim(out[i], [b.x - a.x, b.y - a.y, b.z - a.z]) / 6;
  }
  if (n < 2) return out;
  // the ends look at their neighbour's handle
  const end = (p: WayPoint, next: WayPoint, handle: number, sign: number) =>
    aim(p, [sign * (next.x + next.tx * handle - p.x), sign * (next.y + next.ty * handle - p.y), sign * (next.z + next.tz * handle - p.z)]) / (n === 2 ? 3 : 2);
  const first = { ...out[0] }, last = { ...out[n - 1] };
  if (which(0)) Object.assign(out[0], { after: end(out[0], n === 2 ? last : out[1], n === 2 ? 0 : -out[1].before, 1), before: 0 });
  if (which(n - 1)) Object.assign(out[n - 1], { before: end(out[n - 1], n === 2 ? first : out[n - 2], n === 2 ? 0 : out[n - 2].after, -1), after: 0 });
  return out;
}
const handles = (p: WayPoint): number[] => [p.before, p.after].flatMap((far) => [p.tx * far, p.ty * far, p.tz * far]);
const near = (a: WayPoint, b: WayPoint, most: number) => {
  const h = handles(b);
  return Math.hypot(a.x - b.x, a.y - b.y, a.z - b.z) < 1 && handles(a).every((v, i) => Math.abs(v - h[i]) < most);
};
export const sameWay = (a: WayPoint[], b: WayPoint[]) => a.length === b.length && a.every((p, i) => near(p, b[i], 1));
// whether a point curves as smoothing would have it: such a point goes on doing so when its neighbours move
export const isSmooth = (way: WayPoint[], i: number) => near(way[i], smoothWay(way, (k) => k === i)[i], Math.max(50, 0.05 * Math.max(way[i].before, way[i].after)));

const change = (way: WayPoint[], next: WayPoint[], smooth: boolean[]) => (next === way ? way : smoothWay(next, (i) => smooth[i]));
const smoothOnes = (way: WayPoint[]) => way.map((_, i) => isSmooth(way, i));
export function movePoint(way: WayPoint[], i: number, to: { x: number; y: number; z: number }): WayPoint[] {
  return change(way, way.map((p, k) => (k === i ? { ...p, x: to.x, y: to.y, z: to.z } : p)), smoothOnes(way));
}
export function deletePoint(way: WayPoint[], i: number): WayPoint[] {
  if (way.length <= 2) return way;
  return change(way, way.filter((_, k) => k !== i), smoothOnes(way).filter((_, k) => k !== i));
}
// pulls a handle, seen from above, to `x`, `z` from its point: both turn, each keeps its own length and height but the one pulled
export function pullHandle(way: WayPoint[], i: number, side: "before" | "after", x: number, z: number): WayPoint[] {
  const p = way[i], sign = side === "after" ? 1 : -1;
  const next = { ...p }, far = aim(next, [sign * x, p.ty * p[side], sign * z]);
  if (far < 1) return way;
  next[side] = far;
  return way.map((o, k) => (k === i ? next : o));
}

const at = (a: WayPoint, b: WayPoint, t: number): Vec => {
  const u = 1 - t, mix = (p: number, pt: number, q: number, qt: number) =>
    u * u * u * p + 3 * u * u * t * (p + pt * a.after) + 3 * u * t * t * (q - qt * b.before) + t * t * t * q;
  return [mix(a.x, a.tx, b.x, b.tx), mix(a.y, a.ty, b.y, b.ty), mix(a.z, a.tz, b.z, b.tz)];
};
// the curve's point nearest to `x`, `z` as seen from above, behind the point `after`
export function nearestOn(way: WayPoint[], x: number, z: number): { after: number; point: Vec; far: number } {
  let best = { after: 0, point: [0, 0, 0] as Vec, far: Infinity };
  for (let i = 0; i + 1 < way.length; i++)
    for (let k = 0; k <= 60; k++) {
      const point = at(way[i], way[i + 1], k / 60), far = Math.hypot(point[0] - x, point[2] - z);
      if (far < best.far) best = { after: i, point, far };
    }
  return best;
}
export function insertPoint(way: WayPoint[], after: number, [x, y, z]: Vec): WayPoint[] {
  if (way.length >= mostPoints) return way;
  const put = <T>(list: T[], one: T) => [...list.slice(0, after + 1), one, ...list.slice(after + 1)];
  return change(way, put(way, { x, y, z, tx: 0, ty: 0, tz: 1, before: 0, after: 0 }), put(smoothOnes(way), true));
}
// where a belt goes on past its first (`end` 0) or last point (1): `far` metres straight on as seen from above, as high as that point
export function beyond(way: WayPoint[], end: 0 | 1, far: number): Vec {
  const p = end ? way[way.length - 1] : way[0], flat = Math.hypot(p.tx, p.tz), sign = end ? 1 : -1;
  return flat < 1e-6 ? [p.x + sign * far, p.y, p.z] : [p.x + (sign * far * p.tx) / flat, p.y, p.z + (sign * far * p.tz) / flat];
}
export function extendWay(way: WayPoint[], end: 0 | 1, at: Vec): WayPoint[] {
  // (an end bent by hand has a handle on one side only)
  const both = way.map((p, i) => (end && i === way.length - 1 && !p.after ? { ...p, after: p.before } : !end && !i && !p.before ? { ...p, before: p.after } : p));
  if (way.length >= mostPoints) return way;
  const smooth = way.map((_, i) => isSmooth(way, i)), one = { x: at[0], y: at[1], z: at[2], tx: 0, ty: 0, tz: 1, before: 0, after: 0 };
  return change(way, end ? [...both, one] : [one, ...both], end ? [...smooth, true] : [true, ...smooth]);
}
// what a round field begins as when it becomes a belt
export const shortBelt = () => smoothWay([[-40_000, 0], [0, 15_000], [40_000, 0]].map(([x, z]) => ({ x, y: 0, z, tx: 0, ty: 0, tz: 1, before: 0, after: 0 })));

// for an <svg> whose y goes down
export const pathOf = (way: WayPoint[]): string =>
  way.map((p, i) => {
    if (!i) return `M${p.x},${-p.z}`;
    const a = way[i - 1];
    return `C${a.x + a.tx * a.after},${-(a.z + a.tz * a.after)} ${p.x - p.tx * p.before},${-(p.z - p.tz * p.before)} ${p.x},${-p.z}`;
  }).join("");
