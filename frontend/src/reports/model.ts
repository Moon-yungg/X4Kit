// The reports of the host (x4/report.h, docs/REPORTS.md): what a table holds, and what the page works out of it
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { folded } from "../folded";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { plainText } from "../ui/GameText";

export interface Column {
  key: string;
  label: string;
  type: "text" | "link" | "number" | "percent";
  unit?: string;
  help?: string;
  compared?: boolean;  // its cells say what is usual in their group
}
export interface Cell { text?: string; number?: number; usual?: number; kind?: string; id?: string; labels?: string[] }
export interface Row { id: string; group?: string[]; mine?: boolean; cells: Cell[] }
export interface Report { id: string; columns: Column[]; rows: Row[]; galaxy?: string; galaxies?: { macro: string; starts: number }[]; notes: string[] }

export interface ReportPage { id: string; label: string; text: string; glyph: number }
export const reportPages: ReportPage[] = [
  { id: "check", label: "Mod check", text: "What does not work or is missing, and mods that get in each other's way", glyph: Glyph.CheckMark },
  { id: "balance", label: "Balance", text: "Ships and equipment beside those of the same class", glyph: Glyph.Compare },
  { id: "economy", label: "Costs and profit", text: "What wares cost over their whole chain and what they bring", glyph: Glyph.Money },
  { id: "factions", label: "Factions at a glance", text: "Sectors, stations, ships, friends and enemies", glyph: Glyph.Flag },
  { id: "universe", label: "Sectors at a glance", text: "Resources, and how far it is to a shipyard or trading station", glyph: Glyph.Planet },
  { id: "versions", label: "Game versions", text: "What an update of the game changed, and whether your mod touches it", glyph: Glyph.History },
];
export const reportDoc = (id: string) => (id === "check" ? "check" : `report:${id}`);

export function useReport(id: string, galaxy = ""): { report: Report | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ report: Report | null; error: string }>({ report: null, error: "" });
  useEffect(() => {
    if (!ready || !id) return;
    let live = true;
    request<Report>("report.get", { id, galaxy, lang: gameLanguage() }).then(
      (report) => live && setState({ report, error: "" }),
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [id, galaxy, generation, ready]);
  return { report: state.report?.id === id ? state.report : null, error: state.error };
}

export const groupName = (r: Row) => (r.group ?? []).filter(Boolean).map((g) => t(g)).join(", ");
export const cellText = (c: Cell) => (c.labels ? c.labels.map((l) => t(l)).join("; ") : plainText(c.text ?? ""));

// how far a value is from what is usual, in percent; null where there is nothing to say
export const difference = (c: Cell): number | null => (c.number === undefined || !c.usual ? null : (c.number / c.usual - 1) * 100);

export interface Sort { column: number; down: boolean }
// what is empty stands last, whichever way it is sorted
export function sortRows(rows: Row[], sort: Sort): Row[] {
  const turn = sort.down ? -1 : 1;
  return [...rows].sort((a, b) => {
    const x = a.cells[sort.column], y = b.cells[sort.column];
    const n = x.number !== undefined || y.number !== undefined;
    const none = (c: Cell) => (n ? c.number === undefined : !cellText(c));
    if (none(x) || none(y)) return Number(none(x)) - Number(none(y));
    return turn * (n ? x.number! - y.number! : cellText(x).localeCompare(cellText(y))) || (a.id < b.id ? -1 : 1);
  });
}
export function filterRows(rows: Row[], query: string, mine: boolean, group: string): Row[] {
  const words = folded(query).split(/\s+/).filter(Boolean);
  return rows.filter((r) => {
    if ((mine && !r.mine) || (group && groupName(r) !== group)) return false;
    if (!words.length) return true;
    const text = folded(`${r.id} ${groupName(r)} ${r.cells.map(cellText).join(" ")}`);
    return words.every((w) => text.includes(w));
  });
}

// a number as short as it stays true: 4,712,900 or 0.45
export const shortNumber = (n: number) => n.toLocaleString(document.documentElement.lang || undefined, { maximumFractionDigits: Math.abs(n) >= 100 ? 0 : Math.abs(n) >= 10 ? 1 : 2 });
export const signedPercent = (p: number) => `${p > 0 ? "+" : ""}${shortNumber(Math.round(p))} %`;

// --- the chart: marks for an axis, and where a value stands on it. Over a wide range by powers of ten
export interface Axis { log: boolean; low: number; high: number; marks: number[] }
export function axisOf(values: number[]): Axis {
  const some = values.filter((v) => Number.isFinite(v));
  if (!some.length) return { log: false, low: 0, high: 1, marks: [0, 1] };
  const low = Math.min(...some), high = Math.max(...some);
  if (low > 0 && high / low > 50) {
    const from = Math.floor(Math.log10(low)), to = Math.ceil(Math.log10(high));
    return { log: true, low: 10 ** from, high: 10 ** to, marks: Array.from({ length: to - from + 1 }, (_, i) => 10 ** (from + i)) };
  }
  const span = Math.max(high - Math.min(0, low), Number.EPSILON), rough = span / 4, power = 10 ** Math.floor(Math.log10(rough));
  const step = [1, 2, 2.5, 5, 10].map((s) => s * power).find((s) => s >= rough)!;
  const first = Math.floor(Math.min(0, low) / step), last = Math.max(first + 1, Math.ceil(high / step - 1e-9));
  return { log: false, low: first * step, high: last * step, marks: Array.from({ length: last - first + 1 }, (_, i) => (first + i) * step) };
}
export const placeOn = (a: Axis, v: number) => (a.log ? Math.log(v / a.low) / Math.log(a.high / a.low) : (v - a.low) / (a.high - a.low));

// --- two clusters in one place
export interface ClashSide { connection: string; macro: string; name: string; owner: string; mod: string; nth: number; removable: boolean }
export interface Clash { a: ClashSide; b: ClashSide; same: boolean }
