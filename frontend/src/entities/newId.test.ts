import { expect, it } from "vitest";
import { idFrom } from "./newId";

it("makes an id of a name", () => {
  expect(idFrom("far_galaxy Héretic's Rest!", [])).toBe("far_galaxy_heretic_s_rest");
  expect(idFrom("my mod Start", [{ id: "My_Mod_Start" }, { id: "my_mod_start_2" }])).toBe("my_mod_start_3");
  expect(idFrom(" \u65b0\u3057\u3044", [])).toBe("new");
});
