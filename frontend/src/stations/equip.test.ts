import { describe, expect, it } from "vitest";
import type { Slots } from "../equipment";
import { textValue, type Row } from "../entities/model";
import { choicesOf, groupsOf, hungAt, shownSlots, withChoices } from "./equip";

const slot = (name: string, kind: "turret" | "shield", group: string) => ({ name, kind, size: "medium", group, macro: "", fits: kind === "turret" ? 0 : 1 });
const item = (macro: string) => ({ macro, name: macro.toUpperCase(), icon: "", sold: true });
const data: Slots = { macro: "disc", loadout: "", slots: [slot("t1", "turret", "group01"), slot("t2", "turret", "group01"), slot("t3", "turret", "group02"), slot("s1", "shield", "group01")], fits: [[0, 1], [2]], items: [item("gun"), item("laser"), item("shield")] };
const entry = (group: string, macro: string, exact = "", more: Row = {}): Row => ({ group: textValue(group), macro: textValue(macro), exact: textValue(exact), ...more });

describe("a station module's turrets and shields", () => {
  const groups = groupsOf(data);
  it("takes a group for one slot", () => {
    expect(groups.slots.map((s) => [s.name, s.count])).toEqual([["turret_01", 2], ["turret_02", 1], ["shield_01", 1]]);
  });
  it("writes a group with all its places and leaves the others alone", () => {
    const kept = entry("group02", "gun", "", { path: textValue("..") }), row: Row = { turrets: { text: "", rows: [kept] } };
    expect(choicesOf(groups, row)).toEqual({ turret_02: "gun" });
    const next = withChoices(groups, row, { turret_01: "laser", turret_02: "gun", shield_01: "shield" });
    expect(next.turrets.rows![0]).toBe(kept);
    expect(hungAt(next)).toEqual([{ kind: "turret", group: "group02", macro: "gun", count: 1 }, { kind: "turret", group: "group01", macro: "laser", count: 2 }, { kind: "shield", group: "group01", macro: "shield", count: 1 }]);
    expect(shownSlots(data, hungAt(next))).toEqual({ t3: "gun", t1: "laser", t2: "laser", s1: "shield" });
    expect(hungAt(withChoices(groups, next, {}))).toEqual([]);
    expect(shownSlots(data, [{ kind: "shield", group: "group01", macro: "gun", count: 1 }])).toEqual({});  // does not fit
  });
});
