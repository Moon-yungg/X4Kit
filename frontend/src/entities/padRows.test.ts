import { expect, test } from "vitest";
import { highestIn, type Space } from "../clearance";
import { cellsOf, flightsIn, flightsOf, hasOwnWays, hasSize, isOwnPad, lookOf, movedInModel, movedPoint, padsAt, padsFor, pointAdded, pointAt, pointName, pointRemoved, spacesOf, spotsIn, spotsOn, waysOf, withPath, withWays, type Pad } from "./padRows";

const bay = (size: string, z = 0): Pad["bays"][number] => ({ size, at: [0, 0, z], from: [5, 25, 0], leave: [0, 20, 0], points: true, group: "", turn: [0, 0, 0, 1], across: false });
const plain = { seen: true, paths: [], groups: [""], own: false, title: "", bare: false, shipMacro: "", joint: { at: [0, 0, 0], turn: [0, 0, 0, 1] } } satisfies Partial<Pad>;
const pads: Pad[] = [
  { ...plain, macro: "Two_macro", ship: "A", ships: 20, bays: [bay("dock_s"), bay("dock_s", -45)] },
  { ...plain, macro: "mixed_macro", ship: "B", ships: 9, bays: [bay("dock_m"), bay("dock_s", 115)] },
  { ...plain, macro: "one_macro", ship: "C", ships: 5, bays: [bay("dock_s")] },
];

test("pads of one size come first", () => {
  expect(padsFor("s", pads).map((p) => p.macro)).toEqual(["one_macro", "Two_macro", "mixed_macro"]);
  expect(padsFor("m", pads).map((p) => p.macro)).toEqual(["mixed_macro"]);
});

test("a new pad lies level, with its twin across the ship", () => {
  const rows = padsAt("ship_a", "one_macro", [], [12, 30, 5], true);
  expect(rows.map((r) => [r.name.text, r.x.text, r.y.text, r.turn.text])).toEqual([["con_x4kitpad_ship_a_01", "12", "31", "0 0 0"], ["con_x4kitpad_ship_a_02", "-12", "31", "0 0 0"]]);
  expect(rows.every(isOwnPad)).toBe(true);
  expect(padsAt("ship_a", "one_macro", rows, [0.1, 30, 5], true).map((r) => r.name.text + r.x.text)).toEqual(["con_x4kitpad_ship_a_030"]);
  const near = padsAt("ship_a", "one_macro", [], [12, 30, 5], true, pads);  // 40 m wide: two would lie on each other
  expect(near.map((r) => r.x.text)).toEqual(["0"]);
  expect(padsAt("ship_a", "one_macro", [], [21, 30, 5], true, pads).length).toBe(2);
  expect(padsAt("ship_a", "one_macro", [], [0, 2, 5], true, pads, true)[0].y.text).toBe("33");  // on a fighter, not around it
  expect(lookOf(rows, rows[0], "two_macro", true).map((r) => r.macro.text)).toEqual(["two_macro", "two_macro"]);
  expect(lookOf(rows, rows[0], "two_macro", false).map((r) => r.macro.text)).toEqual(["two_macro", "one_macro"]);
  expect([hasSize(rows, "s", pads), hasSize(rows, "m", pads)]).toEqual([true, false]);
  expect(spacesOf(pads[0]).map((s) => s.at)).toEqual([[0, 0], [0, -45]]);
});

test("points of a pad: moved, mirrored, for all ships with it", () => {
  const rows = padsAt("ship_a", "one_macro", [], [30, 9, 0], true, pads), [a] = rows, pad = pads[2];
  expect(spotsOn(a, pad, 0).map((s) => [s.key, s.at])).toEqual([["line0", [35, 35, 0]], ["leave0", [30, 30, 0]]]);
  const moved = withWays(rows, a, pad, movedPoint(a, pad, "line0", [40, 50, 3], true), false, true);
  expect(moved.map((r) => [r.line.text, r.leave.text, r.whole.text])).toEqual([["10 40 3", "", ""], ["-10 40 3", "", ""]]);
  expect(withWays(rows, a, pad, movedPoint(a, pad, "line0", [40, 50, 3], true), false, false)[1].line).toBeUndefined();
  const all = withWays(moved, moved[0], pad, waysOf(moved[0], pad), true, true);
  expect(all.map((r) => [r.line.text, r.whole.text])).toEqual([["10 40 3", "1"], ["10 40 3", "1"]]);  // one pad: the same on both sides
  expect(withWays(all, all[0], pad, null, false, true).some(hasOwnWays)).toBe(false);
  expect(lookOf(moved, moved[0], "two_macro", false)[0].line.text).toBe("");
  expect(padsAt("ship_a", "one_macro", [], [0, 2, 5], false, [{ ...pad, seen: false }], true)[0].y.text).toBe("3");
  expect(flightsOf(a, pad, true).map((f) => f.kind)).toEqual(["arrival", "departure"]);
  expect(flightsOf(a, { ...pad, seen: false }, false).map((f) => f.kind)).toEqual(["pad"]);
  // in the pad's own model: each landing place where it is, crosswise or not
  const hall = { ...pads[0], joint: { ...plain.joint, at: [0, 1, 0] as [number, number, number] }, bays: [bay("dock_s"), { ...bay("dock_s", -45), at: [0, -10, -45] as [number, number, number], across: true }] };
  const lines = flightsIn(hall);
  expect(lines.map((f) => f.kind)).toEqual(["pad", "pad", "arrival", "departure", "arrival", "departure"]);
  expect(lines[1].points[0]).toEqual([-22.5, -9, -65]);
  expect(lines[4].points).toEqual([[5, 16, -45], [0, -9, -45]]);
});

