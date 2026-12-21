import { describe, expect, it } from "vitest";
import { formatDecimal, parseDecimal } from "./numbers";

describe("numbers", () => {
  it("are read as the reader's language writes them", () => {
    expect(["1.500.000", "1.500", "1.500,25", "1,5", "0.125", "15", "1.50", "25 %", "-2.000", "viel", ""].map((s) => parseDecimal(s, "de")))
      .toEqual([1500000, 1500, 1500.25, 1.5, 0.125, 15, 1.5, 25, -2000, null, null]);
    expect(["1,500,000", "1,500.25", "1.500", "-2,000", "1e-5"].map((s) => parseDecimal(s, "en"))).toEqual([1500000, 1500.25, 1.5, -2000, 0.00001]);
  });
  it("come back as they were shown", () => {
    for (const language of ["de", "en"])
      for (const n of [0, 0.25, -13617.273, 1500, 160000, 1.234, 0.001, 207840000, 1e-7])
        expect(parseDecimal(formatDecimal(n, undefined, language), language)).toBe(n);
    expect(formatDecimal(-13617.273, undefined, "de")).toBe("-13617,273");
    expect(formatDecimal(2, 2, "de")).toBe("2,00");
  });
});
