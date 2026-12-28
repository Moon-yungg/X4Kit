import { describe, expect, it } from "vitest";
import { border, placeSectors, sameCell, snap, toGame, toMap } from "./hex";

describe("the galaxy's grid", () => {
  it("snaps to the cells the game uses", () => {
    expect(toGame(snap(toMap(14_000_000, 27_000_000)))).toEqual({ x: 15_000_000, z: 25_980_000 });  // Cluster_02
    expect(toGame(snap(toMap(-104_000_000, 42_000_000)))).toEqual({ x: -105_000_000, z: 43_300_000 });  // Cluster_07
    expect(toGame(snap({ x: 1, y: -1 }))).toEqual({ x: 0, z: 0 });
  });
  it("tells neighbouring cells apart", () => {
    const at = snap({ x: 0, y: 0 });
    expect(sameCell(at, snap({ x: 15, y: 8.66 }))).toBe(false);
    expect(sameCell(at, snap({ x: 0, y: 17.32 }))).toBe(false);
    expect(sameCell(at, { x: 0.5, y: 0.5 })).toBe(true);
  });
  it("draws one border around the cells of a system", () => {
    const sides = (cells: { x: number; y: number }[]) => border(cells).split("M").length - 1;
    expect(sides([{ x: 0, y: 0 }])).toBe(6);
    expect(sides([{ x: 0, y: 0 }, { x: 15, y: 8.66 }])).toBe(10);
    expect(sides([{ x: 0, y: 0 }, { x: 15, y: 8.66 }, { x: 0, y: 17.32 }])).toBe(12);
    expect(sides([{ x: 0, y: 0 }, { x: 30, y: 0 }])).toBe(12);
  });
  it("spreads a cluster's sectors in their own cell", () => {
    const { points, radius } = placeSectors([{ x: 0, y: 0 }, { x: -21, y: -7 }, { x: 38, y: -53 }]);
    for (let i = 0; i < 3; i++)
      for (let k = i + 1; k < 3; k++) expect(Math.hypot(points[i].x - points[k].x, points[i].y - points[k].y)).toBeGreaterThan(radius * 1.7);
    expect(placeSectors([{ x: 5, y: 5 }]).points[0]).toEqual({ x: 0, y: 0 });
  });
});
