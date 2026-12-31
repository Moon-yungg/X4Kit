// What stands in a gun's way, for every direction it can turn to. The game casts its ray from the muzzle as the gun is turned
// (X4.exe 9.00, docs/formats/flight.md "What is in the way"), not from its pivot, so each direction has a place of its own to
// look from. Runs in a worker (fire.worker.ts): a large ship has a million triangles. Scene space: the game's with z mirrored.
import { rotate, type Quat } from "./angles";
import { cellsOf, directionOf, type FiringRange } from "./fireAngles";

export interface HullPart {
  array: Float32Array; stride: number; offset: number;  // of the corners' places
  index: ArrayLike<number>;
  ranges: { first: number; count: number }[];
  matrix: number[];  // column by column, as three.js has it
  owner: string;     // the slot it hangs in, in lower case: a gun is not in its own way
}
export interface FireAsk { at: [number, number, number]; turn: Quat; slot: string; range: FiringRange }
// row by row from the lowest tilt, each from the leftmost direction; the middles of the cells
export interface FireField {
  across: number; high: number;
  far: Float32Array;     // how far a shot gets from its muzzle; kFree: past the ship
  pivotFar: Float32Array;  // the same place seen from the pivot
  muzzle: Uint8Array;    // which one that is
}
export const kFree = 60000;
const kRays = 130000, kLeaf = 6, kMuzzles = 16;

const rad = Math.PI / 180;

// where a muzzle is once the gun is turned: tilted about the one pivot, then carried round the other. The gun's space
export function turnedMuzzle(r: FiringRange, muzzle: readonly number[], yaw: number, tilt: number): [number, number, number] {
  const [ax, , az] = r.at ?? [0, 0, 0], [, ty, tz] = r.tiltAt ?? r.at ?? [0, 0, 0];
  let [x, y, z] = muzzle;
  if (r.tilts) {
    const c = Math.cos(tilt * rad), s = Math.sin(tilt * rad), h = y - ty, d = z - tz;
    y = ty + h * c + d * s, z = tz + d * c - h * s;
  }
  if (r.turns) {
    const c = Math.cos(yaw * rad), s = Math.sin(yaw * rad), a = x - ax, d = z - az;
    x = ax + a * c + d * s, z = az + d * c - a * s;
  }
  return [x, y, z];
}
export const muzzlesOf = (r: FiringRange) => (r.muzzles?.length ? r.muzzles.slice(0, kMuzzles) : [r.at ?? [0, 0, 0]]);

// a tree of boxes about the triangles
export class Hull {
  private corners: Float32Array;  // nine a triangle, in the order of the tree
  private owners: Uint16Array;
  private names: string[] = [];
  private boxes: Float32Array;    // six a node
  private links: Int32Array;      // two a node: its children, or where its triangles begin and -(how many)
  private nodes = 0;
  readonly size: number;

  constructor(parts: readonly HullPart[]) {
    let n = 0;
    for (const p of parts) for (const r of p.ranges) n += Math.floor(r.count / 3);
    const corners = new Float32Array(n * 9), owners = new Uint16Array(n), middles = new Float32Array(n * 3), known = new Map<string, number>();
    let k = 0;
    for (const { array, stride, offset, index, ranges, matrix: m, owner } of parts) {
      if (!known.has(owner)) known.set(owner, this.names.push(owner) - 1);
      const own = known.get(owner)!;
      for (const { first, count } of ranges)
        for (let i = first; i + 2 < Math.min(first + count, index.length); i += 3) {
          let sound = true;
          for (let c = 0; c < 3; ++c) {
            const at = index[i + c] * stride + offset, x = array[at], y = array[at + 1], z = array[at + 2];
            for (let a = 0; a < 3; ++a) {
              const v = m[a] * x + m[4 + a] * y + m[8 + a] * z + m[12 + a];
              corners[k * 9 + c * 3 + a] = v;
              sound &&= Number.isFinite(v);
            }
          }
          if (!sound) continue;
          for (let a = 0; a < 3; ++a) middles[k * 3 + a] = (corners[k * 9 + a] + corners[k * 9 + 3 + a] + corners[k * 9 + 6 + a]) / 3;
          owners[k++] = own;
        }
    }
    this.size = k;
    const order = new Uint32Array(k).map((_, i) => i);
    this.boxes = new Float32Array(Math.max(1, 2 * k) * 6), this.links = new Int32Array(Math.max(1, 2 * k) * 2);
    if (k) this.split(order, corners, middles, 0, k);
    this.corners = new Float32Array(k * 9), this.owners = new Uint16Array(k);
    order.forEach((t, i) => (this.corners.set(corners.subarray(t * 9, t * 9 + 9), i * 9), (this.owners[i] = owners[t])));
  }

