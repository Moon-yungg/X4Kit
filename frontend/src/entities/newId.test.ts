import { expect, it } from "vitest";
import { factionId, idFrom, prefixFrom } from "./newId";

it("makes an id of a name", () => {
  expect(idFrom("far_galaxy Héretic's Rest!", [])).toBe("far_galaxy_heretic_s_rest");
  expect(idFrom("my mod Start", [{ id: "My_Mod_Start" }, { id: "my_mod_start_2" }])).toBe("my_mod_start_3");
  expect(idFrom(" \u65b0\u3057\u3044", [])).toBe("new");
});

it("names a faction as scripts and ships can", () => {
  expect(factionId("2 Moons", [])).toBe("f_2_moons");
  expect(factionId("mod Free Guild", [{ id: "mod_free_guild" }])).toBe("mod_free_guild_2");
  expect(["Free Guild", "Order of the Sun", "Pirates", "", "\u00c4rzte"].map(prefixFrom)).toEqual(["FRG", "OOT", "PIR", "", "ARZ"]);
});
