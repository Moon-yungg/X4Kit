import { describe, expect, it } from "vitest";
import { addItem, grid, itemsOf, mainFirst, moveItem, parseChanges, takeOut, view, within, writeChanges, type Plan } from "./plan";

const plan: Plan = { fields: [], spots: [], ready: [], bounds: { x: 0, z: 0, wide: 0, deep: 0 }, reach: 500_000, automatic: false, canPlace: true, designs: [], planets: [], cluster: "", clusterName: "", loose: 0 };
const field = { id: "a", region: "r", wares: [], x: 0, y: 0, z: 0, radius: 25_000, way: [] as [number, number][], own: true };

describe("a sector from above", () => {
  it("shows what the mod placed, and is not stretched by what lies far out", () => {
    expect(view(plan).across).toBeCloseTo(330_000);
    expect(view({ ...plan, fields: [{ ...field, x: 300_000 }] }).across).toBeCloseTo(715_000);
    expect(view({ ...plan, fields: [{ ...field, x: 1_500_000, own: false }] }).across).toBeCloseTo(330_000);
  });
  it("tells the host only what changed", () => {
    const gate = { kind: "gate" as const, id: "z/g", name: "", owner: "", x: 5, y: 0, z: 6, own: false, linked: true };
    const p: Plan = { ...plan, ready: [{ region: "r", wares: ["ice"], radius: 9 }], fields: [field, { ...field, id: "game", own: false }], spots: [gate, { ...gate, kind: "highway", id: "h" }] };
    const none = parseChanges("");
    expect(writeChanges(none)).toBe("");
    expect(itemsOf(p, none).map((i) => i.key)).toEqual(["field:a", "gate:z/g"]);
    let c = moveItem(p, none, "gate:z/g", { x: 1, y: 2, z: 3 });
    c = addItem(addItem(c, { kind: "field", what: "r", x: 0, y: 0, z: 0 }), { kind: "station", what: "s", x: 7, y: 0, z: 0 });
    c = moveItem(p, takeOut(takeOut(c, "field:a"), "new:1"), "new:2", { x: 8, y: 0, z: 0 });
    expect(parseChanges(writeChanges(c))).toEqual({ moved: { "gate:z/g": { x: 1, y: 2, z: 3 } }, added: [{ key: "new:2", kind: "station", what: "s", x: 8, y: 0, z: 0 }], gone: ["field:a"] });
    // back where it was: nothing is left of it
    expect(writeChanges(moveItem(p, moveItem(p, none, "gate:z/g", { x: 1, y: 2, z: 3 }), "gate:z/g", gate))).toBe("");
  });
  it("keeps a field in the sector", () => {
    expect(within(3000, -4000, 500_000)).toEqual({ x: 3000, z: -4000 });
    const p = within(-3e9, 4e9, 500_000);
    expect(Math.hypot(p.x, p.z)).toBeLessThanOrEqual(500_000);
    expect(p.x / p.z).toBeCloseTo(-0.75, 3);
  });
  it("names what a field is there for first", () => {
    expect(mainFirst(["hydrogen", "rawscrap"])[0]).toBe("rawscrap");
    expect(mainFirst(["nividium", "ore", "silicon"])).toEqual(["ore", "silicon", "nividium"]);
  });
  it("draws rings at round distances", () => {
    expect([330_000, 40_000, 4_000_000].map(grid)).toEqual([50_000, 5000, 500_000]);
  });
});
