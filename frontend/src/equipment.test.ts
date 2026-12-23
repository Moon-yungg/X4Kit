import { describe, expect, it } from "vitest";
import { changedSlots, chosen, fillEmpty, groupSlots, setSlots, type Slots, stillFitting } from "./equipment";

const data: Slots = {
  macro: "ship_arg_l_x_macro", loadout: "",
  slots: [
    { name: "t1", kind: "turret", size: "medium", group: "", macro: "", fits: 0 },
    { name: "t2", kind: "turret", size: "medium", group: "", macro: "turret_par_a", fits: 0 },
    { name: "e1", kind: "engine", size: "large", group: "", macro: "", fits: 1 },
    { name: "x1", kind: "shield", size: "large", group: "", macro: "", fits: 2 },
    { name: "none", kind: "weapon", size: "large", group: "", macro: "", fits: 3 },
  ],
  fits: [[0, 1, 2], [3, 4], [5], []],
  items: [
    { macro: "turret_arg_mining", name: "A", icon: "", sold: true },
    { macro: "turret_arg_beam", name: "B", icon: "", sold: true },
    { macro: "turret_par_a", name: "C", icon: "", sold: true },
    { macro: "engine_missile", name: "", icon: "", sold: false },
    { macro: "engine_arg_l", name: "Engine", icon: "", sold: true },
    { macro: "shield_xen", name: "", icon: "", sold: false },
  ],
};

describe("equipment for the 3D view", () => {
  const groups = groupSlots(data);
  it("groups slots and offers what is sold, else whatever fits", () => {
    expect(groups.map((g) => [g.kind, g.slots.length, g.choices.map((c) => c.macro)])).toEqual([
      ["engine", 1, ["engine_arg_l"]],
      ["weapon", 1, []],
      ["turret", 2, ["turret_arg_mining", "turret_arg_beam", "turret_par_a"]],
      ["shield", 1, ["shield_xen"]],
    ]);
  });
  it("fills only empty slots, the ship's maker first", () => {
    expect(fillEmpty(groups, data.macro, {})).toEqual({ t1: "turret_arg_beam", e1: "engine_arg_l", x1: "shield_xen" });
    expect(fillEmpty(groups, data.macro, { t1: "turret_par_a", t2: "" }).t1).toBe("turret_par_a");
    expect(fillEmpty(groups, data.macro, { t2: "" }).t2).toBe("turret_arg_beam");
  });
  it("keeps no choice that is the game's own", () => {
    const slots = data.slots.slice(0, 2);
    const all = setSlots(slots, "turret_arg_beam", {});
    expect(all).toEqual({ t1: "turret_arg_beam", t2: "turret_arg_beam" });
    expect(setSlots(slots, "TURRET_par_a", all)).toEqual({ t1: "TURRET_par_a" });
    expect(setSlots(slots, "", {})).toEqual({ t2: "" });
    expect(chosen(slots[1], { t2: "" })).toBe("");
    expect(changedSlots(all, { t1: "turret_arg_beam", e1: "" }).sort()).toEqual(["e1", "t2"]);
  });
});

it("a choice for a slot that went or takes other things is dropped", () => {
  const c = { a: "gun", b: "gun", d: "" };
  expect(stillFitting(c, { a: "m", b: "m", d: "m" }, { a: "m", b: "l" })).toEqual({ a: "gun" });
  expect(stillFitting(c, { a: "m", b: "m", d: "m" }, { a: "m", b: "m", d: "m" })).toBe(c);
});
