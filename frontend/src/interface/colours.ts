// The interface's colours with the unsaved edits: what each place shows now (entity kinds uiplace and colour)
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { draftOf, entityDoc, forgetSaved, justSaved, kUiColours, setTableField, useDraftVersion } from "../entities/drafts";
import { textValue } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";

export interface Colour {
  r: number;
  g: number;
  b: number;
  a: number;     // 0 .. 255
  glow: number;  // 0 .. 1
}
const parts = ["r", "g", "b", "a", "glow"] as const;
type Part = (typeof parts)[number];

interface Row {
  id: string;
  groupName: string;
  changed: boolean;
  added: boolean;
  saved: Record<string, string>;
}
interface Loaded {
  places: Map<string, Row>;
  palette: Map<string, Row>;
}
interface Answer {
  fields: string[];
  rows: { summary: { id: string; groupName?: string; modified?: boolean; added?: boolean }; values: (null | string | { text: string })[] }[];
}

const read = async (kind: string, fields: string[]) => {
  const a = await request<Answer>("entity.table", { kind, fields, lang: gameLanguage() });
  const rows = new Map<string, Row>();
  for (const { summary: s, values } of a.rows) {
    forgetSaved(entityDoc(kind, s.id));  // (the game answers with it now)
    const saved = Object.fromEntries(values.map((v, i) => [a.fields[i], v === null ? "" : typeof v === "string" ? v : v.text]));
    rows.set(s.id, { id: s.id, groupName: s.groupName ?? "", changed: !!s.modified, added: !!s.added, saved });
  }
  return rows;
};

const now = (kind: string, row: Row, key: string) => {
  const doc = entityDoc(kind, row.id);
  return (draftOf(doc).changes[key] ?? justSaved(doc)?.[key])?.text ?? row.saved[key] ?? "";
};
const number = (text: string, fallback: number) => (text !== "" && Number.isFinite(Number(text)) ? Number(text) : fallback);

export function useColours() {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const version = useDraftVersion();
  const [state, setState] = useState<{ data: Loaded | null; error: string }>({ data: null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    Promise.all([read("uiplace", ["colour"]), read("colour", [...parts])]).then(
      ([places, palette]) => live && setState({ data: { places, palette }, error: "" }),
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return useMemo(() => {
    const data = state.data;
    const shownBy = new Map<string, string[]>();
    const refs = new Map<string, string>();
    for (const p of data?.places.values() ?? []) {
      const ref = now("uiplace", p, "colour");
      refs.set(p.id, ref);
      shownBy.set(ref, [...(shownBy.get(ref) ?? []), p.id]);
    }
    const colour = (id: string): Colour | null => {
      const row = data?.palette.get(id);
      return row ? { r: number(now("colour", row, "r"), 0), g: number(now("colour", row, "g"), 0), b: number(now("colour", row, "b"), 0), a: number(now("colour", row, "a"), 255), glow: number(now("colour", row, "glow"), 0) } : null;
    };
    return {
      ready: !!data, error: state.error, places: data?.places, palette: data?.palette, colour,
      ref: (place: string) => refs.get(place) ?? "",
      of: (place: string) => colour(refs.get(place) ?? ""),
      usedBy: (id: string) => shownBy.get(id) ?? [],
    };
  }, [state, version]);  // eslint-disable-line react-hooks/exhaustive-deps
}
export type Colours = ReturnType<typeof useColours>;

// dragging in the colour picker is one undo step
let last = { doc: "", at: 0 };
export function setColour(row: Row, next: Partial<Colour>): void {
  const doc = entityDoc("colour", row.id);
  const join = last.doc === doc && Date.now() - last.at < 700;
  last = { doc, at: Date.now() };
  const fields = (Object.keys(next) as Part[]).map((key) => {
    // a part the game leaves out stays out while it is the usual one
    const usual = key === "a" ? "255" : key === "glow" ? "0" : "";
    const text = String(key === "glow" ? Math.round(next[key]! * 100) / 100 : Math.round(next[key]!));
    const saved = justSaved(doc)?.[key]?.text ?? row.saved[key] ?? "";
    return { key, value: textValue(saved === "" && text === usual ? "" : text), saved: textValue(saved) };
  });
  setTableField(kUiColours, doc, fields, join);
}
export function setPlace(row: Row, colour: string): void {
  const doc = entityDoc("uiplace", row.id);
  last = { doc: "", at: 0 };
  setTableField(kUiColours, doc, [{ key: "colour", value: textValue(colour), saved: justSaved(doc)?.colour ?? textValue(row.saved.colour ?? "") }]);
}

export const css = (c: Colour | null, alpha = 1) => (c ? `rgba(${c.r}, ${c.g}, ${c.b}, ${(c.a / 255) * alpha})` : "transparent");