  private split(order: Uint32Array, corners: Float32Array, middles: Float32Array, from: number, to: number): number {
    const node = this.nodes++, b = this.boxes, low = [Infinity, Infinity, Infinity], high = [-Infinity, -Infinity, -Infinity];
    b.fill(Infinity, node * 6, node * 6 + 3), b.fill(-Infinity, node * 6 + 3, node * 6 + 6);
    for (let i = from; i < to; ++i) {
      const t = order[i];
      for (let a = 0; a < 3; ++a) {
        for (let c = 0; c < 3; ++c) {
          const v = corners[t * 9 + c * 3 + a];
          if (v < b[node * 6 + a]) b[node * 6 + a] = v;
          if (v > b[node * 6 + 3 + a]) b[node * 6 + 3 + a] = v;
        }
        const m = middles[t * 3 + a];
        if (m < low[a]) low[a] = m;
        if (m > high[a]) high[a] = m;
      }
    }
    const wide = high.map((v, a) => v - low[a]), axis = wide.indexOf(Math.max(...wide));
    if (to - from <= kLeaf) return (this.links[node * 2] = from), (this.links[node * 2 + 1] = from - to), node;
    // at the middle of the longest side; where that parts nothing well, half and half
    const half = (low[axis] + high[axis]) / 2;
    let at = from;
    for (let i = from; i < to; ++i) if (middles[order[i] * 3 + axis] < half) [order[i], order[at]] = [order[at], order[i]], at++;
    if (Math.min(at - from, to - at) < (to - from) / 32) {
      order.subarray(from, to).sort((x, y) => middles[x * 3 + axis] - middles[y * 3 + axis]);
      at = (from + to) >> 1;
    }
    const left = this.split(order, corners, middles, from, at), right = this.split(order, corners, middles, at, to);
    this.links[node * 2] = left, this.links[node * 2 + 1] = right;
    return node;
  }

