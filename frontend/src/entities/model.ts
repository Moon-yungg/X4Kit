// Entities as the host describes them (core/include/x4/entity.h, host/entities.cpp): kinds, lists, one entity's values
import { hasGameMarkup, plainText } from "../ui/GameText";
import { useEffect, useMemo, useState, useSyncExternalStore } from "react";
import { request } from "../bridge";
import { gameState, gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";

export type FieldType = "text" | "name" | "number" | "integer" | "bool" | "choice" | "ref" | "tags" | "rows";

// what a change does to a game begun before it (core: x4::in_save)
export interface InSave { reach: "now" | "later" | "unsure" | "newgame"; why: string }

export interface Field {
  key: string;
  label: string;  // catalog key
  type: FieldType;
  path: string;
  unit?: string;
  ref?: string;
  refByMacro?: boolean;  // the value is the macro of what it points to, not the id
  help?: string;
  fallback?: string;  // what the game takes when the value is not there
  fixedRows?: boolean;  // the rows are the game's: neither more nor fewer
  readonly?: boolean;
  standing?: boolean;  // a relation, shown in the menu's points: -30 to 30
  percent?: boolean;  // 1 in the file is the whole: shown as 100 %
  bar?: boolean;  // a slider beside the number, from min to max
  ungrouped?: boolean;  // a number without thousands separators (a year)
  quoted?: boolean;  // the file writes the id as a script text: 'ter_defence'
  share?: boolean;  // a weight in a row: shown with its part of all rows' weights
  spoken?: boolean;  // a name the ship's computer says: it can have recordings (Recordings.tsx)
  optional?: boolean;  // a reference that may be emptied; false: a form that waits for it
  twins?: string[];  // fields that usually hold the same
  repeats?: boolean;  // rows: the same key may be added again
  zeroNoLimit?: boolean;  // 0 is no limit, not none
  ifThere?: boolean;  // left out for an entity whose file has no place for it
  bracketed?: boolean;  // tags written "[a, b]"
  min?: number;
  max?: number;
  choices?: { value: string; label: string; group?: string }[];  // group: only for entities of this group
  columns?: Field[];
  inSave?: InSave;  // where it differs from the kind's
}
export interface Section {
  id: string;
  label: string;
  widget: string;
  fields: Field[];
}
export interface Kind {
  id: string;
  label: string;
  plural: string;
  area: string;
  glyph: keyof typeof Glyph;
  macro: boolean;
  canCreate?: boolean;  // a plain new one is possible, without a template
  only?: string;  // the one page of a kind of settings: neither copied nor taken out
  under?: string;  // its entities belong to one of this kind each (`group`): the navigator lists them below it
  noRemove?: boolean;  // is changed, not taken out
  noCopy?: boolean;  // stands for something made elsewhere (a place on the map): no second one from here
  lookup?: boolean;  // only to name and pick references: no page of its own
  sections: Section[];
  inSave: InSave;
  compare?: string[];  // the table's columns to begin with (columns.ts)
}
export interface Value {
  present?: boolean;
  text: string;
  display?: string;
  nowhere?: boolean;  // the file has no place for it
  source?: string;  // a name's text with its forms by gender, for editing
  rows?: Row[];
  voice?: Record<string, string>;  // new recordings of a name by spoken language, base64; "": taken out
  from?: string;  // the text reference a newly typed name had, for its recordings
  was?: string;  // missions: the text the edit started from; the host refuses to overwrite another one
}
export type Row = Record<string, Value>;
export interface Summary {
  id: string;
  name: string;  // plain: the game's colour codes left out
  marked?: string;  // the name with them, when it has any (shown with <GameText>)
  group?: string;
  groupName?: string;
  icon?: string;
  modified?: boolean;
  added?: boolean;
  macro?: string;
  kind?: string;  // a lookup kind's row: the kind that has a page for it
  source?: string;  // the extension that brings it
}
export interface Entity {
  summary: Summary;
  description: string;
  macro: string;
  macroPath: string;
  sameShot?: { id: string; name: string }[];  // other guns with the same projectile
  path: string;
  values: Record<string, Value>;
  game: Record<string, Value>;
}

// values are equal when what would be written is: the readable display does not count
export function sameValue(a: Value | undefined, b: Value | undefined): boolean {
  if ((a?.text ?? "") !== (b?.text ?? "")) return false;
  const heard = a?.voice ?? {}, other = b?.voice ?? {}, langs = Object.keys(heard);
  if (langs.length !== Object.keys(other).length || langs.some((l) => heard[l] !== other[l])) return false;
  const x = a?.rows ?? [], y = b?.rows ?? [];
  return x.length === y.length && x.every((row, i) => {
    const keys = new Set([...Object.keys(row), ...Object.keys(y[i])]);
    return [...keys].every((k) => sameValue(row[k], y[i][k]));
  });
}
export const textValue = (text: string, display?: string): Value => ({ text, ...(display ? { display } : {}) });

let kinds: Kind[] = [];
const kindListeners = new Set<() => void>();
export async function loadKinds(): Promise<void> {
  const next = await request<Kind[]>("entity.kinds", { lang: gameLanguage() });  // (another version of the game has other fields, a mod its own licences)
  if (JSON.stringify(next) === JSON.stringify(kinds)) return;
  kinds = next;
  kindListeners.forEach((l) => l());
}
export const useKinds = () =>
  useSyncExternalStore((l) => {
    kindListeners.add(l);
    return () => {
      kindListeners.delete(l);
    };
  }, () => kinds);
export const kindById = (id: string) => kinds.find((k) => k.id === id);
export const kindGlyph = (k: Kind | undefined) => (k && Glyph[k.glyph]) ?? Glyph.Cube;

// the names of what the values point to, plain; a text's own codes stay, they are edited
export const plainValue = (v: Value): Value => {
  const named = hasGameMarkup(v.display) && !hasGameMarkup(v.text) && !v.text.includes("{") && v.source === undefined;
  return !named && !v.rows ? v : { ...v, ...(named ? { display: plainText(v.display!) } : {}), ...(v.rows ? { rows: v.rows.map((r) => plainValues(r)) } : {}) };
};
const plainValues = (all: Record<string, Value>): Record<string, Value> => Object.fromEntries(Object.entries(all).map(([k, v]) => [k, plainValue(v)]));
// steps the game only has an id for, in the words the sector's form uses for them
const steps: Record<string, Record<string, string>> = {
  resourceyield: { verylow: "Very low", low: "Low", medium: "Medium", high: "High", veryhigh: "Very high" },
  gatherspeed: { veryslow: "Very slow", slow: "Slow", average: "Average", fast: "Fast", veryfast: "Very fast" },
  resourcesize: { sphere_tiny: "Tiny", sphere_small: "Small", sphere_medium: "Medium", sphere_large: "Large", sphere_huge: "Huge" },
};
export const inSteps = (kind: string) => kind in steps;  // the game's own order says more than the alphabet
const spoken = (kind: string, s: Summary): Summary => (s.name === s.id && steps[kind]?.[s.id] ? { ...s, name: t(steps[kind][s.id]) } : s);

export const plainEntity = (e: Entity | null, kind = ""): Entity | null => e && { ...e, sameShot: e.sameShot?.map((s) => ({ ...s, name: plainText(s.name) })), summary: spoken(kind, plainSummary(e.summary)), values: plainValues(e.values), game: e.game && plainValues(e.game) };
// a name with the game's colour codes: plain for search, sort and tabs, the marked one kept for showing
export const plainSummary = (s: Summary): Summary => (hasGameMarkup(s.name) ? { ...s, marked: s.name, name: plainText(s.name) } : s);

// the mod or DLC that brings it, by name and id: found by either
export const modOf = (s: Summary): string => (s.source ? `${gameState().extensions?.find((e) => e.id === s.source)?.name ?? ""} ${s.source}`.trim() : "");
export const modName = (s: Summary): string => (s.source ? gameState().extensions?.find((e) => e.id === s.source)?.name || s.source : "");

// one list per kind and load of the game, shared by the navigator, the pickers and the palette
const lists = new Map<string, { generation: number; promise: Promise<Summary[]>; rows?: Summary[] }>();
export function listEntities(kind: string, generation: number): Promise<Summary[]> {
  const known = lists.get(kind);
  if (known?.generation === generation) return known.promise;
  const entry = {
    generation,
    promise: request<Summary[]>("entity.list", { kind, lang: gameLanguage() }).then((rows) => rows.map((s) => spoken(kind, plainSummary(s)))),
    rows: known?.rows,
  } as { generation: number; promise: Promise<Summary[]>; rows?: Summary[] };
  entry.promise.then((rows) => (entry.rows = rows), () => lists.delete(kind));
  lists.set(kind, entry);
  return entry.promise;
}
// the game's entities the mod took out
export function useRemoved(kind: string | undefined): Summary[] {
  const generation = useGeneration();
  const { state: game, project } = useGame();
  const folder = project?.folder;
  const [state, setState] = useState<{ kind?: string; rows: Summary[] }>({ rows: [] });
  useEffect(() => {
    if (!kind || game !== "ready" || !folder) return setState({ rows: [] });
    let live = true;
    request<Summary[]>("entity.removed", { kind, lang: gameLanguage() }).then((rows) => live && setState({ kind, rows: rows.map(plainSummary) }), () => {});
    return () => {
      live = false;
    };
  }, [kind, generation, game, folder]);
  return state.kind === kind ? state.rows : none;
}
const none: Summary[] = [];
export function useEntities(kind: string | undefined): { rows: Summary[] | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ kind?: string; rows: Summary[] | null; error: string }>({ rows: null, error: "" });
  useEffect(() => {
    if (!kind || !ready) return;
    let live = true;
    listEntities(kind, generation).then(
      (rows) => live && setState({ kind, rows, error: "" }),
      (e: Error) => live && setState({ kind, rows: null, error: e.message }),
    );
    return () => {
      live = false;
    };
  }, [kind, generation, ready]);
  // (another kind's rows never show for a moment; the old rows of the same kind do while a reload runs)
  return state.kind === kind ? state : { rows: (kind && lists.get(kind)?.rows) || null, error: "" };
}

