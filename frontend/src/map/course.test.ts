import { describe, expect, it } from "vitest";
import { beyond, deletePoint, extendWay, insertPoint, isSmooth, movePoint, nearestOn, pathOf, pullHandle, sameWay, shortBelt, smoothWay, type WayPoint } from "./course";

const point = (x: number, y: number, z: number): WayPoint => ({ x, y, z, tx: 0, ty: 0, tz: 1, before: 0, after: 0 });
const u = smoothWay([point(-60_000, 0, 40_000), point(0, 5000, -40_000), point(60_000, 0, 40_000)]);

describe("the course of a belt", () => {
  it("is smooth as the core makes it", () => {
    expect(u[1]).toMatchObject({ tx: 1, tz: 0, before: 20_000, after: 20_000 });
    expect(u[0].before).toBe(0);
    expect(u[0].after).toBeCloseTo(44_791.2, 0);
    expect(u[0].tz).toBeCloseTo(-0.893033, 5);
    expect(u[2].tz).toBeCloseTo(0.893033, 5);
    expect(u.every((_, i) => isSmooth(u, i))).toBe(true);
    const line = smoothWay([point(0, 0, 0), point(0, 0, 9000)]);
    expect([line[0].tz, line[0].after, line[1].before, line[1].tz]).toEqual([1, 3000, 3000, 1]);
  });
  it("stays smooth around a point that moves, but for what was bent by hand", () => {
    const moved = movePoint(u, 0, { x: -90_000, y: 0, z: 40_000 });
    expect(moved[1].before).toBeCloseTo(25_000, 5);
    const bent = pullHandle(u, 1, "after", 0, 9000);
    expect(bent[1]).toMatchObject({ tx: 0, tz: 1, after: 9000, before: 20_000 });
    expect(isSmooth(bent, 1)).toBe(false);
    expect(movePoint(bent, 0, { x: -90_000, y: 0, z: 40_000 })[1]).toEqual(bent[1]);
    expect(pullHandle(u, 1, "before", -9000, 0)[1]).toMatchObject({ tx: 1, before: 9000, after: 20_000 });
    expect(pullHandle(u, 1, "after", 0, 0)).toBe(u);
  });
  it("gets points where one clicks it, and loses them", () => {
    const hit = nearestOn(u, 0, -41_000);
    expect(hit.far).toBeCloseTo(1000, 0);
    const near = nearestOn(u, 45_000, 0), more = insertPoint(u, near.after, near.point);
    expect(near.after).toBe(1);
    expect(more.length).toBe(4);
    expect(more.every((_, i) => isSmooth(more, i))).toBe(true);
    expect(sameWay(deletePoint(more, 2), u)).toBe(true);
    expect(deletePoint(deletePoint(u, 0), 0).length).toBe(2);
  });
  it("goes on past its ends", () => {
    const line = smoothWay([point(0, 0, 0), point(0, 500, 9000)]);
    expect(beyond(line, 1, 3000).map(Math.round)).toEqual([0, 500, 12_000]);
    expect(beyond(line, 0, 3000).map(Math.round)).toEqual([0, 0, -3000]);
    const long = extendWay(u, 1, [90_000, 0, 90_000]);
    expect(long.length).toBe(4);
    expect(long.every((_, i) => isSmooth(long, i))).toBe(true);
    expect(sameWay(deletePoint(long, 3), u)).toBe(true);
    const bent = pullHandle(u, 0, "after", 9000, 0), more = extendWay(bent, 0, [-90_000, 0, 40_000]);
    expect(more[1]).toMatchObject({ tx: bent[0].tx, before: bent[0].after, after: bent[0].after });
    expect(more[0].x).toBe(-90_000);
  });
  it("is drawn with north up", () => {
    expect(pathOf(smoothWay([point(0, 0, 0), point(0, 0, 9000)]))).toBe("M0,0C0,-3000 0,-6000 0,-9000");
    expect(shortBelt().length).toBe(3);
  });
});
