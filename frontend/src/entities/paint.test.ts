import { expect, it } from "vitest";
import { paintOf, patternName } from "./paint";

const from = (v: Record<string, string>) => (key: string) => (key in v ? { text: v[key] } : undefined);
const files = [{ value: "assets\\textures\\pattern\\pattern_41_diff", file: "assets/textures/pattern/pattern_41_diff.gz" }];

it("counts what a paint leaves out as the game does", () => {
  expect(paintOf(from({ hue: "", saturation: "-0.5" }), files)).toMatchObject({ hue: 0, saturation: -0.5, scale: 5, strength: 1, sharpness: 100, invert: false, pattern: "", color: [1, 0, 1, 1] });
});
it("finds the pattern's file in any spelling", () => {
  const p = paintOf(from({ pattern: "Assets/textures/pattern/pattern_41_diff.tga", red: "0", invert: "1", scale: "0.5" }), files);
  expect(p).toMatchObject({ pattern: files[0].file, invert: true, scale: 0.5, color: [0, 0, 1, 1] });
  expect(patternName("extensions\\m\\assets\\textures\\pattern\\stripes")).toBe("stripes");
});
