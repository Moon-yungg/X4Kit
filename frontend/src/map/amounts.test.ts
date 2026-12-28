import { describe, expect, it } from "vitest";
import { heldIn, layOut, shortAmount, shownText } from "./amounts";

const area = (ware: string, amount: number, holds: number, factor = 1, respawn = 60) => ({ ware, yield: "", region: "", connection: "", speed: "", amount, holds, factor, respawn });

describe("resources on the galaxy map", () => {
  it("adds up what a sector holds", () => {
    const held = heldIn({ resources: [area("ice", 1, 5000), area("ore", 2, 200000), area("ore", 1, 1000000, 0.5, 120), { ...area("ore", 1, 0), region: "r" }], bare: ["ice"] });
    expect(held.map((h) => [h.ware, h.areas, h.holds, h.bare])).toEqual([["ore", 3, 1400000, false], ["ice", 1, 5000, true]]);
    expect((["holds", "factor", "respawn"] as const).map((w) => shownText(held[0], w, "en"))).toEqual(["1.4M", "×0.5–1", "60–120′"]);
  });
  it("shortens amounts", () => {
    expect([500, 5000, 200000, 999999, 1000000, 32000000].map((n) => shortAmount(n, "en"))).toEqual(["500", "5k", "200k", "1M", "1M", "32M"]);
  });
  it("puts them where there is room, inside the hexagon and never on each other", () => {
    const texts = ["200k", "1.4M", "50k", "500", "3M", "2M"], names = ["Ore", "Silicon", "Ice", "Nividium", "Hydrogen", "Helium"];
    const how = (r: number, from: number | null) => layOut(texts, names, r, from)?.how;
    expect([how(200, -160), how(70, -20), how(60, null), how(20, null), how(3, null)]).toEqual(["names", "numbers", "numbers", "dots", undefined]);
    for (const [r, from] of [[200, -160], [100, -55], [70, null], [40, null], [20, null]] as const) {
      const { pills } = layOut(texts, names, r, from)!;
      expect(pills.length).toBe(texts.length);
      for (const p of pills) {
        for (const x of [p.x, p.x + p.w]) expect(Math.abs(p.y) * 0.577 + Math.abs(x)).toBeLessThanOrEqual(r);
        for (const o of pills) if (o !== p && Math.abs(o.y - p.y) < 1) expect(o.x + o.w <= p.x || p.x + p.w <= o.x).toBe(true);
      }
    }
  });
});
