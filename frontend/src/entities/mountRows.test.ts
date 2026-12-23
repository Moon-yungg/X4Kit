import { expect, test } from "vitest";
import { byLabel, gunOf, slotLabels, type Slots } from "../equipment";
import { mountKind, partnerOf } from "./mountRows";
import type { Row } from "./model";

const row = (name: string, tags: string, x: string, y = "2", z = "30"): Row => ({ name: { text: name }, tags: { text: tags }, x: { text: x }, y: { text: y }, z: { text: z } });

test("a place's twin stands on the other side", () => {
  const rows = [row("a", "turret medium", "10"), row("b", "turret medium", "-10.05"), row("c", "shield medium", "-10"), row("d", "turret large", "0"), row("e", "weapon", "4")];
  expect(partnerOf(rows[0], rows)).toBe(rows[1]);
  expect(partnerOf(rows[1], rows)).toBe(rows[0]);
  expect(partnerOf(rows[2], rows)).toBeUndefined();
  expect(partnerOf(rows[3], rows)).toBeUndefined();
  expect(partnerOf(rows[4], rows)).toBeUndefined();
  expect(mountKind(rows[2])).toBe("shield");
});

test("an empty place shows the range of the first gun on sale that fits", () => {
  const range = { turns: true, tilts: true };
  const item = (macro: string, sold: boolean, r: typeof range | null) => ({ macro, name: macro, icon: "", sold, range: r });
  const slot = (name: string, macro: string) => ({ name, kind: "turret" as const, size: "medium", group: "", macro, fits: 0 });
  const data: Slots = { macro: "s", loadout: "", slots: [slot("con_1", ""), slot("con_2", "Story")], fits: [[0, 1, 2]], items: [item("story", false, range), item("dumb", true, null), item("beam", true, range)] };
  expect(gunOf(data, "CON_1", {})?.macro).toBe("beam");
  expect(gunOf(data, "con_2", {})?.macro).toBe("story");
  expect(gunOf(data, "con_1", { con_1: "dumb" })?.macro).toBe("dumb");
  expect(gunOf(data, "con_9", {})).toBeNull();
});

test("slots are named as a person says them", () => {
  const slot = (name: string, kind: string, size: string) => ({ name, kind, size });
  const slots = [
    slot("con_turret_laser_l_10", "turret", "large"), slot("con_turret_laser_l_02", "turret", "large"), slot("con_turret_L02", "turret", "medium"), slot("con_turret_tf", "turret", "medium"),
    slot("con_shieldgenerator_l_01", "shield", "large"), slot("con_shield", "shield", "small"), slot("con_missilelauncher_01", "weapon", "medium"), slot("connection_turret_large_xe01", "turret", "large"),
    slot("con_engine_01", "engine", "small"), slot("con_engine_1", "engine", "small"),
  ];
  const labels = slotLabels(slots);
  expect([...labels.values()]).toEqual(["Turret L 10", "Turret L 2", "Turret M left 2", "Turret M top front", "Shield L 1", "Shield S", "Missile launcher M 1", "Turret L 1", "Engine S 1 (con_engine_01)", "Engine S 1 (con_engine_1)"]);
  expect(byLabel(slots.slice(0, 2), labels).map((s) => s.name)).toEqual(["con_turret_laser_l_02", "con_turret_laser_l_10"]);
});