test("a flight path keeps its order", () => {
  const rows = padsAt("ship_a", "one_macro", [], [0, 9, 0], false, pads), pad = pads[2];
  const [path] = withPath(waysOf(rows[0], pad), pad, 0).paths;
  expect(path).toEqual([[5, 25, -100], [5, 25, 100]]);
  const three = pointAdded(path, 0);
  expect(three).toEqual([path[0], [5, 25, 0], path[1]]);  // between its neighbours
  expect(pointAdded(three, 2)[3]).toEqual([5, 25, 200]);
  expect(pointRemoved(three, 1)).toEqual(path);
  expect(pointRemoved(path, 0)).toEqual([]);  // one point is no path
  const made = withWays(rows, rows[0], pad, { ...waysOf(rows[0], pad), paths: [three] }, false, false);
  expect(made[0].path.text).toBe("5 25 -100, 5 25 0, 5 25 100");
  expect(waysOf(made[0], pad).paths).toEqual([three]);
  expect(pointAt(pointName("con_a", "path0.1"))).toEqual(["con_a", "path0.1"]);
});

test("a pad with several places: each its own points, or all together", () => {
  const back = [0, 1, 0, 0] as [number, number, number, number];  // turned about: to its right is the other way
  const p: Pad = { ...pads[0], groups: ["left", "right"], paths: [[[-20, 40, -100], [-20, 40, 100]]], joint: { at: [0, 1, 0], turn: [0, 0, 0, 1] },
    bays: [{ ...bay("dock_s"), at: [-20, 0, 0], group: "left" }, { ...bay("dock_s"), at: [20, 0, 0], group: "right", turn: back }] };
  const w = waysOf({}, p);
  expect(cellsOf(w, p)).toMatchObject({ line: { text: "" }, leave: { text: "" }, path: { text: "" } });
  expect(spotsIn(p, w, -1).map((s) => [s.key, s.at])).toEqual([["bay0", [-20, 1, 0]], ["bay1", [20, 1, 0]]]);
  expect(spotsIn(p, w, 0).map((s) => s.key)).toEqual(["bay1", "line0", "leave0", "path0.0", "path0.1"]);
  const one = cellsOf(movedInModel(w, p, "line1", [28, 36, 0], false), p);
  expect(one.line.text).toBe("; 8 35 0");
  expect(waysOf(one, p).bays[1].line).toEqual([8, 35, 0]);
  expect(cellsOf(movedInModel(w, p, "line1", [28, 36, 0], true), p).line.text).toBe("2 35 0; 8 35 0");
  expect(cellsOf(movedInModel(w, p, "path0.1", [0, 51, 90], true), p).path.text).toBe("-20 40 -100, 0 50 90");
  expect(cellsOf(withPath(w, p, 1), p).path.text).toBe("; 25 25 -100, 25 25 100");
  expect(flightsIn(p, w, 1).map((f) => f.kind).slice(0, 2)).toEqual(["pad", "chosen"]);
  // across the ship it is the other place that gets them
  const rows = padsAt("ship_a", p.macro, [], [90, 9, 0], true, [p]);
  expect(withWays(rows, rows[0], p, waysOf(one, p), false, true).map((r) => r.line.text)).toEqual(["; 8 35 0", "-8 35 0"]);
});

test("what stands in the space over a pad", () => {
  const highest = (list: number[][], s: Space) => highestIn(list.flat(), null, 0, list.length, s);
  const space = { at: [0, 0], half: [20, 20], height: 20 } as const;
  expect(highest([[-100, 3, -100], [100, 3, -100], [0, 3, 200]], space)).toBeCloseTo(3);  // a plate with no corner in it
  expect(highest([[30, 0, 0], [30, 9, 0], [40, 9, 0]], space)).toBe(0);  // beside
  expect(highest([[-5, -9, 0], [5, -9, 0], [0, -1, 0]], space)).toBe(0);  // below
  expect(highest([[0, 0, 0], [40, 40, 0], [40, 0, 0]], space)).toBeCloseTo(20);  // rises out of it
  expect(highestIn([-9, 3, 0, 5, 7, 0, 9, 0, 0, 0, 0, 5], [0, 2, 3, 1, 2, 3], 3, 3, space)).toBeCloseTo(7);  // the second of two
  expect(highest([[0, 30, 0], [4, 30, 0], [0, 30, 4]], space)).toBe(0);  // far above
});
