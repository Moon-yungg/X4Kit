// What of a face the mapping looks at: how far chosen points of the tracked face have moved from the person's own
// neutral look, with the head's place, size and turning taken out. Points move in proportion to a face shape, where the
// tracker's 52 scores are squashed (a whole blink of a game head scores 0.13 to 0.5), and they are what decides how a
// mouth looks. docs/ANIMATIONS.md "Webcam", "How the mapping works"

const lips = [61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291, 185, 40, 39, 37, 0, 267, 269, 270, 409, 78, 95, 88, 178, 87, 14, 317, 402, 318, 324, 308, 191, 80, 81, 82, 13, 312, 311, 310, 415];
const lower = [152, 148, 377, 176, 400, 199, 175, 205, 425, 50, 280, 187, 411, 98, 327, 2];  // chin, cheeks, nostrils
const lids = [159, 145, 158, 153, 160, 144, 386, 374, 385, 380, 387, 373];
const brows = [70, 63, 105, 66, 107, 55, 65, 52, 53, 46, 300, 293, 334, 296, 336, 285, 295, 282, 283, 276];
export const points = [...lips, ...lower, ...lids, ...brows];
// what hardly moves with the face: bridge of the nose, corners of the eyes, temples, forehead
const still = [168, 6, 197, 195, 33, 133, 362, 263, 127, 356, 234, 454, 10, 151, 9, 132, 361];

export const featureCount = points.length * 3;
export const landmarkCount = 478;  // 468 of the face, 10 of the irises
// depth is guessed by the tracker, so it counts half; brows move little and are noisy
const weight = Float32Array.from({ length: featureCount }, (_, i) => (i % 3 === 2 ? 0.5 : 1) * (i >= (points.length - brows.length) * 3 ? 0.7 : 1) * 10);

type Points = ArrayLike<number>;  // x y z of each landmark, in one unit (x and z of the tracker are per picture width)

// a face in its own size: the origin between the eyes, 1 between their outer corners
export function normalized(p: Points): Float32Array {
  const d = Math.hypot(p[33 * 3] - p[263 * 3], p[33 * 3 + 1] - p[263 * 3 + 1], p[33 * 3 + 2] - p[263 * 3 + 2]) || 1;
  return Float32Array.from({ length: p.length }, (_, i) => (p[i] - p[168 * 3 + (i % 3)]) / d);
}

// The turn (a 3 x 3 matrix by rows), size and place that bring the still points of `p` onto those of `to`, least
// squares: Horn's closed form, the turn as the strongest eigenvector of a 4 x 4 matrix
export function align(p: Points, to: Points): (i: number) => [number, number, number] {
  const mp = [0, 0, 0], mt = [0, 0, 0];
  for (const i of still) for (let k = 0; k < 3; ++k) (mp[k] += p[i * 3 + k] / still.length), (mt[k] += to[i * 3 + k] / still.length);
  const s = Array.from({ length: 3 }, () => [0, 0, 0]);
  let size = 0;
  for (const i of still)
    for (let a = 0; a < 3; ++a) {
      const v = p[i * 3 + a] - mp[a];
      size += v * v;
      for (let b = 0; b < 3; ++b) s[a][b] += v * (to[i * 3 + b] - mt[b]);
    }
  const [[xx, xy, xz], [yx, yy, yz], [zx, zy, zz]] = s;
  const n = [
    [xx + yy + zz, yz - zy, zx - xz, xy - yx],
    [yz - zy, xx - yy - zz, xy + yx, zx + xz],
    [zx - xz, xy + yx, -xx + yy - zz, yz + zy],
    [xy - yx, zx + xz, yz + zy, -xx - yy + zz],
  ];
  const [w, x, y, z] = strongest(n);
  const r = [
    [w * w + x * x - y * y - z * z, 2 * (x * y - w * z), 2 * (x * z + w * y)],
    [2 * (x * y + w * z), w * w - x * x + y * y - z * z, 2 * (y * z - w * x)],
    [2 * (x * z - w * y), 2 * (y * z + w * x), w * w - x * x - y * y + z * z],
  ];
  let along = 0;
  for (let a = 0; a < 3; ++a) for (let b = 0; b < 3; ++b) along += r[b][a] * s[a][b];
  const scale = size > 0 ? along / size : 1;
  return (i) => {
    const v = [p[i * 3] - mp[0], p[i * 3 + 1] - mp[1], p[i * 3 + 2] - mp[2]];
    return [0, 1, 2].map((b) => scale * (r[b][0] * v[0] + r[b][1] * v[1] + r[b][2] * v[2]) + mt[b]) as [number, number, number];
  };
}

