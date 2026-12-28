import { describe, expect, it } from "vitest";
import { addItem, bringBack, copyField, depositsOf, fillField, freePlace, goneFields, grid, isAccelerator, itemsOf, leadsTo, leadTo, chooseModel, limitOf, mainFirst, moveItem, parseChanges, rowsFor, takeOut, toMiddle, turnGate, view, within, writeChanges, type Plan } from "./plan";
import { shortBelt, type WayPoint } from "./course";
import { chooseLook, type HighwayLook } from "./looks";

const plan: Plan = { fields: [], gone: [], spots: [], ready: [], bounds: { x: 0, z: 0, wide: 0, deep: 0 }, reach: 500_000, automatic: false, canPlace: true, everywhere: [], beside: [], inSystem: [], models: [], designs: [], planets: [], cluster: "", clusterName: "", loose: 0 };
const field = { id: "a", region: "r", wares: [], x: 0, y: 0, z: 0, radius: 25_000, way: [] as WayPoint[], own: true, round: true };

describe("a sector from above", () => {
  it("shows what the mod placed, and is not stretched by what lies far out", () => {
    expect(view(plan).across).toBeCloseTo(330_000);
    expect(view({ ...plan, fields: [{ ...field, x: 300_000 }] }).across).toBeCloseTo(715_000);
    expect(view({ ...plan, fields: [{ ...field, x: 1_500_000, own: false }] }).across).toBeCloseTo(330_000);
  });
  it("tells gates from accelerators, also before they are saved", () => {
    const spot = { kind: "gate" as const, name: "", owner: "", x: 0, y: 0, z: 0, own: false, linked: true };
    const p: Plan = { ...plan, beside: [{ macro: "Here", x: 0, z: 0 }, { macro: "Twin", x: 0, z: 9 }], inSystem: ["Near", "Next"], spots: [{ ...spot, id: "a", to: "Far" }, { ...spot, id: "b", to: "Near", accelerator: true }] };
    const place = { x: 0, y: 0, z: 0 };
    const items = itemsOf(p, addItem(addItem(parseChanges(""), { kind: "gate", what: "next", ...place }), { kind: "gate", what: "Other", ...place }));
    expect(items.filter((i) => isAccelerator(p, i)).map((i) => i.spot?.id ?? i.what)).toEqual(["b", "next"]);
    expect(["twin", "far", "Near", "Next", "other", "free"].map(leadsTo(items, "here"))).toEqual([false, true, true, true, true, false]);
    expect(leadsTo(itemsOf(p, takeOut(p, parseChanges(""), "gate:a")), "here")("Far")).toBe(false);  // (taken out: another can be built)
  });
  it("turns gates, and a change back is none", () => {
    const p: Plan = { ...plan, spots: [{ kind: "gate", id: "g", name: "", owner: "", x: 0, y: 0, z: 100, own: false, yaw: 180 }] };
    const none = parseChanges(""), yaw = (c: ReturnType<typeof parseChanges>) => itemsOf(p, c)[0].yaw;
    expect([toMiddle({ x: 0, z: 100 }), toMiddle({ x: -100, z: 0 }), toMiddle({ x: 0, z: 0 })]).toEqual([expect.closeTo(-180), 90, 0].map((v) => (typeof v === "number" ? v : expect.anything())));
    const c = turnGate(p, none, "gate:g", 270);
    expect(yaw(none)).toBe(180);
    expect(yaw(c)).toBe(-90);
    expect(writeChanges(turnGate(p, c, "gate:g", -180))).toBe("");
    // a new one looks to the middle until it is turned
    const made = addItem(none, { kind: "gate", what: "Far", x: -50, y: 0, z: 0 }), key = made.added[0].key;
    expect(itemsOf(p, made).at(-1)!.yaw).toBe(90);
    expect(itemsOf(p, turnGate(p, made, key, 10)).at(-1)!.yaw).toBe(10);
    expect(writeChanges(takeOut(p, turnGate(p, made, key, 10), key))).toBe("");
  });
  it("chooses what stands on highways", () => {
    const parts = (sign: string) => ({ sign, entry: "in", exit: "out" });
    const h = (id: string, now: string, zuper = false): HighwayLook => ({ id, super: zuper, sector: "s", name: "", number: 1, of: 1, now: parts(now), was: parts("Ring"), way: [] });
    const all = [h("a", "Ring"), h("b", "mast"), h("c", "", true)];
    const c = chooseLook({}, all, "sign", "mast");
    expect(c).toEqual({ a: { sign: "mast" } });  // (b has it already, a superhighway has no signs)
    expect(chooseLook(c, all, "sign", "ring")).toEqual({ b: { sign: "" } });
    expect(chooseLook(c, all, "sign", "")).toEqual({ b: { sign: "" } });
  });
  it("leads connections elsewhere and chooses how gates look", () => {
    const spot = { name: "", owner: "", x: 0, y: 0, z: 0, own: false };
    const model = (macro: string, accelerator: boolean) => ({ macro, label: macro, accelerator });
    const p: Plan = { ...plan, inSystem: ["Near"], models: [model("gate", false), model("acc", true)], spots: [
      { ...spot, kind: "gate", id: "g", linked: true, to: "Far", model: "gate" }, { ...spot, kind: "gate", id: "s", linked: true, to: "Near", model: "special", chosen: true },
      { ...spot, kind: "highway", id: "out", to: "Twin", away: true }, { ...spot, kind: "highway", id: "in", to: "twin" }] };
    const none = parseChanges(""), at = (c: ReturnType<typeof parseChanges>, key: string) => itemsOf(p, c).find((i) => i.key === key)!;
    let c = leadTo(p, none, "gate:g", "Near");
    expect([at(c, "gate:g").to, isAccelerator(p, at(c, "gate:g"))]).toEqual(["Near", true]);
    expect(isAccelerator(p, at(chooseModel(p, c, "gate:g", "gate"), "gate:g"))).toBe(false);
    expect(isAccelerator(p, at(chooseModel(p, none, "gate:g", "acc"), "gate:g"))).toBe(true);
    expect([at(none, "gate:s").model, isAccelerator(p, at(chooseModel(p, none, "gate:s", ""), "gate:s"))]).toEqual(["special", true]);
    expect(writeChanges(chooseModel(p, chooseModel(p, none, "gate:s", ""), "gate:s", "special"))).toBe("");
    expect(writeChanges(leadTo(p, c, "gate:g", "far"))).toBe("");
    // both directions of a superhighway go together
    c = leadTo(p, leadTo(p, none, "highway:out", "Third"), "highway:in", "Fourth");
    expect([at(c, "highway:out").to, at(c, "highway:in").to, Object.keys(c.to).length]).toEqual(["Fourth", "Fourth", 1]);
    expect(takeOut(p, c, "highway:in")).toEqual({ ...none, gone: ["highway:out", "highway:in"] });
  });
  it("tells the host only what changed", () => {
    const gate = { kind: "gate" as const, id: "z/g", name: "", owner: "", x: 5, y: 0, z: 6, own: false, linked: true };
    const p: Plan = { ...plan, ready: [{ region: "r", wares: ["ice"], radius: 9 }], fields: [field, { ...field, id: "game", own: false }], spots: [gate, { ...gate, kind: "highway", id: "h" }] };
    const none = parseChanges("");
    expect(writeChanges(none)).toBe("");
    expect(itemsOf(p, none).map((i) => i.key)).toEqual(["field:a", "field:game", "gate:z/g", "highway:h"]);
    let c = moveItem(p, none, "gate:z/g", { x: 1, y: 2, z: 3 });
    c = addItem(addItem(c, { kind: "field", what: "r", x: 0, y: 0, z: 0 }), { kind: "station", what: "s", x: 7, y: 0, z: 0 });
    c = moveItem(p, takeOut(p, takeOut(p, c, "field:a"), "new:1"), "new:2", { x: 8, y: 0, z: 0 });
    expect(parseChanges(writeChanges(c))).toEqual({ moved: { "gate:z/g": { x: 1, y: 2, z: 3 } }, added: [{ key: "new:2", kind: "station", what: "s", x: 8, y: 0, z: 0 }], gone: ["field:a"], made: {}, to: {}, model: {}, turned: {}, look: {} });
    // back where it was: nothing is left of it
    expect(writeChanges(moveItem(p, moveItem(p, none, "gate:z/g", { x: 1, y: 2, z: 3 }), "gate:z/g", gate))).toBe("");
  });
  it("moves, takes out and brings back a field of the game", () => {
    const game = { ...field, id: "game", own: false }, before = { ...game, id: "before" };
    const p: Plan = { ...plan, fields: [game], gone: [before] };
    const none = parseChanges("");
    expect(itemsOf(p, moveItem(p, none, "field:game", { x: 5, y: 0, z: 0 })).map((i) => [i.key, i.x])).toEqual([["field:game", 5]]);
    const out = takeOut(p, none, "field:game");
    expect(goneFields(p, out).map((i) => i.key)).toEqual(["field:before", "field:game"]);
    expect(writeChanges(bringBack(out, goneFields(p, out)[1]))).toBe("");
    const back = bringBack(none, goneFields(p, none)[0]);
    expect(itemsOf(p, back).map((i) => i.key)).toEqual(["field:game", "field:before"]);
    expect(goneFields(p, back)).toEqual([]);
  });
  it("changes what a field holds, and copies it with its contents", () => {
    const p: Plan = { ...plan, fields: [{ ...field, wares: ["ore", "silicon"] }], ready: [{ region: "ready", wares: ["ice"], radius: 9 }] };
    let c = fillField(p, parseChanges(""), "field:a", { wares: ["ore"] });
    expect(itemsOf(p, c)[0].field!.wares).toEqual(["ore"]);
    c = copyField(c, itemsOf(p, c)[0], { x: 9, z: 9 });
    c = fillField(p, c, "field:a", { wares: ["silicon", "ore"] });  // as it was
    expect(c.made).toEqual({ "new:1": { wares: ["ore"], radius: 25_000 } });
    expect(itemsOf(p, c).map((i) => i.field!.wares)).toEqual([["ore", "silicon"], ["ore"]]);
    expect(writeChanges(takeOut(p, c, "new:1"))).toBe("");
  });
  it("makes a round field a belt and back", () => {
    const p: Plan = { ...plan, fields: [{ ...field, wares: ["ore"] }] };
    const belt = fillField(p, parseChanges(""), "field:a", { way: shortBelt(), radius: 8000 });
    expect(itemsOf(p, belt)[0].field).toMatchObject({ radius: 8000, wares: ["ore"] });
    expect(copyField(belt, itemsOf(p, belt)[0], { x: 0, z: 0 }).made["new:1"].way!.length).toBe(3);
    expect(writeChanges(fillField(p, belt, "field:a", { way: [], radius: 25_000 }))).toBe("");
  });
  it("lets the amounts follow the fields", () => {
    const row = (ware: string, amount = "1") => ({ ware: { text: ware }, amount: { text: amount } });
    const kept = new Map(), rows = [row("ore", "7"), row("ice", "3")];
    const less = rowsFor(rows, ["ore", "ore", "ice"], ["ore", "helium"], [], kept, row);
    expect(less).toEqual([row("ore", "7"), row("helium")]);
    expect(rowsFor(less, ["ore", "helium"], ["ore", "ice"], [], kept, row)).toEqual([row("ore", "7"), row("ice", "3")]);
    expect(rowsFor(rowsFor(rows, ["ore", "ice"], ["ice"], [], kept, row), ["ice"], ["ice", "ore"], [], kept, row)).toEqual(rows);  // in its old order
    expect(rowsFor(rows, ["ice"], [], ["ice"], kept, row)).toEqual(rows);  // (it is in the whole sector anyway)
  });
  it("puts the deposits of a ware together", () => {
    const row = (ware: string, amount: string) => ({ ware: { text: ware }, amount: { text: amount } });
    expect(depositsOf([row("ore", "3"), row("ice", ""), row("Ore", "2")])).toEqual([{ ware: "ore", count: 5, rows: [0, 2] }, { ware: "ice", count: 1, rows: [1] }]);
  });
  it("finds room for one more field", () => {
    const seen = { x: 0, z: 0, across: 400_000 };
    expect(freePlace([], seen, 500_000)).toEqual({ x: 0, z: 0 });
    const p = freePlace([{ x: 0, z: 0 }], seen, 500_000);
    expect(Math.hypot(p.x, p.z)).toBeGreaterThanOrEqual(40_000);
  });
  it("knows the box deposits stay in", () => {
    const of = (v: Record<string, string>) => limitOf((k) => ({ text: v[k] ?? "" }));
    expect(of({})).toBeNull();
    expect(of({ bounds_x: "300000", centre_z: "-5" })).toEqual({ x: 0, z: -5, wide: 300_000, deep: Infinity });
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
