// The directions of a gun laid flat (FireMap.tsx). A turret's is a compass seen from above: straight up in the middle, its
// lowest tilt at the rim, the way it faces at the top. A gun that only looks ahead gets a window: sideways and up as seen
// from behind it. Places go from 0 to 1, right and down.
import { cellsOf, type FiringRange } from "./firingRange";

export interface Layout { round: boolean; yaw: [number, number]; tilt: [number, number] }

export function layoutOf(r: FiringRange): Layout {
  const { yaw, tilt } = cellsOf(r);
  return { round: tilt[1] > 45 || yaw[1] - yaw[0] > 180, yaw, tilt };
}

const rad = Math.PI / 180;
const within = (v: number, [a, b]: [number, number]) => v >= a - 1e-6 && v <= b + 1e-6;

// null: outside of what it reaches
export function wayAt(l: Layout, x: number, y: number): [number, number] | null {
  if (!l.round) {
    const span = Math.max(l.yaw[1] - l.yaw[0], l.tilt[1] - l.tilt[0]);  // both ways to the same scale
    const way: [number, number] = [(l.yaw[0] + l.yaw[1]) / 2 + (x - 0.5) * span, (l.tilt[0] + l.tilt[1]) / 2 - (y - 0.5) * span];
    return within(way[0], l.yaw) && within(way[1], l.tilt) ? way : null;
  }
  const r = Math.hypot(x - 0.5, y - 0.5) * 2;
  if (r > 1) return null;
  const way: [number, number] = [r ? Math.atan2(x - 0.5, 0.5 - y) / rad : 0, 90 - r * (90 - l.tilt[0])];
  return within(way[1], l.tilt) && (within(way[0], l.yaw) || within(way[0] + 360, l.yaw) || within(way[0] - 360, l.yaw)) ? way : null;
}