  private stack = new Int32Array(256);
  // how far along a unit direction the first triangle is that is not `without`'s; kFree: none
  cast(o: readonly number[], d: readonly number[], without: string): number {
    if (!this.size) return kFree;
    const { boxes: b, links, corners: p, owners, stack } = this, own = this.names.indexOf(without);
    const ix = 1 / d[0], iy = 1 / d[1], iz = 1 / d[2];
    let best = kFree, top = 0;
    const enters = (n: number) => {
      const i = n * 6;
      // (0 * infinity is no number: a ray in the plane of a side counts as inside)
      let a = (b[i] - o[0]) * ix, c = (b[i + 3] - o[0]) * ix, near = Math.min(a, c), far = Math.max(a, c);
      if (Number.isNaN(near)) near = -Infinity, far = Infinity;
      a = (b[i + 1] - o[1]) * iy, c = (b[i + 4] - o[1]) * iy;
      if (!Number.isNaN(a + c)) near = Math.max(near, Math.min(a, c)), far = Math.min(far, Math.max(a, c));
      a = (b[i + 2] - o[2]) * iz, c = (b[i + 5] - o[2]) * iz;
      if (!Number.isNaN(a + c)) near = Math.max(near, Math.min(a, c)), far = Math.min(far, Math.max(a, c));
      return far >= Math.max(near, 0) && near < best ? Math.max(near, 0) : Infinity;
    };
    stack[top++] = 0;
    while (top) {
      const n = stack[--top], first = links[n * 2], other = links[n * 2 + 1];
      if (enters(n) === Infinity) continue;
      if (other >= 0) {
        const l = enters(first), r = enters(other);
        // the nearer one next
        if (l < r) { if (r < Infinity) stack[top++] = other; stack[top++] = first; }
        else { if (l < Infinity) stack[top++] = first; if (r < Infinity) stack[top++] = other; }
        continue;
      }
      for (let t = first; t < first - other; ++t) {
        if (owners[t] === own) continue;
        const i = t * 9;
        const ux = p[i + 3] - p[i], uy = p[i + 4] - p[i + 1], uz = p[i + 5] - p[i + 2], vx = p[i + 6] - p[i], vy = p[i + 7] - p[i + 1], vz = p[i + 8] - p[i + 2];
        const hx = d[1] * vz - d[2] * vy, hy = d[2] * vx - d[0] * vz, hz = d[0] * vy - d[1] * vx, det = ux * hx + uy * hy + uz * hz;
        if (det === 0) continue;
        const sx = o[0] - p[i], sy = o[1] - p[i + 1], sz = o[2] - p[i + 2], u = (sx * hx + sy * hy + sz * hz) / det;
        if (!(u >= 0 && u <= 1)) continue;
        const qx = sy * uz - sz * uy, qy = sz * ux - sx * uz, qz = sx * uy - sy * ux, v = (d[0] * qx + d[1] * qy + d[2] * qz) / det;
        if (!(v >= 0 && u + v <= 1)) continue;
        const far = (vx * qx + vy * qy + vz * qz) / det;
        if (far >= 0 && far < best) best = far;
      }
    }
    return best;
  }
}

// how finely it is looked at: a degree, or coarser for a gun of many muzzles
export function cellsAcross(r: FiringRange): { across: number; high: number } {
  const { yaw, tilt } = cellsOf(r), w = yaw[1] - yaw[0], h = tilt[1] - tilt[0];
  const step = Math.max(1, Math.sqrt((w * h * muzzlesOf(r).length) / kRays));
  return { across: Math.max(8, Math.ceil(w / step)), high: Math.max(8, Math.ceil(h / step)) };
}

export function fireField(hull: Hull, { at, turn, slot, range }: FireAsk): FireField {
  const { yaw, tilt } = cellsOf(range), { across, high } = cellsAcross(range), muzzles = muzzlesOf(range), n = across * high;
  const f: FireField = { across, high, far: new Float32Array(n), pivotFar: new Float32Array(n), muzzle: new Uint8Array(n) };
  const scene = (v: readonly number[]): [number, number, number] => {
    const [x, y, z] = rotate(turn, v);
    return [x + at[0], y + at[1], -(z + at[2])];
  };
  const pivot = scene(range.at ?? [0, 0, 0]), without = slot.toLowerCase();
  for (let i = 0; i < high; ++i)
    for (let k = 0; k < across; ++k) {
      const y = yaw[0] + ((yaw[1] - yaw[0]) * (k + 0.5)) / across, x = tilt[0] + ((tilt[1] - tilt[0]) * (i + 0.5)) / high;
      const w = rotate(turn, directionOf(y, x)), d = [w[0], w[1], -w[2]], c = i * across + k;
      f.far[c] = f.pivotFar[c] = kFree;
      // a gun goes on to its next muzzle only once it has fired: one that is blocked holds up the others
      muzzles.forEach((m, which) => {
        const o = scene(turnedMuzzle(range, m, y, x)), far = hull.cast(o, d, without);
        if (far >= f.far[c]) return;
        f.far[c] = far, f.muzzle[c] = which;
        f.pivotFar[c] = Math.hypot(...o.map((v, a) => v + d[a] * far - pivot[a]));
      });
    }
  return f;
}
