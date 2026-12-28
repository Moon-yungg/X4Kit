import { expect, it } from "vitest";
import { heightOf } from "./heights";
import type { Sector } from "./SectorSide";

it("counts what a height stands for", () => {
  const area = (ware: string, amount: number, holds: number) => ({ ware, amount, holds, yield: "", region: "", connection: "", speed: "", factor: 1, respawn: 1 });
  const s: Sector = { own: false, macro: "a", name: "A", x: 0, z: 0, sunlight: 1.5, economy: 0.4, security: -1, owner: "argon", stations: [{ id: "s", owner: "argon", type: "wharf", at: null }], resources: [area("ore", 2, 100), area("ice", 1, 50)] };
  expect((["", "holds", "stations", "sunlight", "economy", "security"] as const).map((h) => heightOf(s, h))).toEqual([0, 250, 1, 1.5, 0.4, 0]);
  expect(heightOf(s, "holds", "ice")).toBe(50);
});
