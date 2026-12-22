import { plainText } from "./ui/GameText";
// Equipment picked for the 3D view (host model.slots): which slots a ship has, what fits, what to show. View only: it
// never reaches the mod. Slots are named by the ship component's connection ("con_turret_m_01").
export interface Slot {
  name: string;
  kind: "engine" | "weapon" | "turret" | "shield";
  size: string;   // "small" ... "extralarge", or empty
  group: string;
  macro: string;  // what the game's data puts there, empty when nothing
  fits: number;   // index into Slots.fits
}

export interface Item {
  macro: string;
  name: string;
  icon: string;
  sold: boolean;  // a ware sells it
}

export interface Slots {
  macro: string;
  loadout: string;  // where the game's equipment comes from; empty: the game picks it at run time
  slots: Slot[];
  fits: number[][];  // indexes into items
  items: Item[];
}

// as the host gives them, with the names plain: a mod's colour codes stay out of the lists (ui/GameText.tsx)
export const plainSlots = (d: Slots): Slots => ({ ...d, items: d.items.map((i) => ({ ...i, name: plainText(i.name ?? "") })) });

// slot -> macro, "" for an empty slot; a slot not named keeps the game's own
export type Choices = Readonly<Record<string, string>>;

export interface SlotGroup {
  key: string;
  kind: Slot["kind"];
  size: string;
  slots: Slot[];
  choices: Item[];
}

const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();

export const chosen = (slot: Slot, choices: Choices): string => choices[slot.name] ?? slot.macro;

// slots whose equipment differs between two sets of choices
export function changedSlots(a: Choices, b: Choices): string[] {
  return [...new Set([...Object.keys(a), ...Object.keys(b)])].filter((s) => a[s] !== b[s]);
}

const sizes = ["extrasmall", "small", "medium", "large", "extralarge"];
export const sizeShort = (size: string) => ["XS", "S", "M", "L", "XL"][sizes.indexOf(size)] ?? "";

const kinds = ["engine", "weapon", "turret", "shield"];

// slots of one kind and size that take the same equipment, together: a carrier has dozens of turrets. Offered is what a
// ware sells: the tags alone also let drone and missile engines into every engine slot (docs/formats/xmf.md). Where
// nothing sold fits (some Xenon ships), everything that does; and always what the game itself puts there.
export function groupSlots(data: Slots): SlotGroup[] {
  const groups = new Map<string, SlotGroup>();
  for (const slot of data.slots) {
    const key = `${slot.kind}:${slot.size}:${slot.fits}`;
    let g = groups.get(key);
    if (!g) groups.set(key, (g = { key, kind: slot.kind, size: slot.size, slots: [], choices: [] }));
    g.slots.push(slot);
  }
  for (const g of groups.values()) {
    const fit = (data.fits[g.slots[0].fits] ?? []).map((i) => data.items[i]);
    const sold = fit.some((i) => i.sold);
    const used = (i: Item) => g.slots.some((s) => same(s.macro, i.macro));
    g.choices = fit
      .filter((i) => !sold || i.sold || used(i))
      .sort((a, b) => (a.name || a.macro).localeCompare(b.name || b.macro, undefined, { numeric: true }));
  }
  return [...groups.values()].sort((a, b) => kinds.indexOf(a.kind) - kinds.indexOf(b.kind) || sizes.indexOf(b.size) - sizes.indexOf(a.size));
}

// "ship_arg_s_fighter_01_a_macro" -> "arg": equipment names carry the same maker
const maker = (macro: string) => macro.toLowerCase().split("_")[1] ?? "";

// something for every empty slot: the ship's own maker first, no mining tools where a weapon fits
export function fillEmpty(groups: SlotGroup[], ship: string, choices: Choices): Choices {
  const next: Record<string, string> = { ...choices };
  for (const g of groups) {
    const score = (i: Item) => (maker(i.macro) === maker(ship) ? 2 : 0) + (/mining/i.test(i.macro) ? 0 : 1);
    const best = g.choices.reduce<Item | undefined>((a, b) => (!a || score(b) > score(a) ? b : a), undefined);
    if (best) for (const s of g.slots) if (!chosen(s, choices)) next[s.name] = best.macro;
  }
  return next;
}

// one macro ("" empties) into these slots; a choice equal to the game's own is no choice
export function setSlots(slots: Slot[], macro: string, choices: Choices): Choices {
  const next: Record<string, string> = { ...choices };
  for (const s of slots) {
    if (same(s.macro, macro)) delete next[s.name];
    else next[s.name] = macro;
  }
  return next;
}
