import { expect, it } from "vitest";
import { stationKind, stationSpots } from "./mapStations";

it("puts stations where they stand, never out of the sector", () => {
  const st = (id: string, type: string, at: { x: number; z: number } | null) => ({ id, owner: "argon", type, at });
  const spots = stationSpots({ stations: [st("a", "shipyard", { x: 100_000, z: 100_000 }), st("b", "defence", { x: 0, z: -900_000 }), st("c", "factory", null), st("d", "tradestation", null)] }, 200_000, 100, 10);
  expect(spots.map((s) => [s.kind.id, Math.round(s.x), Math.round(s.y), s.sure])).toEqual([["shipyard", 33, -33, true], ["defence", 0, 72, true], ["other", -5, 73, false], ["tradingstation", 5, 73, false]]);
  expect(stationKind("something new").id).toBe("other");
});
