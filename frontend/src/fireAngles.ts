// How far a gun turns, and the directions that makes. Without three.js: a worker reads it too
// host model.slots / model.info: degrees from straight ahead, up and to the right positive; no limits: all around
export interface FiringRange {
  turns: boolean;
  tilts: boolean;
  yaw?: [number, number];
  tilt?: [number, number];
  at?: [number, number, number];  // the pivot, from where the gun is fixed
  tiltAt?: [number, number, number];      // the one it tilts about
  muzzles?: [number, number, number][];  // where its shots leave it while it looks ahead
}

// what turns at all has a field of fire to show; a fixed gun has only its muzzles
export const turning = (r: FiringRange | null | undefined) => (r && (r.turns || r.tilts) ? r : null);

const rad = Math.PI / 180;
export const directionOf = (yaw: number, tilt: number): [number, number, number] =>
  [Math.sin(yaw * rad) * Math.cos(tilt * rad), Math.sin(tilt * rad), Math.cos(yaw * rad) * Math.cos(tilt * rad)];

// what does not move at all is a narrow strip, so that it still shows
export function cellsOf(r: FiringRange): { yaw: [number, number]; tilt: [number, number] } {
  const wide = ([a, b]: [number, number]): [number, number] => (b - a < 2 ? [(a + b) / 2 - 1, (a + b) / 2 + 1] : [a, b]);
  return { yaw: wide(r.turns ? (r.yaw ?? [-180, 180]) : [0, 0]), tilt: wide(r.tilts ? (r.tilt ?? [-90, 90]) : [0, 0]) };
}
