// Which mixture of shapes, none negative, comes closest to a movement; and the filters that take the tremble out

// Least squares with x >= 0 for `count` columns (each `rows` long), by coordinate descent on the normal equations, which
// always converges for them and may start from the last picture's answer. `once` costs every bit of a shape a little, so few are
// used; `spread` keeps shapes that look alike from taking turns
export class Mixer {
  private gram: Float64Array;
  private columns: readonly Float32Array[];
  constructor(columns: readonly Float32Array[], once: ArrayLike<number>, spread = 0.3) {
    this.columns = columns;
    const n = columns.length;
    this.gram = new Float64Array(n * n);
    for (let i = 0; i < n; ++i) for (let j = i; j < n; ++j) this.gram[i * n + j] = this.gram[j * n + i] = dot(columns[i], columns[j]) + once[i] * once[j] + (i === j ? spread * spread : 0);
  }
  solve(target: Float32Array, start?: ArrayLike<number>): Float64Array {
    const n = this.columns.length, g = this.gram, x = new Float64Array(n), b = this.columns.map((c) => dot(c, target));
    if (start) for (let i = 0; i < n; ++i) x[i] = start[i] || 0;
    for (let round = 0; round < 400; ++round) {
      let change = 0;
      for (let i = 0; i < n; ++i) {
        let r = b[i];
        for (let j = 0; j < n; ++j) r -= g[i * n + j] * x[j];
        const next = Math.max(0, x[i] + (g[i * n + i] > 0 ? r / g[i * n + i] : 0));
        change = Math.max(change, Math.abs(next - x[i]));
        x[i] = next;
      }
      if (change < 1e-5) break;
    }
    return x;
  }
}
export function dot(a: ArrayLike<number>, b: ArrayLike<number>): number {
  let s = 0;
  for (let i = 0; i < a.length; ++i) s += a[i] * b[i];
  return s;
}
// what is left of `v` without its part along the directions `out` (unit length, at right angles)
export function without(v: Float32Array, out: readonly Float32Array[]): Float32Array {
  const r = Float32Array.from(v);
  for (const u of out) {
    const d = dot(v, u);
    for (let i = 0; i < r.length; ++i) r[i] -= d * u[i];
  }
  return r;
}

// One Euro filter (Casiez, Roussel, Vogel 2012): smooths what stands still, follows what moves fast. `calm` in Hz: lower is
// smoother; `follow`: how much a movement loosens it
export class OneEuro {
  private value = NaN;
  private speed = 0;
  private time = 0;
  private calm: number;
  private follow: number;
  constructor(calm = 1.5, follow = 6) {
    this.calm = calm;
    this.follow = follow;
  }
  next(v: number, time: number): number {
    const dt = time - this.time;
    this.time = time;
    if (Number.isNaN(this.value) || dt <= 0) return (this.value = Number.isNaN(this.value) ? v : this.value);
    const part = (cutoff: number) => 1 / (1 + 1 / (2 * Math.PI * cutoff * dt));
    this.speed += part(1) * ((v - this.value) / dt - this.speed);
    this.value += part(this.calm + this.follow * Math.abs(this.speed)) * (v - this.value);
    return this.value;
  }
}

// a recorded curve, where the end is known: forward and backward, so nothing comes late
export function smooth(times: ArrayLike<number>, values: ArrayLike<number>, calm: number, follow = 6): Float32Array {
  const n = values.length, there = new OneEuro(calm, follow), back = new OneEuro(calm, follow), out = new Float32Array(n);
  for (let i = 0; i < n; ++i) out[i] = there.next(values[i], times[i]) / 2;
  for (let i = n - 1; i >= 0; --i) out[i] += back.next(values[i], times[n - 1] - times[i]) / 2;
  return out;
}
