import { expect, it } from "vitest";
import { suggested, withSectors } from "./factionStations";

it("suggests a defence for each sector and spreads the others", () => {
  expect(suggested(["shipyard", "wharf", "equipmentdock"], ["a", "b"]).map((s) => `${s.kind}@${s.sector}`)).toEqual(["defence@a", "defence@b", "shipyard@a", "wharf@b", "equipmentdock@a"]);
  expect(suggested(["shipyard"], [])).toEqual([]);
});

it("keeps what was chosen when the sectors change", () => {
  const chosen = [{ kind: "defence", sector: "a" }, { kind: "wharf", sector: "a" }, { kind: "shipyard", sector: "b" }];
  expect(withSectors(chosen, ["a", "b"], ["b", "c"])).toEqual([{ kind: "wharf", sector: "b" }, { kind: "shipyard", sector: "b" }, { kind: "defence", sector: "c" }]);
  expect(withSectors(chosen, ["a", "b"], [])).toEqual([]);
});
