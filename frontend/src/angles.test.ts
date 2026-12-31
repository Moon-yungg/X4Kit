import { expect, test } from "vitest";
import { anglesOf, anglesText, mirrored, readAngles, rotate, rotationOf, type Angles, type Quat } from "./angles";
import { layoutOf, wayAt } from "./fireLayout";
import { cellsOf, directionOf, type FiringRange } from "./fireAngles";
import { fireField, Hull, kFree, turnedMuzzle, type HullPart } from "./fireRays";
import { Sight } from "./firingRange";

// (tests/test_entity.cpp has the same pairs)
const pairs: [Angles, Quat][] = [
  [[0, 0, 0], [0, 0, 0, 1]], [[90, 0, 0], [0, Math.SQRT1_2, 0, Math.SQRT1_2]], [[0, 90, 0], [-Math.SQRT1_2, 0, 0, Math.SQRT1_2]],
  [[0, 0, 180], [0, 0, 1, 0]], [[30, 20, -50], [-0.259736, 0.16012, -0.361284, 0.88112]],
];

test("angles and rotations as the core has them", () => {
  for (const [a, q] of pairs) {
    rotationOf(a).forEach((v, i) => expect(v).toBeCloseTo(q[i], 4));
    expect(anglesOf(q)).toEqual(a);
  }
  expect(anglesOf([0, 0, 0, 0])).toEqual([0, 0, 0]);
  expect(anglesText([-180, 0, -0])).toBe("180 0 0");
  expect(readAngles("1 x 2")).toEqual([0, 0, 0]);
});

test("every rotation reads back", () => {
  for (let turn = -180; turn <= 180; turn += 45)
    for (let pitch = -90; pitch <= 90; pitch += 30)
      for (let roll = -180; roll <= 180; roll += 45) {
        const q = rotationOf([turn, pitch, roll]), r = rotationOf(anglesOf(q));
        expect(Math.abs(q.reduce((n, v, i) => n + v * r[i], 0))).toBeCloseTo(1, 4);
      }
});

test("the other side is the mirror image", () => {
  const a: Angles = [30, 20, -50], v = [0.3, 0.5, 0.8];
  const one = rotate(rotationOf(a), v), other = rotate(rotationOf(mirrored(a)), [-v[0], v[1], v[2]]);
  expect(other[0]).toBeCloseTo(-one[0]);
  expect(other[1]).toBeCloseTo(one[1]);
  expect(other[2]).toBeCloseTo(one[2]);
});

test("a firing range's directions", () => {
  directionOf(90, 0).forEach((v, i) => expect(v).toBeCloseTo([1, 0, 0][i]));
  directionOf(0, 90).forEach((v, i) => expect(v).toBeCloseTo([0, 1, 0][i]));
  // as a mount turned by the same angles looks
  directionOf(30, 20).forEach((v, i) => expect(v).toBeCloseTo(rotate(rotationOf([30, 20, 0]), [0, 0, 1])[i]));
  expect(cellsOf({ turns: true, tilts: true, tilt: [-10, 90] })).toEqual({ yaw: [-180, 180], tilt: [-10, 90] });
  expect(cellsOf({ turns: true, tilts: false, yaw: [-20, 20] })).toEqual({ yaw: [-20, 20], tilt: [-1, 1] });
});

test("a turret's directions laid flat: up in the middle, ahead at the top", () => {
  const l = layoutOf({ turns: true, tilts: true, tilt: [-10, 90] });
  const near = (at: [number, number] | null, want: [number, number]) => at!.forEach((v, i) => expect(v).toBeCloseTo(want[i]));
  expect(l.round).toBe(true);
  near(wayAt(l, 0.5, 0.5), [0, 90]);
  near(wayAt(l, 0.5, 0), [0, -10]);
  near(wayAt(l, 1, 0.5), [90, -10]);
  near(wayAt(l, 0, 0.5), [-90, -10]);
  expect(wayAt(l, 0, 0)).toBeNull();
  // limits past straight back
  const back = layoutOf({ turns: true, tilts: true, yaw: [90, 270], tilt: [0, 90] });
  expect(wayAt(back, 0.25, 0.5)![0] + 360).toBeCloseTo(270);
  expect(wayAt(back, 0.5, 0.25)).toBeNull();
});

test("a fixed gun's window: right is right, up is up, both to one scale", () => {
  const l = layoutOf({ turns: true, tilts: true, yaw: [-10, 10], tilt: [-5, 5] });
  expect(l.round).toBe(false);
  expect(wayAt(l, 1, 0.5)).toEqual([10, 0]);
  expect(wayAt(l, 0.5, 0.25)).toEqual([0, 5]);
  expect(wayAt(l, 0.5, 0)).toBeNull();
});

