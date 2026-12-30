import { describe, expect, it } from "vitest";
import { factorFor, figureAt, lineOf, placeOn } from "./scale";

describe("a line of figures", () => {
  it("goes there and back, near and wide", () => {
    for (const line of [lineOf({ more: true }, [10, 20, 40], [30]), lineOf({ more: false }, [10, 20, 40], [30]), lineOf({ more: true }, [2, 20, 900], [30]), lineOf({ more: false }, [2, 20, 900], [])])
      for (const p of [0, 0.25, 0.5, 1]) expect(placeOn(line, figureAt(line, p))).toBeCloseTo(p, 6);
  });
  it("puts what never ends at the better end, and takes no harm from nothing", () => {
    expect(placeOn(lineOf({ more: true }, [1, 5], [Infinity]), Infinity)).toBe(1);
    const none = lineOf({ more: true }, [], []);
    expect(Number.isFinite(placeOn(none, 3))).toBe(true);
    expect(placeOn(lineOf({ more: true }, [2, 900], []), 0)).toBe(0);
  });
  it("finds the factor also where the figure is without end", () => {
    const hot = (k: number) => (k < 0.5 ? Infinity : 20 / k);  // (less heat: it never overheats)
    expect(factorFor(hot, 10)).toBeCloseTo(2, 3);
    expect(factorFor(() => 7, 10)).toBeNull();
  });
});
