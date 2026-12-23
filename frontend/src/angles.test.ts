import { expect, test } from "vitest";
import { anglesOf, anglesText, mirrored, readAngles, rotate, rotationOf, type Angles, type Quat } from "./angles";
import { layoutOf, wayAt } from "./fireLayout";
import { cellsOf, cubePlace, directionOf, Sight, type FiringRange } from "./firingRange";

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

test("what a gun sees of its ship", () => {
  expect(cubePlace([1, 0, 0])).toEqual([0, 0.5, 0.5]);
  expect(cubePlace([0, 0, -2])[0]).toBe(5);
  // a ship that fills everything to the game's right of the gun (+x, a cube's first face)
  const faces = [0, 1, 2, 3, 4, 5].map((f) => new Float32Array(4 * 4 * 4).fill(f === 0 ? 7 : 60000));
  const range: FiringRange = { turns: true, tilts: true, tilt: [0, 90] };
  const sight = new Sight({ at: [0, 0, 0], turn: [0, 0, 0, 1], slot: "a", range }, 4, faces);
  expect(sight.distance(90, 0)).toBe(7);
  expect(sight.distance(-90, 0)).toBeNull();
  expect(sight.free).toBeCloseTo(5 / 6, 1);  // one of the cube's six sides
  // the gun turned to the right looks straight at it, and has the ship's nose to its left
  const turned = new Sight({ at: [0, 0, 0], turn: rotationOf([90, 0, 0]), slot: "a", range }, 4, faces);
  expect(turned.distance(0, 0)).toBe(7);
  expect(turned.nose).toBeCloseTo(-90);
});
