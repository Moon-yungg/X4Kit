import { expect, test } from "vitest";
import { shortOf, variantValues } from "./variant";

const ship = { hull: { text: "3100" }, mass: { text: "10" }, drag_forward: { text: "7.1" }, cargo: { text: "" }, price_average: { text: "131970" } };
test("a sturdier or faster variant differs as the game's own do", () => {
  expect(variantValues(ship, "same")).toEqual({});
  expect(variantValues(ship, "sturdy")).toEqual({ hull: { text: "3720" }, mass: { text: "12" }, drag_forward: { text: "7.81" }, price_average: { text: "158364" } });
  expect(variantValues(ship, "fast").hull).toEqual({ text: "2583" });
});
test("the short form is two letters", () => {
  expect(shortOf("Vanguard")).toBe("VA");
  expect(shortOf("")).toBe("");
});
