import { describe, expect, it } from "vitest";
import type { Slot, Slots } from "../equipment";
import { basicEquipment, basicThruster, equip, fromPoints, mergeRows, namedLoadout, strayRows, toPoints, unitMacro, units, viewChoices, type Values } from "./loadout";
import { textValue } from "./model";

const slot = (name: string, kind: Slot["kind"], size: string, group = "", fits = 0): Slot => ({ name, kind, size, group, macro: "", fits });
const data: Slots = {
  macro: "ship_arg_l_destroyer_01_a_macro",
  loadout: "",
  slots: [
    slot("con_Engine_01", "engine", "large", "group_engines"),
    slot("con_t1", "turret", "medium", "group_front ", 1),
    slot("con_t2", "turret", "medium", "group_front ", 1),
    slot("con_s1", "shield", "medium", "group_front", 2),
    slot("con_s_l", "shield", "large", "group_x", 2),
  ],
  fits: [[0], [1, 2], [3]],
  items: [
    { macro: "engine_arg_macro", name: "Engine", icon: "", sold: true },
    { macro: "turret_tel_macro", name: "A Turret", icon: "", sold: true },
    { macro: "turret_arg_macro", name: "B Turret", icon: "", sold: true },
    { macro: "shield_arg_macro", name: "Shield", icon: "", sold: true },
  ],
};
const values: Values = {
  engines: { text: "", rows: [{ slot: textValue("../con_engine_01"), macro: textValue("engine_arg_macro") }, { slot: textValue("../con_gone"), macro: textValue("x") }] },
  turret_groups: { text: "", rows: [{ group: textValue("group_front"), macro: textValue("turret_tel_macro"), exact: textValue("1") }] },
};

describe("a ship's equipment", () => {
  const list = units(data.slots, values);
  it("goes by slot, and by group where the game does", () => {
    expect(list.map((u) => [u.key, u.id, u.slots.length])).toEqual([
      ["engines", "../con_engine_01", 1], ["turret_groups", "group_front", 2], ["shield_groups", "group_front", 1], ["shields", "../con_s_l", 1],
    ]);
    expect(list.map((u) => unitMacro(values, u))).toEqual(["engine_arg_macro", "turret_tel_macro", "", ""]);
    expect(strayRows(list, values).map((r) => r.id)).toEqual(["../con_gone"]);
  });
  it("changes only the rows it has to", () => {
    const next = equip(values, [list[1], list[2]], "m", "M");
    expect(Object.keys(next)).toEqual(["turret_groups", "shield_groups"]);
    expect(next.turret_groups.rows![0].exact.text).toBe("1");  // the row's own number stays
    expect(next.shield_groups.rows![0].exact.text).toBe("1");
    expect(equip(values, [list[0]], "").engines.rows!.map((r) => r.slot.text)).toEqual(["../con_gone"]);
  });
  it("names every slot for the 3D view and leaves out what does not fit", () => {
    expect(viewChoices(data, list, values)).toEqual({ con_Engine_01: "engine_arg_macro", con_t1: "turret_tel_macro", con_t2: "", con_s1: "", con_s_l: "" });
    expect(viewChoices(data, list, equip(values, [list[0]], "story_macro")).con_Engine_01).toBe("");
  });
  it("fills a ship without a loadout, its own maker first", () => {
    const v = basicEquipment(data);
    expect(v.turret_groups.rows![0]).toMatchObject({ group: { text: "group_front" }, macro: { text: "turret_arg_macro", display: "B Turret" }, exact: { text: "2" } });
    expect(v.weapons.rows).toEqual([]);
  });
  it("reads names", () => {
    expect(namedLoadout("basic (libraries/loadouts.xml)")).toBe("basic");
    expect(namedLoadout("default (macro)")).toBe("");
    // by what the host found for the ship, whatever its name says
    const jets = ["combat_01_mk1", "allround_01_mk1"].map((k) => ({ macro: `thruster_gen_m_${k}_macro`, name: k }));
    expect(basicThruster({ ...data, macro: "my_ship_macro", thrusters: jets })).toEqual(textValue("thruster_gen_m_allround_01_mk1_macro", "allround_01_mk1"));
    expect(basicThruster(data).text).toBe("");
    const more = { text: "", rows: [{ ware: textValue("a") }, { ware: textValue("b") }] };
    expect(mergeRows({ text: "", rows: [{ ware: textValue("A") }] }, more, "ware").rows).toHaveLength(2);
  });
});

describe("relations in points", () => {
  it("are those of the game's menus", () => {
    expect([0.0032, 0.01, 0.1, 1, -0.032, 0, -1].map(toPoints)).toEqual([5, 10, 20, 30, -15, 0, -30]);
    for (let n = -30; n <= 30; n++) expect(toPoints(Number(fromPoints(n)))).toBe(n === 0 ? 0 : n);
  });
});
