// A ship's equipment as game starts and loadouts.xml write it: slots by their connection ("../con_engine_01"), a large
// ship's turrets and their shields by slot group. Reads it into slot -> macro and writes a change back, so that a row
// that is not touched stays as it is. The slots and what fits come from the host (model.slots, equipment.ts).
import { fillEmpty, groupSlots, type Choices, type Item, type Slot, type SlotGroup, type Slots } from "../equipment";
import { textValue, type Row, type Value } from "./model";

export type Values = Record<string, Value>;

// the fields a start's ship and a loadout share (core/src/entities/gamestarts.cpp, loadout_fields)
export const slotKeys = ["engines", "weapons", "turrets", "shields", "turret_groups", "shield_groups"] as const;
export const loadoutKeys = [...slotKeys, "thruster", "software", "supplies", "drones", "crew_service", "crew_marines"] as const;

// what is equipped as one: a slot, or a slot group with all its slots
export interface Unit {
  key: string;  // the row's field
  id: string;   // what the row says: "../con_engine_01", "group_front_up_mid"
  slots: Slot[];
}

const kindKey = { engine: "engines", weapon: "weapons", turret: "turrets", shield: "shields" } as const;
const lower = (s: string) => s.trim().toLowerCase();
const pathOf = (s: Slot) => "../" + lower(s.name);

// in the game's 237 loadouts grouped turrets and grouped medium shields go by their group, all else by its path
const byGroup = (s: Slot) => !!s.group.trim() && (s.kind === "turret" || (s.kind === "shield" && s.size === "medium"));

const rowsOf = (values: Values, key: string): Row[] => values[key]?.rows ?? [];

export function units(slots: Slot[], values: Values): Unit[] {
  const own = new Set(["turrets", "shields"].flatMap((k) => rowsOf(values, k).map((r) => k + lower(r.slot?.text ?? ""))));
  const out = new Map<string, Unit>();
  for (const s of slots) {
    const key = kindKey[s.kind];
    const grouped = byGroup(s) && !own.has(key + pathOf(s));  // (unless this ship's data names the slot itself)
    const id = grouped ? lower(s.group) : pathOf(s);
    const field = grouped ? (s.kind === "turret" ? "turret_groups" : "shield_groups") : key;
    const unit = out.get(field + id);
    if (unit) unit.slots.push(s);
    else out.set(field + id, { key: field, id, slots: [s] });
  }
  return [...out.values()];
}

const idKey = (key: string) => (key.endsWith("_groups") ? "group" : "slot");
const rowOf = (values: Values, u: Unit) => rowsOf(values, u.key).find((r) => lower(r[idKey(u.key)]?.text ?? "") === u.id);
export const unitMacro = (values: Values, u: Unit): string => rowOf(values, u)?.macro?.text ?? "";

// rows for slots this ship does not have (a mistake in the game's data, a ship changed by hand)
export function strayRows(list: Unit[], values: Values): { key: string; id: string; macro: Value }[] {
  const known = new Set(list.map((u) => u.key + u.id));
  return slotKeys.flatMap((key) =>
    rowsOf(values, key)
      .map((r) => ({ key, id: r[idKey(key)]?.text ?? "", macro: r.macro ?? { text: "" } }))
      .filter((r) => !known.has(key + lower(r.id))));
}

// one macro into these units ("" empties them): the changed fields
export function equip(values: Values, into: Unit[], macro: string, name = ""): Values {
  const changed: Values = {};
  for (const u of into) {
    const id = idKey(u.key);
    const rows = (changed[u.key] ?? values[u.key])?.rows ?? [];
    const at = rows.findIndex((r) => lower(r[id]?.text ?? "") === u.id);
    const next = !macro ? rows.filter((_, i) => i !== at)
      : at >= 0 ? rows.map((r, i) => (i === at ? { ...r, macro: textValue(macro, name) } : r))
      : [...rows, { [id]: textValue(u.id), macro: textValue(macro, name), ...(id === "group" ? { exact: textValue(String(u.slots.length)) } : {}) }];
    changed[u.key] = { text: "", rows: next };
  }
  return changed;
}

