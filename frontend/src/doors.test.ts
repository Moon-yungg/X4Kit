import { Box3, BufferAttribute, Matrix4, Vector3 } from "three";
import { describe, expect, it } from "vitest";
import { Doors, doorMatrix, type PartDoor } from "./doors";
import { Solid, type Piece } from "./walk";

const box = (x0: number, y0: number, z0: number, x1: number, y1: number, z1: number, door?: Piece["door"]): Piece => {
  const p: number[] = [], index: number[] = [];
  for (let i = 0; i < 8; i++) p.push(i & 1 ? x1 : x0, i & 2 ? y1 : y0, i & 4 ? z1 : z0);
  for (const [a, b, c, d] of [[0, 1, 3, 2], [4, 5, 7, 6], [0, 1, 5, 4], [2, 3, 7, 6], [0, 2, 6, 4], [1, 3, 7, 5]]) index.push(a, b, c, a, c, d);
  return { position: new BufferAttribute(new Float32Array(p), 3), index, ranges: [{ first: 0, count: index.length }], matrix: new Matrix4(), door };
};
const door = (id: string, nearby: boolean): PartDoor => ({ id, nearby, range: 2, seconds: 1, way: [{ at: [0, 0, 0], turn: [0, 0, 0, 1] }, { at: [0, 0, 2], turn: [0, 0, 0, 1] }] });
const leaf = new Box3(new Vector3(3, 0, -1), new Vector3(3.1, 2.2, 1));

describe("doors", () => {
  it("goes along its way, with the game's z the other way round", () => {
    expect(new Vector3().applyMatrix4(doorMatrix(door("a", true).way, 0.5)).z).toBeCloseTo(-1);
    expect(doorMatrix([], 1).equals(new Matrix4())).toBe(true);
  });
  it("lets through whoever comes near, and shuts behind them", () => {
    const shown: number[] = [];
    const doors = new Doors([{ door: door("a", true), box: leaf }], (_, open) => shown.push(open));
    const solid = new Solid([box(-9, -0.2, -5, 9, 0, 5), box(3, 0, -5, 3.1, 3, -1), box(3, 0, 1, 3.1, 3, 5), box(3, 0, -1, 3.1, 2.2, 1, { index: 0, open: false })], new Vector3(0, 1.7, 0), (i) => doors.passable(i));
    let at = new Vector3(0, 0, 0);
    expect(doors.step(0.1, at, 1.7, () => false)).toBe(false);  // too far
    const walk = (n: number) => {
      for (let i = 0; i < n; i++) at = solid.step(at, 0.1, 0);
    };
    walk(40);
    expect(at.x).toBeLessThan(2.8);  // shut: nobody asked the door
    for (let i = 0; i < 12; i++) doors.step(0.1, at, 1.7, () => !solid.fits(at));
    walk(40);
    expect(at.x).toBeGreaterThan(5.5);
    for (let i = 0; i < 12; i++) doors.step(0.1, at, 1.7, () => !solid.fits(at));
    expect(doors.states[0].open).toBe(0);
    expect(shown.at(-1)).toBe(0);
  });
  it("opens others only by hand, and not onto somebody", () => {
    const doors = new Doors([{ door: door("b", false), box: leaf }], () => {});
    const solid = new Solid([box(3, 0, -1, 3.1, 2.2, 1, { index: 0, open: false })], new Vector3(0, 1.7, 0), (i) => doors.passable(i));
    const eyes = new Vector3(1.5, 1.6, 0), inside = new Vector3(3.05, 0, 0);
    for (let i = 0; i < 12; i++) doors.step(0.1, inside, 1.7, () => false);
    expect(doors.states[0].open).toBe(0);
    expect(doors.use(eyes, new Vector3(-1, 0, 0))).toBe(false);
    expect(doors.use(new Vector3(-3, 1.6, 0), new Vector3(1, 0, 0))).toBe(false);
    expect(doors.use(eyes, new Vector3(1, 0, 0))).toBe(true);
    for (let i = 0; i < 12; i++) doors.step(0.1, inside, 1.7, () => !solid.fits(inside));
    expect(doors.states[0].open).toBe(1);
    doors.use(eyes, new Vector3(1, 0, 0));
    for (let i = 0; i < 30; i++) doors.step(0.1, inside, 1.7, () => !solid.fits(inside));
    expect(doors.states[0].open).toBe(1);
  });
  it("lets an open one be walked on", () => {
    let open = false;
    const solid = new Solid([box(-1, -0.2, -1, 1, 0, 1), box(1, -0.2, -1, 4, 0, 1, { index: 0, open: true })], new Vector3(0, 1.7, 0), () => open);
    const go = () => {
      let at = new Vector3(0, 0, 0);
      for (let i = 0; i < 25; i++) at = solid.step(at, 0.1, 0);
      return at.x;
    };
    expect(go()).toBeLessThan(1.1);
    open = true;
    expect(go()).toBeGreaterThan(2);
  });
});
