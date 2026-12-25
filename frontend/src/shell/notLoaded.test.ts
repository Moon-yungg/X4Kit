import { expect, test } from "vitest";
import type { Installed } from "../game";
import { notLoaded } from "./notLoaded";

const mod = (name: string, more: Partial<Installed> = {}): Installed =>
  ({ id: name.toLowerCase().replace(" ", "_"), name, description: "", folder: name, dir: name, game: true, on: false, egosoft: false, project: false, workshop: "", ...more });
const names = (query: string, empty: boolean) => notLoaded([mod("Enhanced Nomad"), mod("Nomad Paints", { on: true }), mod("Big Guns")], query, empty).map((e) => e.name);

test("a search names the mods that are not loaded and may hold what is looked for", () => {
  expect(names("nomad", false)).toEqual(["Enhanced Nomad"]);
  expect(names("nomad raider", false)).toEqual([]);  // something was found: only a whole match counts
  expect(names("nomad raider", true)).toEqual(["Enhanced Nomad"]);
  expect(names("of a", true)).toEqual([]);
  expect(names("", true)).toEqual([]);
  expect(notLoaded([mod("Enhanced Nomad", { game: false, dir: "Nomad Full 1.2", left: { why: "nested", detail: "enhanced_nomad" } })], "nomad raider", true)).toHaveLength(1);
});
