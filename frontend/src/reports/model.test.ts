import { describe, expect, it } from "vitest";
import { axisOf, difference, filterRows, placeOn, sortRows, type Row } from "./model";

const row = (id: string, n?: number, more: Partial<Row> = {}): Row => ({ id, cells: [{ text: id }, { number: n }], ...more });

describe("reports", () => {
  it("sorts by value and keeps what is empty last both ways", () => {
    const rows = [row("a", 5), row("b"), row("c", 40)];
    expect(sortRows(rows, { column: 1, down: true }).map((r) => r.id)).toEqual(["c", "a", "b"]);
    expect(sortRows(rows, { column: 1, down: false }).map((r) => r.id)).toEqual(["a", "c", "b"]);
  });
  it("finds rows by words, the mod's own and one group", () => {
    const rows = [row("Nova", 1, { group: ["Small"], mine: true }), row("Behemoth", 2, { group: ["Large"] })];
    expect(filterRows(rows, "behe", false, "").map((r) => r.id)).toEqual(["Behemoth"]);
    expect(filterRows(rows, "", true, "").map((r) => r.id)).toEqual(["Nova"]);
    expect(filterRows(rows, "", false, "Large").map((r) => r.id)).toEqual(["Behemoth"]);
  });
  it("says how far a value is from the usual one", () => {
    expect(difference({ number: 150, usual: 100 })).toBeCloseTo(50);
    expect(difference({ number: 150, usual: 0 })).toBeNull();
    expect(difference({ usual: 3 })).toBeNull();
  });
  it("makes axes that hold every value, by powers of ten over a wide range", () => {
    const plain = axisOf([120, 900]);
    expect(plain.log).toBe(false);
    expect(plain.low).toBe(0);
    expect(plain.high).toBeGreaterThanOrEqual(900);
    const wide = axisOf([20, 90000]);
    expect([wide.log, wide.low, wide.high]).toEqual([true, 10, 100000]);
    expect(placeOn(wide, 10)).toBeCloseTo(0);
    expect(placeOn(wide, 100000)).toBeCloseTo(1);
    for (const values of [[0, 0], [5], [], [-3, 8]]) {
      const a = axisOf(values);
      expect(a.high).toBeGreaterThan(a.low);
      for (const v of values) expect(placeOn(a, v)).toBeGreaterThanOrEqual(0), expect(placeOn(a, v)).toBeLessThanOrEqual(1);
    }
  });
});
