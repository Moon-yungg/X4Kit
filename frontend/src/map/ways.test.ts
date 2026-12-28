import { describe, expect, it } from "vitest";
import { movePoint } from "./course";
import { addWay, bendWay, clusterView, freePairs, parseWays, straightWay, takeOutWay, waysOf, writeWays, type ClusterPlan } from "./ways";

const sector = (macro: string, x: number, z: number) => ({ macro, name: macro, x, y: 0, z });
const [a, b, c] = [sector("A", 0, 0), sector("B", 40_000_000, 0), sector("C", 0, 20_000_000)];
const plan: ClusterPlan = { cluster: "x", sectors: [a, b, c], ways: [{ id: "w", from: "A", to: "B", way: straightWay(a, b), straight: true, own: false }] };
const none = parseWays("");

describe("a cluster from above", () => {
  it("shows its superhighways, also those not saved yet", () => {
    expect(clusterView(plan)).toEqual({ x: 20_000_000, z: 10_000_000, across: 60_000_000 });
    expect(freePairs(plan, waysOf(plan, none)).map(([p, q]) => p.macro + q.macro)).toEqual(["AC", "BC"]);
    const next = addWay(none, "A", "C"), ways = waysOf(plan, next);
    expect(ways.map((w) => [w.key, w.way.length, w.straight])).toEqual([["w", 5, true], ["new:1", 5, true]]);
    expect(freePairs(plan, ways)).toHaveLength(1);
    expect(writeWays(takeOutWay(next, "new:1"))).toBe("");
    expect(waysOf(plan, takeOutWay(none, "w"))).toEqual([]);
  });
  it("tells the host only what changed", () => {
    const way = waysOf(plan, none)[0].way, bent = movePoint(way, 2, { x: 20_000_000, y: 0, z: 9_000_000 });
    const c = bendWay(plan, none, "w", bent);
    expect(Object.keys(parseWays(writeWays(c)).ways)).toEqual(["w"]);
    expect(waysOf(plan, c)[0].straight).toBe(false);
    expect(writeWays(bendWay(plan, c, "w", []))).toBe("");
    expect(writeWays(bendWay(plan, c, "w", way))).toBe("");
    // one that is bent as saved goes back by an empty course
    const saved: ClusterPlan = { ...plan, ways: [{ ...plan.ways[0], way: bent, straight: false }] };
    const back = waysOf(saved, bendWay(saved, none, "w", []))[0];
    expect([back.straight, back.way[2].z]).toEqual([true, 0]);
  });
});