// a square across the game's x at `x`, y and z from -size to size
const wall = (x: number, size: number, owner = "", middle = 0): HullPart => ({
  array: new Float32Array([x, -size, middle - size, x, size, middle - size, x, size, middle + size, x, -size, middle + size]), stride: 3, offset: 0,
  index: [0, 1, 2, 0, 2, 3], ranges: [{ first: 0, count: 6 }], matrix: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1], owner,
});
test("what a gun sees of its ship", () => {
  const range: FiringRange = { turns: true, tilts: true, tilt: [0, 90] };
  const see = (parts: HullPart[], turn: [number, number, number, number], r = range) => {
    const aim = { at: [0, 0, 0] as [number, number, number], turn, slot: "A", range: r };
    return new Sight(aim, fireField(new Hull(parts), aim));
  };
  const sight = see([wall(7, 100)], [0, 0, 0, 1]);
  expect(sight.distance(90, 0)).toBeCloseTo(7, 1);
  expect(sight.distance(-90, 0)).toBeNull();
  expect(sight.free).toBeGreaterThan(0.5);
  expect(sight.free).toBeLessThan(0.6);  // nearly half of what is around it
  // the gun turned to the right looks straight at it, and has the ship's nose to its left
  const turned = see([wall(7, 100)], rotationOf([90, 0, 0]));
  expect(turned.distance(0, 0)).toBeCloseTo(7, 1);
  expect(turned.nose).toBeCloseTo(-90);
  expect(see([wall(7, 100, "a")], [0, 0, 0, 1]).free).toBe(1);  // its own parts are in nobody's way
  expect(see([], [0, 0, 0, 1]).free).toBe(1);
});

test("a gun looks from its muzzles, which turn with it", () => {
  const range: FiringRange = { turns: true, tilts: true, tilt: [-10, 90], at: [0, 2, 0], tiltAt: [0, 2, 1], muzzles: [[-1, 2, 5], [1, 2, 5]] };
  const near = (a: number[], b: number[]) => a.forEach((v, i) => expect(v).toBeCloseTo(b[i]));
  near(turnedMuzzle(range, [1, 2, 5], 0, 0), [1, 2, 5]);
  near(turnedMuzzle(range, [1, 2, 5], 90, 0), [5, 2, -1]);
  near(turnedMuzzle(range, [1, 2, 5], 0, 90), [1, 6, 1]);
  near(directionOf(90, 0), [1, 0, 0]);
  const see = (part: HullPart) => {
    const aim = { at: [0, 0, 0] as [number, number, number], turn: [0, 0, 0, 1] as [number, number, number, number], slot: "a", range };
    return new Sight(aim, fireField(new Hull([part]), aim));
  };
  // a railing the barrels reach over: from the pivot it would be in the way
  expect(see(wall(3, 50)).distance(90, 0)).toBeNull();
  expect(see(wall(8, 50)).distance(90, 0)).toBeCloseTo(3, 1);
  // a post before one of the two muzzles stops the gun: it goes on to the next only once it has fired. (turned right, x = 1 is at z = -1)
  const post = see(wall(8, 0.4, "", -1));
  expect(see(wall(8, 0.4, "", 0)).distance(90, 0)).toBeNull();
  expect(post.distance(90, 0)).toBeNull();  // (too low: the muzzles are 2 up)
  const high = wall(8, 3, "", -3.5);
  expect(see(high).distance(90, 0)).toBeCloseTo(3, 1);
  near(see(high).from(90, 0).map(Math.round), [5, 2, -1]);
});

test("the tree of a hull finds what looking at every triangle finds", () => {
  let seed = 7;
  const random = () => ((seed = (seed * 16807) % 2147483647) / 2147483647) * 2 - 1;
  const array = new Float32Array(900 * 3).map(() => 0);
  for (let t = 0; t < 300; ++t) {
    const m = [random() * 20, random() * 20, random() * 20];
    for (let c = 0; c < 9; ++c) array[t * 9 + c] = m[c % 3] + random() * 3;
  }
  const part = (first: number, count: number): HullPart => ({ array, stride: 3, offset: 0, index: Array.from({ length: 900 }, (_, i) => i), ranges: [{ first, count }], matrix: [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1], owner: "" });
  const all = new Hull([part(0, 900)]), single = Array.from({ length: 300 }, (_, i) => new Hull([part(i * 3, 3)]));
  let hits = 0;
  for (let i = 0; i < 200; ++i) {
    const o = [random() * 5, random() * 5, random() * 5], v = [random(), random(), random()], l = Math.hypot(...v), d = i % 20 ? v.map((x) => x / l) : [0, 0, 1];
    const far = Math.min(...single.map((h) => h.cast(o, d, "x")));
    expect(all.cast(o, d, "x")).toBeCloseTo(far, 3);
    if (far < kFree) ++hits;
  }
  expect(hits).toBeGreaterThan(50);
});
