import { describe, expect, it } from "vitest";
import { limits, valueStep, yieldStep } from "./bands";

const yields = ["lowest", "verylow", "lowminus", "low", "lowplus", "lowextra", "medlow", "medium", "medplus", "medhigh", "highlow", "high", "highplus", "veryhigh", "highest"];

describe("map scale", () => {
  it("takes the richest of a sector's resources", () => {
    expect(yieldStep(yields, [])).toBe(0);
    expect(yieldStep(yields, ["lowest"])).toBe(1);
    expect(yieldStep(yields, ["low", "medhigh", "lowest"])).toBe(3);
    expect(yieldStep(yields, ["highest"])).toBe(5);
    expect(yieldStep(yields, ["a mod's own"])).toBe(3);
    const since900 = ["verylow", "low", "medium", "high", "veryhigh"];
    expect(since900.map((y) => yieldStep(since900, [y]))).toEqual([1, 2, 3, 4, 5]);
  });
  it("sorts values into steps, zero apart", () => {
    expect([0, 0.1, 0.2, 0.21, 0.8, 1].map((v) => valueStep(v, limits.economy))).toEqual([0, 1, 1, 2, 4, 5]);
    expect([0.5, 1.2, 9].map((v) => valueStep(v, limits.sunlight))).toEqual([1, 3, 5]);
  });
});
