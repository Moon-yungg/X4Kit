// Doors, hatches and lockers of a model somebody walks through: by themselves for whoever comes near, as in the game, or
// with a key. What moves how comes from the game's animations (core: ModelDoor).
import { Box3, Matrix4, Quaternion, Vector3 } from "three";

export interface PartDoor {
  id: string;        // what opens together
  nearby: boolean;
  range: number;     // metres over the ground
  seconds: number;
  handle?: boolean;  // what a hand takes hold of; without one, any of its parts
  way: { at: [number, number, number]; turn: [number, number, number, number] }[];  // from shut to open; game space
}

// a movement of the ship that takes the part along (core: ModelMove)
export interface PartMotion {
  id: string;
  seconds: number;
  back: number;
  way: PartDoor["way"];
}
// where a movement is and what goes on: "loop" begins anew at its end
export interface MotionState { id: string; seconds: number; back: number; at: number; runs: boolean }

const kHigh = 0.25;      // <triggerranges default_y>
const kArm = 2.5;        // how far away something can be opened by hand
const kAside = Math.cos((50 * Math.PI) / 180);
export const kPassable = 0.6;  // so far open one gets through

const matrixOf = ({ at: [x, y, z], turn: [i, j, k, w] }: PartDoor["way"][number]) =>
  new Matrix4().compose(new Vector3(x, y, -z), new Quaternion(-i, -j, k, w).normalize(), new Vector3(1, 1, 1));  // (z is mirrored here)

// what the part is moved by, `open` from 0 to 1
export function doorMatrix(way: PartDoor["way"], open: number): Matrix4 {
  if (!way.length) return new Matrix4();
  const at = Math.min(1, Math.max(0, open)) * (way.length - 1), i = Math.min(Math.floor(at), Math.max(0, way.length - 2));
  const from = matrixOf(way[i]), to = matrixOf(way[Math.min(i + 1, way.length - 1)]);
  const p = new Vector3(), q = new Quaternion(), s = new Vector3(), p1 = new Vector3(), q1 = new Quaternion();
  from.decompose(p, q, s);
  to.decompose(p1, q1, s);
  return new Matrix4().compose(p.lerp(p1, at - i), q.slerp(q1, at - i), new Vector3(1, 1, 1));
}

export class Doors {
  private all: { id: string; nearby: boolean; range: number; seconds: number; box: Box3; handle: Box3; open: number; wanted: boolean }[] = [];

  // `parts`: with the box each fills while shut. `show`: a door is that far open now
  constructor(parts: readonly { door: PartDoor; box: Box3 }[], private show: (id: string, open: number) => void) {
    for (const { door, box } of parts) {
      let same = this.all.find((d) => d.id === door.id);
      if (!same) this.all.push((same = { id: door.id, nearby: door.nearby, range: door.range, seconds: Math.max(0.05, door.seconds), box: new Box3(), handle: new Box3(), open: 0, wanted: false }));
      if (door.way.length) same.box.union(box);
      if (door.handle) same.handle.union(box);
    }
  }
  index(id: string) {
    return this.all.findIndex((d) => d.id === id);
  }
  passable(index: number) {
    return this.all[index].open >= kPassable;
  }
  get states() {
    return this.all.map((d) => ({ id: d.id, nearby: d.nearby, open: d.open, at: (d.handle.isEmpty() ? d.box : d.handle).getCenter(new Vector3()).toArray() }));
  }

  // the one a hand reaches: the nearest to where the eyes look
  reach(eyes: Vector3, way: Vector3): number {
    let best = -1, most = kAside;
    const to = new Vector3(), ahead = way.clone().normalize();
    this.all.forEach((d, i) => {
      const box = d.handle.isEmpty() ? d.box : d.handle;
      if (d.nearby || box.isEmpty() || box.distanceToPoint(eyes) > kArm) return;
      // (looked right at, or into the box of a large one: the place on it nearest to the look)
      box.clampPoint(eyes.clone().addScaledVector(ahead, Math.min(kArm, box.getCenter(to).distanceTo(eyes))), to).sub(eyes);
      const straight = to.length() < 0.05 ? 1 : to.normalize().dot(ahead);
      if (straight > most) most = straight, best = i;
    });
    return best;
  }
  use(eyes: Vector3, way: Vector3): boolean {
    const door = this.all[this.reach(eyes, way)];
    if (door) door.wanted = !door.wanted;
    return !!door;
  }

  // `seconds` later, with somebody at `foot`; `inTheWay`: a door that shuts would shut on them. True while something moves
  step(seconds: number, foot: Vector3, tall: number, inTheWay: (index: number) => boolean): boolean {
    let moves = false;
    this.all.forEach((d, i) => {
      if (d.nearby) {
        const aside = Math.hypot(Math.max(d.box.min.x - foot.x, 0, foot.x - d.box.max.x), Math.max(d.box.min.z - foot.z, 0, foot.z - d.box.max.z));
        d.wanted = aside <= d.range && d.box.min.y <= foot.y + tall + kHigh && d.box.max.y >= foot.y - kHigh;
      }
      if (d.open === (d.wanted ? 1 : 0)) return;
      let open = d.wanted ? Math.min(1, d.open + seconds / d.seconds) : Math.max(0, d.open - seconds / d.seconds);
      if (d.open >= kPassable && open < kPassable && inTheWay(i)) d.wanted = true, open = d.open;
      d.open = open;
      moves = true;
      this.show(d.id, open);
    });
    return moves;
  }
}
