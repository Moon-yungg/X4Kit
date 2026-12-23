// Rotations as people say them: degrees sideways (to the right positive), up, and about the own axis. The game writes
// quaternions; core/src/entity.cpp (angles_text, angles_rotation) does the same sums, and its test the same pairs.
export type Quat = [number, number, number, number];  // x, y, z, w
export type Angles = [number, number, number];        // turn, pitch, roll

const rad = Math.PI / 180;

export function times(a: Quat, b: Quat): Quat {
  const [x, y, z, w] = a, [X, Y, Z, W] = b;
  return [w * X + x * W + y * Z - z * Y, w * Y - x * Z + y * W + z * X, w * Z + x * Y - y * X + z * W, w * W - x * X - y * Y - z * Z];
}
export const inverse = ([x, y, z, w]: Quat): Quat => [-x, -y, -z, w];
export function rotate(q: Quat, v: readonly number[]): [number, number, number] {
  const r = times(times(q, [v[0], v[1], v[2], 0]), inverse(q));
  return [r[0], r[1], r[2]];
}

export function rotationOf([turn, pitch, roll]: Angles): Quat {
  const h = rad / 2;
  return times(times([0, Math.sin(turn * h), 0, Math.cos(turn * h)], [-Math.sin(pitch * h), 0, 0, Math.cos(pitch * h)]), [0, 0, Math.sin(roll * h), Math.cos(roll * h)]);
}

const tidy = (v: number) => {
  let r = Math.round(v * 100) / 100;
  if (r <= -180) r += 360;
  return r === 0 ? 0 : r;  // no -0
};
export function anglesOf(q: Quat): Angles {
  const n = Math.hypot(...q);
  if (!n) return [0, 0, 0];
  const u = q.map((v) => v / n) as Quat;
  return anglesOfAxes(rotate(u, [0, 0, 1]), rotate(u, [0, 1, 0]), rotate(u, [1, 0, 0]));
}
type Axis = readonly [number, number, number];
function anglesOfAxes(front: Axis, up: Axis, right: Axis): Angles {
  const pitch = Math.asin(Math.max(-1, Math.min(1, front[1]))) / rad;
  // straight up or down, turn and roll are the same movement: all of it is the turn
  if (Math.abs(front[1]) > 0.999999) return [tidy(Math.atan2(-right[2], right[0]) / rad), tidy(pitch), 0];
  return [tidy(Math.atan2(front[0], front[2]) / rad), tidy(pitch), tidy(Math.atan2(right[1], up[1]) / rad)];
}

export const anglesText = (a: Angles) => a.map((v) => String(tidy(v))).join(" ");
export function readAngles(text: string | undefined): Angles {
  const n = (text ?? "").trim().split(/\s+/).map(Number);
  return n.length === 3 && n.every(Number.isFinite) ? (n as Angles) : [0, 0, 0];
}
// the same on the ship's other side
export const mirrored = ([turn, pitch, roll]: Angles): Angles => [tidy(-turn), pitch, tidy(-roll)];

// standing on a surface with this normal, and looking as far to the ship's front as that allows; on its nose or stern: up
export function standingOn(normal: readonly [number, number, number]): Angles {
  const n = Math.hypot(...normal) || 1, up = normal.map((v) => v / n) as unknown as Axis;
  const along: Axis = Math.abs(up[2]) > 0.99 ? [0, 1, 0] : [0, 0, 1], d = along[0] * up[0] + along[1] * up[1] + along[2] * up[2];
  const f = along.map((v, i) => v - d * up[i]), l = Math.hypot(...f), front = f.map((v) => v / l) as unknown as Axis;
  return anglesOfAxes(front, up, [up[1] * front[2] - up[2] * front[1], up[2] * front[0] - up[0] * front[2], up[0] * front[1] - up[1] * front[0]]);
}