// one row of a kind's list by id, for references (nothing is asked for without an id)
export function useSummary(kind: string | undefined, id: string | undefined): Summary | undefined {
  const { rows } = useEntities(id ? kind : undefined);
  return useMemo(() => (rows ? byId(rows).get(id ?? "") ?? byMacro(rows).get((id ?? "").toLowerCase()) : undefined), [rows, id]);
}
const indexes = new WeakMap<Summary[], Map<string, Summary>>();
function byId(rows: Summary[]): Map<string, Summary> {
  let index = indexes.get(rows);
  if (!index) indexes.set(rows, (index = new Map(rows.map((r) => [r.id, r]))));
  return index;
}
// (macros compare without case, and a sector's id is one)
const macroIndexes = new WeakMap<Summary[], Map<string, Summary>>();
function byMacro(rows: Summary[]): Map<string, Summary> {
  let index = macroIndexes.get(rows);
  if (!index) macroIndexes.set(rows, (index = new Map(rows.map((r) => [(r.macro ?? r.id).toLowerCase(), r]))));
  return index;
}

// what a reference writes for the picked row (macro names go in lower case, as the game's files have them)
export const refText = (field: Field, id: string, row: Summary | undefined) => (field.refByMacro ? (row?.macro ?? id).toLowerCase() : field.quoted ? `'${id}'` : id);
export const refId = (field: Field, text: string) => (field.quoted ? text.replace(/^'(.*)'$/, "$1") : text);
// where a reference leads: the kind and id of the page, or nothing when there is none
export function pageOf(kind: string | undefined, row: Summary | undefined, id: string): { kind: string; id: string } | null {
  const known = kind ? kindById(kind) : undefined;
  if (!known) return null;
  if (known.lookup) return row?.kind ? { kind: row.kind, id: row.id } : null;
  return { kind: known.id, id: row?.id ?? id };
}

// the twins of a changed field that still hold what it held before
export const twinsLeft = (twins: string[], before: string, now: string, value: (key: string) => string): string[] =>
  before === now ? [] : twins.filter((k) => value(k) === before);