// the eigenvector of the largest eigenvalue of a symmetric matrix (Jacobi)
function strongest(m: number[][]): number[] {
  const a = m.map((r) => [...r]), n = a.length;
  const v = a.map((_, i) => a.map((_, j) => Number(i === j)));
  for (let sweep = 0; sweep < 30; ++sweep) {
    let off = 0;
    for (let i = 0; i < n; ++i) for (let j = i + 1; j < n; ++j) off += a[i][j] * a[i][j];
    if (off < 1e-22) break;
    for (let i = 0; i < n; ++i)
      for (let j = i + 1; j < n; ++j) {
        if (Math.abs(a[i][j]) < 1e-15) continue;
        const h = (a[j][j] - a[i][i]) / (2 * a[i][j]), t = (h < 0 ? -1 : 1) / (Math.abs(h) + Math.sqrt(h * h + 1)), c = 1 / Math.sqrt(t * t + 1), s = t * c;
        for (let k = 0; k < n; ++k) [a[k][i], a[k][j]] = [c * a[k][i] - s * a[k][j], s * a[k][i] + c * a[k][j]];
        for (let k = 0; k < n; ++k) [a[i][k], a[j][k]] = [c * a[i][k] - s * a[j][k], s * a[i][k] + c * a[j][k]];
        for (let k = 0; k < n; ++k) [v[k][i], v[k][j]] = [c * v[k][i] - s * v[k][j], s * v[k][i] + c * v[k][j]];
      }
  }
  let best = 0;
  for (let i = 1; i < n; ++i) if (a[i][i] > a[best][best]) best = i;
  return v.map((r) => r[best]);
}

// where the chosen points stand, in the common face `canon`
export function placed(p: Points, canon: Points): Float32Array {
  const at = align(p, canon), out = new Float32Array(featureCount);
  points.forEach((i, k) => out.set(at(i), k * 3));
  return out;
}
// How far each eye is shut against `neutral`, 0 open as then, 1 shut: the gap between the lids at three places, of
// placed() faces. [the person's left, right]; their left eye is at +x (the tracker sees the picture unmirrored)
const lidPairs = [[159, 145], [158, 153], [160, 144], [386, 374], [385, 380], [387, 373]].map(([a, b]) => [points.indexOf(a), points.indexOf(b)]);
export function shut(now: Float32Array, neutral: Float32Array): [number, number] {
  const gap = (f: Float32Array, k: number) => {
    let sum = 0;
    for (const [a, b] of lidPairs.slice(k * 3, k * 3 + 3)) sum += Math.hypot(f[a * 3] - f[b * 3], f[a * 3 + 1] - f[b * 3 + 1]);
    return sum;
  };
  const side = (k: number) => Math.min(1, Math.max(0, 1 - gap(now, k) / Math.max(1e-6, gap(neutral, k))));
  const firstIsLeft = neutral[lidPairs[0][0] * 3] > neutral[lidPairs[3][0] * 3];
  return firstIsLeft ? [side(0), side(1)] : [side(1), side(0)];
}
export const moved = (now: Float32Array, neutral: Float32Array): Float32Array => now.map((v, i) => (v - neutral[i]) * weight[i]);

// the tracker's landmarks as it gives them: x and z in picture widths, y in heights
export function unpackLandmarks(list: readonly { x: number; y: number; z: number }[], aspect: number): Float32Array {
  const out = new Float32Array(list.length * 3);
  list.forEach((p, i) => out.set([p.x * aspect, p.y, p.z * aspect], i * 3));
  return out;
}

// the middle of several looks, point by point: one odd picture does not shift it
export function median(rows: readonly Float32Array[]): Float32Array {
  const out = new Float32Array(rows[0]?.length ?? 0);
  for (let i = 0; i < out.length; ++i) {
    const v = rows.map((r) => r[i]).sort((a, b) => a - b);
    out[i] = (v[(v.length - 1) >> 1] + v[v.length >> 1]) / 2;
  }
  return out;
}
