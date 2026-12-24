import { BoxGeometry, BufferAttribute, Matrix4, Vector3 } from "three";
import { describe, expect, it } from "vitest";
import { Solid, type Piece } from "./walk";

// boxes from corner to corner
const boxes = (...all: number[][]): Piece => {
  const p: number[] = [], index: number[] = [];
  for (const [x0, y0, z0, x1, y1, z1] of all) {
    const o = p.length / 3;
    for (let i = 0; i < 8; i++) p.push(i & 1 ? x1 : x0, i & 2 ? y1 : y0, i & 4 ? z1 : z0);
    for (const [a, b, c, d] of [[0, 1, 3, 2], [4, 5, 7, 6], [0, 1, 5, 4], [2, 3, 7, 6], [0, 2, 6, 4], [1, 3, 7, 5]]) index.push(o + a, o + b, o + c, o + a, o + c, o + d);
  }
  return { position: new BufferAttribute(new Float32Array(p), 3), index, ranges: [{ first: 0, count: index.length }], matrix: new Matrix4() };
};
const eyes = new Vector3(0, 1.7, 0);
const walk = (s: Solid, from: Vector3, x: number, z: number, steps: number) => {
  let at = from;
  for (let i = 0; i < steps; i++) at = s.step(at, x, z);
  return at;
};

describe("walking", () => {
  const room = new Solid([boxes([-5, -0.2, -5, 5, 0, 5], [3, 0, -5, 3.1, 3, 5], [-5, 0, -3.3, -2, 0.3, 5], [-2, 0, 2, 3, 1, 2.2])], eyes);
  it("stands on the floor", () => {
    expect(room.stand(eyes, false)!.y).toBeCloseTo(0);  // (nothing closes it in)
    expect(new Solid([], eyes).stand(eyes)).toBeNull();
  });
  it("stops at a wall and goes along it", () => {
    const at = walk(room, new Vector3(0, 0, 0), 0.1, 0, 60);
    expect(at.x).toBeCloseTo(2.75, 1);
    const along = walk(room, at, 0.07, -0.07, 30);
    expect(along.x).toBeLessThan(2.8);
    expect(along.z).toBeLessThan(-1.5);
  });
  it("gets onto a step, not onto a table", () => {
    expect(walk(room, new Vector3(0, 0, 0), -0.1, 0, 30).y).toBeCloseTo(0.3);
    expect(walk(room, new Vector3(0, 0, 0), 0, 0.1, 40).z).toBeLessThan(1.8);
  });
  it("jumps onto what is too high for a step, and goes crouched under what is too low", () => {
    const hall = new Solid([boxes([-5, -0.2, -5, 5, 0, 5], [1, 0, -5, 5, 0.6, 5], [-5, 1.2, -5, -2, 1.4, 5])], eyes);
    expect(hall.step(new Vector3(0.9, 0, 0), 0.1, 0).y).toBeCloseTo(0);
    let at = new Vector3(0.7, 0, 0);
    for (let i = 0; i < 8; i++) at = hall.step(at, 0.1, 0, 1.7, 0.4);
    expect(at.y).toBeCloseTo(0.6);
    expect(walk(hall, new Vector3(0, 0, 0), -0.1, 0, 40).x).toBeGreaterThan(-2);
    let low = new Vector3(0, 0, 0);
    for (let i = 0; i < 40; i++) low = hall.step(low, -0.1, 0, 0.9);
    expect(low.x).toBeLessThan(-3);
  });
  it("does not leave the floor", () => {
    expect(walk(room, new Vector3(0, 0, 0), 0, -0.1, 90).z).toBeGreaterThan(-5.01);
  });
  it("finds no place in a cockpit too tight to stand in", () => {
    expect(new Solid([boxes([-0.6, 0, -1, 0.6, 1.3, 1])], new Vector3(0, 1.1, 0)).stand(new Vector3(0, 1.1, 0))).toBeNull();
  });
});

const box = (w: number, h: number, d: number, x: number, y: number, z: number, more: Partial<Piece> = {}): Piece => {
  const g = new BoxGeometry(w, h, d);
  return { position: g.attributes.position as Piece["position"], index: g.index!.array, ranges: [{ first: 0, count: g.index!.count }], matrix: new Matrix4().makeTranslation(x, y, z), ...more };
};
// a hull 8 x 20 m, its top at 0, and a cockpit on it: walls and a roof round the eyes
const hull = box(8, 1, 20, 0, -0.5, 0);
const cockpit = (wide: number, long: number) => {
  const side = wide / 2 + 0.05, end = long / 2 + 0.05;
  return [box(0.1, 2, long + 0.2, side, 1, 0), box(0.1, 2, long + 0.2, -side, 1, 0), box(wide + 0.2, 2, 0.1, 0, 1, end), box(wide + 0.2, 2, 0.1, 0, 1, -end), box(wide + 0.2, 0.1, long + 0.2, 0, 2.05, 0)];
};

describe("where one stands up from the pilot's seat", () => {
  const eyes = new Vector3(0, 1.5, 0);
  it("is inside a cockpit with room", () => {
    const at = new Solid([hull, ...cockpit(3, 4)], eyes).stand(eyes)!;
    expect(Math.abs(at.x)).toBeLessThan(1.3);
    expect(Math.abs(at.z)).toBeLessThan(1.8);
  });
  it("is never the hull outside a cockpit without room", () => {
    expect(new Solid([hull, ...cockpit(0.7, 1)], eyes).stand(eyes)).toBeNull();
  });
  it("is not an open hull either", () => {
    expect(new Solid([hull], eyes).stand(eyes)).toBeNull();
  });
  it("is behind the seat, or behind a shut door", () => {
    const seat = box(0.8, 1.9, 0.2, 0, 0.95, 0.4, { seat: true });
    expect(new Solid([hull, seat, ...cockpit(3, 4)], eyes).stand(eyes)).not.toBeNull();
    // a narrow cockpit whose back is a door to a cabin
    const [left, right, , front, roof] = cockpit(0.7, 1), cabin = cockpit(3, 3).filter((_, i) => i !== 3).map((p) => ({ ...p, matrix: new Matrix4().makeTranslation(0, 0, 2.1).multiply(p.matrix) }));
    const rest = [hull, left, right, front, roof, ...cabin];
    const wall = box(3, 2, 0.1, 0, 1, 0.55);
    expect(new Solid([...rest, wall], eyes).stand(eyes)).toBeNull();
    expect(new Solid([...rest, { ...wall, door: { index: 0, open: false } }], eyes).stand(eyes)!.z).toBeGreaterThan(0.6);
  });
});
