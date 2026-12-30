import { describe, expect, it } from "vitest";
import { escortsOf, roleOf, totals } from "./jobCounts";
import { dice, dropOf, expected, rolled } from "./loot";
import { costs, hourly, perHour, priceFor, type Recipe } from "./profit";

describe("what a ware brings", () => {
  // hull parts of 9.00
  const r: Recipe = { time: 900, amount: 294, workforce: 0.37, needs: [{ ware: "energycells", amount: 80 }, { ware: "graphene", amount: 40 }, { ware: "refinedmetals", amount: 280 }] };
  const price = (w: string) => ({ energycells: 16, graphene: 166, refinedmetals: 148 })[w] ?? 0;
  it("splits the price", () => {
    const cost = costs(r, price).reduce((s, c) => s + c.cost, 0);
    expect(cost).toBeCloseTo(167.9, 1);
    expect(hourly(r, 209, cost)).toBeCloseTo(48344, -1);
    expect(priceFor(r, cost, hourly(r, 230, cost), 146, 272)).toBe(230);
    expect(priceFor(r, cost, 1e9, 146, 272)).toBe(272);
    expect(perHour(r, 1)).toBe(402 * 4);  // 294 * 1.37 = 402.78, cut off
  });
});

describe("loot", () => {
  it("takes what is not written as the game does", () => {
    expect(dropOf("", "", "")).toEqual({ chance: 100, min: 1, max: 1 });
    expect(dropOf("50", "2", "")).toEqual({ chance: 50, min: 2, max: 2 });
    expect(expected([dropOf("50", "1", "3"), dropOf("", "", "")])).toBe(2);
  });
  it("rolls as often as the chance says", () => {
    const d = dropOf("30", "1", "3"), all = Array.from({ length: 20000 }, (_, n) => rolled(d, dice(n % 200, n % 7, n)));
    expect(all.filter((n) => n > 0).length / all.length).toBeCloseTo(0.3, 1);
    expect(new Set(all)).toEqual(new Set([0, 1, 2, 3]));
    expect(rolled(dropOf("100", "", ""), dice(1, 1, 1))).toBe(1);
    expect(rolled(dropOf("0", "", ""), [0, 0])).toBe(0);
  });
});

describe("jobs", () => {
  it("counts what is alike", () => {
    const job = (id: string, faction: string, galaxy: number, more = {}) => ({ id, faction, size: "ship_s", tags: ["fighter"], galaxy, off: false, ...more });
    const all = totals([job("a", "argon", 30), job("b", "argon", 12), job("c", "xenon", 97, { tags: ["military"] }), job("d", "xenon", 5, { off: true }), job("e", "xenon", 5, { size: "ship_m" }), job("f", "teladi", 9, { tags: ["trader"] })],
      { id: "a", faction: "argon", size: "ship_s", role: "military", galaxy: 40, off: false });
    expect(all).toEqual([{ faction: "xenon", all: 97, mine: 0 }, { faction: "argon", all: 52, mine: 40 }]);
    expect([escortsOf(3, 1), escortsOf(3, 0), escortsOf(1, 2), escortsOf(0, 0)]).toEqual([[2, 3], [3, 3], [0, 2], [1, 1]]);
    expect(roleOf(["miner", "solid"])).toBe("miner");
  });
});
