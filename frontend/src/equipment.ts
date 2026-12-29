import type { FiringRange } from "./firingRange";
import { t } from "./i18n";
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
  count?: number; // it stands for so many (stations/equip.ts)
}

export interface Item {
  macro: string;
  name: string;
  icon: string;
  sold: boolean;  // a ware sells it
  range?: FiringRange | null;  // how far it turns; null: not at all
}

export interface Slots {
  macro: string;
  loadout: string;  // where the game's equipment comes from; empty: the game picks it at run time
  slots: Slot[];
  fits: number[][];  // indexes into items
  items: Item[];
  thrusters?: { macro: string; name: string }[];  // those of the ship's size
}

// as the host gives them, with the names plain: a mod's colour codes stay out of the lists (ui/GameText.tsx)
export const plainSlots = (d: Slots): Slots => ({ ...d, items: d.items.map((i) => ({ ...i, name: plainText(i.name ?? "") })), thrusters: d.thrusters?.map((x) => ({ ...x, name: plainText(x.name) })) });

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

// the gun whose firing range a slot shows: the one that hangs there, else the first on sale that fits
export function gunOf(data: Slots, slot: string, choices: Choices): Item | null {
  const s = data.slots.find((x) => same(x.name, slot));
  if (!s) return null;
  const macro = chosen(s, choices);
  const fit = (data.fits[s.fits] ?? []).map((i) => data.items[i]);
  return (macro ? data.items.find((i) => same(i.macro, macro)) : fit.find((i) => i.sold && i.range) ?? fit.find((i) => i.range)) ?? null;
}

// what a view hangs at a place nobody has equipped: what the button "Fill empty slots" would, and of several as good the
// lowest one (a mod's "medium" turrets go up to the size of a fighter; how high it turns above its foot tells)
export function starterFor(data: Slots, name: string): string {
  const slots = data.slots.filter((s) => s.name === name);
  if (slots[0]?.macro) return slots[0].macro;
  const high = (i: Item) => (i.range ? Math.abs(i.range.at?.[1] ?? 0) : Infinity);
  const groups = groupSlots({ ...data, slots }).map((g) => ({ ...g, choices: [...g.choices].sort((a, b) => (high(a) === high(b) ? 0 : high(a) - high(b))) }));
  return fillEmpty(groups, data.macro, {})[name] ?? "";
}

// the choices whose slot is as it was: the game's model refuses one for a slot that is gone or takes other things now
export function stillFitting(choices: Choices, before: Readonly<Record<string, string>>, now: Readonly<Record<string, string>>): Choices {
  const kept = Object.entries(choices).filter(([slot]) => before[slot] === now[slot]);
  return kept.length === Object.keys(choices).length ? choices : Object.fromEntries(kept);
}

// slots whose equipment differs between two sets of choices
export function changedSlots(a: Choices, b: Choices): string[] {
  return [...new Set([...Object.keys(a), ...Object.keys(b)])].filter((s) => a[s] !== b[s]);
}

const sizes = ["extrasmall", "small", "medium", "large", "extralarge"];
export const sizeShort = (size: string) => ["XS", "S", "M", "L", "XL"][sizes.indexOf(size)] ?? "";

const sides: Record<string, string[]> = { l: ["left"], r: ["right"], f: ["front"], b: ["back"], t: ["top"], tf: ["top", "front"], tb: ["top", "back"], mid: ["middle"], external: ["outside"] };
const words = ["left", "right", "front", "back", "top", "bottom", "middle", "outside"];
const said = (word: string) => ({ left: t("left"), right: t("right"), front: t("front"), back: t("back"), top: t("top"), bottom: t("bottom"), middle: t("middle"), outside: t("outside") })[word] ?? word;
const kindWord = (kind: string, rest: string) => (kind === "turret" ? t("Turret %1", rest) : kind === "engine" ? t("Engine %1", rest) : kind === "shield" ? t("Shield %1", rest)
  : kind === "launcher" ? t("Missile launcher %1", rest) : t("Weapon %1", rest)).trim();

// "con_turret_laser_l_02" as a person says it, "Turret L 2". In a name an "l" is the slot's size where that is large,
// else the left side; what is not known stays as it is.
function slotLabel({ name, kind, size }: Pick<Slot, "name" | "size"> & { kind: string }): string {
  const short = sizeShort(size);
  const own = name.toLowerCase().startsWith("con_x4kit_");  // a place added to the ship (entities/mountRows.ts)
  const parts = name.toLowerCase().replace(/^con(nection)?_(x4kit_)?/, "").split("_").flatMap((p) => p.match(/[a-z]+|\d+/g) ?? []);
  const where: string[] = [], numbers: string[] = [], other: string[] = [];
  let what = kind;
  for (const p of parts) {
    if (/^\d+$/.test(p)) numbers.push(String(Number(p)));
    else if (p === "missilelauncher") what = "launcher";
    else if (/^(turret|(primary)?weapon|engine|shield(gen(erator)?)?|laser|xe|small|medium|large|extralarge|xs|s|m|xl)$/.test(p) || p === short.toLowerCase()) continue;
    else if (sides[p] || words.includes(p)) where.push(...(sides[p] ?? [p]).map(said));
    else other.push(p);
  }
  return kindWord(what, [short, ...where, ...other, own && t("new"), ...numbers].filter(Boolean).join(" "));
}

// a label for each slot, by name; two that would read the same keep their own names beside it
export function slotLabels(slots: (Pick<Slot, "name" | "size"> & { kind: string })[]): Map<string, string> {
  const out = new Map(slots.map((s) => [s.name, slotLabel(s)])), seen = new Map<string, number>();
  for (const l of out.values()) seen.set(l, (seen.get(l) ?? 0) + 1);
  for (const [name, l] of out) if (seen.get(l)! > 1) out.set(name, `${l} (${name})`);
  return out;
}

const inOrder = new Intl.Collator(undefined, { numeric: true, sensitivity: "base" });
export const byLabel = <T extends { name: string }>(list: T[], labels: Map<string, string>): T[] =>
  [...list].sort((a, b) => inOrder.compare(labels.get(a.name) ?? a.name, labels.get(b.name) ?? b.name));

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
