// What of a ship stands in the space above a landing pad.

export interface Space { at: readonly [number, number]; half: readonly [number, number]; height: number }  // a box on the pad: its middle and half its sides (x, z), up from 0

// How high triangles reach inside that box; 0: none is in it. `corners`: x, y, z of each in the pad's own axes; three of `index`, or of
// the corners themselves, make a triangle
export function highestIn(corners: ArrayLike<number>, index: ArrayLike<number> | null, first: number, count: number, { at, half, height }: Space): number {
  let top = 0;
  const lo = [at[0] - half[0], at[1] - half[1]], hi = [at[0] + half[0], at[1] + half[1]];
  for (let i = first; i + 2 < first + count; i += 3) {
    const a = 3 * (index ? index[i] : i), b = 3 * (index ? index[i + 1] : i + 1), c = 3 * (index ? index[i + 2] : i + 2);
    const xa = corners[a], xb = corners[b], xc = corners[c];  // (a million triangles: nothing is made for those far off)
    if ((xa <= lo[0] && xb <= lo[0] && xc <= lo[0]) || (xa >= hi[0] && xb >= hi[0] && xc >= hi[0])) continue;
    const za = corners[a + 2], zb = corners[b + 2], zc = corners[c + 2];
    if ((za <= lo[1] && zb <= lo[1] && zc <= lo[1]) || (za >= hi[1] && zb >= hi[1] && zc >= hi[1])) continue;
    const ya = corners[a + 1], yb = corners[b + 1], yc = corners[c + 1];
    if ((ya <= top && yb <= top && yc <= top) || (ya >= height && yb >= height && yc >= height)) continue;
    let shape = [[xa, ya, za], [xb, yb, zb], [xc, yc, zc]];
    // cut off what is outside: a long hull plate reaches into the box without having a corner in it
    for (const [axis, limit, sign] of [[0, lo[0], 1], [0, hi[0], -1], [2, lo[1], 1], [2, hi[1], -1], [1, height, -1]] as const) {
      const inside = (p: number[]) => (p[axis] - limit) * sign >= 0;
      shape = shape.flatMap((p, k) => {
        const q = shape[(k + 1) % shape.length], part = (limit - p[axis]) / (q[axis] - p[axis]);
        const cut = inside(p) !== inside(q) ? [p.map((v, n) => v + (q[n] - v) * part)] : [];
        return inside(p) ? [p, ...cut] : cut;
      });
    }
    for (const p of shape) top = Math.max(top, p[1]);
  }
  return top;
}
