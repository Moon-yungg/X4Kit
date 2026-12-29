// Turrets and shields of a station module as its plan writes them: a macro and a number for each of its slot groups
// ("group01"). The equipment panel of the 3D view shows and changes them, a group standing for one slot of it.
import type { Choices, Slot, Slots } from "../equipment";
import { textValue, type Row } from "../entities/model";

const lower = (s: string | undefined) => (s ?? "").trim().toLowerCase();
const fieldOf = { turret: "turrets", shield: "shields" } as const;
const isKept = (s: Slot): s is Slot & { kind: "turret" | "shield" } => (s.kind === "turret" || s.kind === "shield") && !!s.group.trim();
const nameOf = (s: Slot) => `${s.kind}_${lower(s.group).replace(/^group_?/, "")}`;

// each group as one slot, with the number of places it has
export function groupsOf(data: Slots): Slots {
  const out = new Map<string, Slot & { count: number }>();
  for (const s of data.slots) {
    if (!isKept(s)) continue;
    const name = nameOf(s), was = out.get(name);
    if (was) was.count++;
    else out.set(name, { ...s, name, macro: "", count: 1 });
  }
  return { ...data, slots: [...out.values()] };
}

export function choicesOf(groups: Slots, row: Row): Choices {
  return Object.fromEntries(groups.slots.flatMap((s) => {
    const macro = lower((row[fieldOf[s.kind as "turret" | "shield"]]?.rows ?? []).find((r) => lower(r.group?.text) === lower(s.group))?.macro?.text);
    return macro ? [[s.name, macro]] : [];
  }));
}

// the row with these choices; a group that keeps its macro keeps its whole entry, one the module does not have too
export function withChoices(groups: Slots, row: Row, choices: Choices): Row {
  const next = { ...row }, before = choicesOf(groups, row);
  for (const s of groups.slots) {
    const macro = lower(choices[s.name]);
    if (macro === lower(before[s.name])) continue;
    const field = fieldOf[s.kind as "turret" | "shield"], rows = next[field]?.rows ?? [], at = rows.findIndex((r) => lower(r.group?.text) === lower(s.group));
    const entry = { group: textValue(at >= 0 ? rows[at].group.text : s.group), macro: textValue(macro, groups.items.find((i) => lower(i.macro) === macro)?.name), exact: textValue(String(s.count ?? 1)) };
    next[field] = { text: "", rows: !macro ? rows.filter((_, i) => i !== at) : at >= 0 ? rows.map((r, i) => (i === at ? entry : r)) : [...rows, entry] };
  }
  return next;
}

export interface Hung { group: string; kind: "turret" | "shield"; macro: string; count: number }
export const hungAt = (row: Row): Hung[] => (["turret", "shield"] as const).flatMap((kind) => (row[fieldOf[kind]]?.rows ?? [])
  .filter((r) => r.macro?.text).map((r) => ({ kind, group: lower(r.group?.text), macro: lower(r.macro.text), count: r.exact?.text ? Number(r.exact.text) || 0 : 1 })));  // (without a number: one)

// slot -> macro for the 3D view; what does not fit is left out (the host refuses it)
export function shownSlots(data: Slots, hung: readonly Hung[]): Choices {
  const out: Record<string, string> = {};
  for (const h of hung)
    for (const s of data.slots.filter((x) => x.kind === h.kind && lower(x.group) === h.group).slice(0, h.count))
      if (data.fits[s.fits]?.some((f) => lower(data.items[f].macro) === h.macro)) out[s.name] = h.macro;
  return out;
}
