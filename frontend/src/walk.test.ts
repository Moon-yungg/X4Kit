import { BufferAttribute, Matrix4, Vector3 } from "three";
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
    expect(room.stand(eyes)!.y).toBeCloseTo(0);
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
