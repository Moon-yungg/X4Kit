// The table of a kind ("Compare", CompareView.tsx) without its page: which fields can be columns and which begin,
// sorting and filtering
import type { Field, Kind, Section, Summary, Value } from "./model";
import { folded } from "../folded";

export interface Column {
  field: Field;
  section: Section;
  editable: boolean;  // in the cell; the others belong together with more of their section and are changed in the form
}
export interface TableRow {
  summary: Summary;
  values: Record<string, Value>;
  game?: Record<string, Value>;  // what differs from the game; absent: nothing does
}

const plain = new Set(["", "price", "stats"]);
const shown = new Set([...plain, "place", "startplayer"]);  // the other special editors hold lists or switch fields on and off

export function columnsOf(kind: Kind): Column[] {
  return kind.sections.filter((s) => shown.has(s.widget)).flatMap((section) =>
    section.fields
      .filter((f) => f.type !== "rows" && f.type !== "tags" && f.key !== "name" && f.key !== "title" && f.key !== "description")
      .map((field) => ({ field, section, editable: plain.has(section.widget) && !field.readonly })));
}
export function startColumns(kind: Kind): string[] {
  const all = columnsOf(kind).map((c) => c.field.key);
  const start = (kind.compare ?? []).filter((k) => all.includes(k));
  return start.length ? start : all.slice(0, 6);
}

// a value the form leaves out as well (a macro without a heat element has no cooling rate) cannot be made here
export const cellEditable = (c: Column, row: TableRow): boolean =>
  c.editable && (c.section.widget !== "stats" || !!row.values[c.field.key]?.text || !!row.game?.[c.field.key]?.text);

export interface Sort {
  key: string;  // a column, "name" or "group"
  down: boolean;
}
export const isNumber = (f: Field | undefined) => f?.type === "number" || f?.type === "integer";

// by value, with what has none last either way. `text`: what a cell shows
export function sortRows(rows: TableRow[], sort: Sort, columns: Column[], text: (row: TableRow, key: string) => string): TableRow[] {
  const numbers = isNumber(columns.find((c) => c.field.key === sort.key)?.field);
  const keyed = rows.map((row) => {
    const shown = text(row, sort.key), raw = row.values[sort.key]?.text ?? "";
    return { row, shown, n: Number(raw), none: numbers ? raw === "" || !Number.isFinite(Number(raw)) : shown === "" };
  });
  const order = new Intl.Collator(undefined, { numeric: true }).compare;
  keyed.sort((a, b) => {
    if (a.none || b.none) return Number(a.none) - Number(b.none);
    const by = numbers ? a.n - b.n : order(a.shown, b.shown);
    return (sort.down ? -by : by) || order(a.row.summary.name, b.row.summary.name);
  });
  return keyed.map((k) => k.row);
}

// every word somewhere in the row
export function filterRows(rows: TableRow[], query: string, keys: string[], text: (row: TableRow, key: string) => string): TableRow[] {
  const words = folded(query).split(/\s+/).filter(Boolean);
  if (!words.length) return rows;
  return rows.filter((row) => {
    const all = folded([row.summary.name, row.summary.id, ...keys.map((k) => text(row, k))].join("\n"));
    return words.every((w) => all.includes(w));
  });
}
