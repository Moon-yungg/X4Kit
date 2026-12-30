import { expect, it } from "vitest";
import { readNow } from "./JumpBar";

it("marks the card that is read", () => {
  expect(readNow([100, 500, 500, 900], 60, false)).toBe(0);  // before the first
  expect(readNow([-400, 50, 50, 450], 60, false)).toBe(1);  // of two side by side the first
  expect(readNow([-900, -500, -500, 200], 60, true)).toBe(3);  // the page's end: the last never gets to the top
});