// slot -> macro for the 3D view: every slot is named, so that none keeps what the game's data puts there; what does not
// fit is left out (the host refuses it)
export function viewChoices(data: Slots, list: Unit[], values: Values): Choices {
  const out: Record<string, string> = {};
  for (const u of list) {
    const row = rowOf(values, u);
    const count = row?.exact?.text ? Number(row.exact.text) : 1;  // (without a count the game puts one)
    const macro = lower(row?.macro?.text ?? "");
    u.slots.forEach((s, i) => {
      const item = macro && i < count ? data.fits[s.fits]?.map((f) => data.items[f]).find((x) => lower(x.macro) === macro) : undefined;
      out[s.name] = item?.macro ?? "";
    });
  }
  return out;
}

// something for every slot of a ship the game's data has no loadout for
export function basicEquipment(data: Slots): Values {
  const bare = { ...data, slots: data.slots.map((s) => ({ ...s, macro: "" })) };
  const picked = fillEmpty(groupSlots(bare), data.macro, {});
  const names = new Map(data.items.map((i) => [i.macro, i.name]));
  let values: Values = Object.fromEntries(slotKeys.map((k) => [k, { text: "", rows: [] }]));
  for (const u of units(bare.slots, {})) {
    const macro = picked[u.slots[0].name];
    if (macro) values = { ...values, ...equip(values, [u], macro, names.get(macro)) };
  }
  return values;
}

// "ship_arg_s_fighter_01_a_macro" -> "s"
// the thrusters a ship begins with: any of its size makes it steer, the plainest is the game's usual one
export function basicThruster(data: Slots): Value {
  const list = data.thrusters ?? [];
  const one = list.find((x) => /allround_01_mk1/i.test(x.macro)) ?? list[0];
  return one ? textValue(one.macro, one.name) : textValue("");
}

// the loadout model.slots took the equipment from, when it is one of libraries/loadouts.xml
export const namedLoadout = (text: string) => /^(.+) \(libraries[\\/]loadouts\.xml\)$/.exec(text)?.[1] ?? "";

// units under the groups the equipment column shows (same kind, size and choices)
export interface EquipGroup extends SlotGroup {
  units: Unit[];
}
export function equipGroups(data: Slots, list: Unit[]): EquipGroup[] {
  return groupSlots(data).map((g) => {
    const names = new Set(g.slots.map((s) => s.name));
    return { ...g, units: list.filter((u) => names.has(u.slots[0].name)) };
  });
}

export const itemsByMacro = (data: Slots | null): Map<string, Item> => new Map((data?.items ?? []).map((i) => [lower(i.macro), i]));

// what the player starts with stays when another ship comes: only new entries are added
export function mergeRows(have: Value | undefined, more: Value | undefined, key: string): Value {
  const rows = have?.rows ?? [];
  const known = new Set(rows.map((r) => lower(r[key]?.text ?? "")));
  return { text: "", rows: [...rows, ...(more?.rows ?? []).filter((r) => !known.has(lower(r[key]?.text ?? "")))] };
}

// --- relations --------------------------------------------------------------------------------------------------------

// The value behind 1 to 30 points of standing, as the player sees it in the menus: the game's own table in
// gamestarts.xml (custom_budgeted, <budget><relations><parameters>, its n-th entry)
const points = ["0.00064", "0.00127", "0.00192", "0.00256", "0.0032", "0.0041", "0.0051", "0.0064", "0.0081", "0.01", "0.0129", "0.0163",
  "0.0205", "0.0259", "0.032", "0.041", "0.0515", "0.0647", "0.0813", "0.1", "0.1292", "0.163", "0.205", "0.2596", "0.32", "0.41", "0.515",
  "0.646", "0.812", "1"];
export function toPoints(relation: number): number {
  const size = Math.abs(relation);
  if (size < 0.0003) return 0;
  const off = (p: string) => Math.abs(Math.log(Number(p) / size));
  let best = 0;
  points.forEach((p, i) => {
    if (off(p) < off(points[best])) best = i;
  });
  return Math.sign(relation) * (best + 1);
}
export const fromPoints = (n: number): string => (Math.round(n) === 0 ? "0" : (n < 0 ? "-" : "") + points[Math.min(30, Math.abs(Math.round(n))) - 1]);
