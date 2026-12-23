// The game's interface as the host describes it (host/interface.cpp, docs/formats/ui.md): colours, pictures, own menus
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";

interface Refusal {
  error?: { text: string; args: string[] };
}
// a request whose refusals come as a sentence of the catalogs
export async function uiRequest<T>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  const answer = await request<T | Refusal>(method, { lang: gameLanguage(), ...params });
  const refused = answer && typeof answer === "object" && !Array.isArray(answer) ? (answer as Refusal).error : undefined;
  if (refused) throw new Error(t(refused.text, ...refused.args));
  return answer as T;
}

export interface Picture {
  name: string;
  width: number;
  height: number;
  state: "" | "changed" | "added";
}

export type RowType = "heading" | "text" | "value" | "picture" | "space" | "button";
export interface Effect {
  type: "credits" | "item" | "relation" | "message";
  target?: string;
  amount?: number;
  text?: string;
}
export interface MenuRow {
  id: string;
  type: RowType;
  text?: string;
  colour?: string;
  picture?: string;
  size?: number;
  value?: string;
  faction?: string;
  action?: string;
  target?: string;
  cost?: number;
  once?: boolean;
  effects?: Effect[];
}
export interface Menu {
  id: string;
  title: string;
  picture: string;
  width: number;
  bar: boolean;
  rows: MenuRow[];
  event?: string;  // what mission scripts see as the menu's name
}
export interface Menus {
  menus: Menu[];
  pages: { id: string; label: string }[];
}

// an answer of the host, read again after every load of the game (which a save causes)
export function useAnswer<T>(method: string): { data: T | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ data: T | null; error: string }>({ data: null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    uiRequest<T>(method).then((data) => live && setState({ data, error: "" }), (e: Error) => live && setState((s) => ({ ...s, error: e.message })));
    return () => {
      live = false;
    };
  }, [method, generation, ready]);
  return state;
}
export const useMenus = () => useAnswer<Menus>("ui.menus");

export const menuDoc = (id: string) => `uimenu:${id}`;

// an id the host takes, made of a title ("Schwarzer Markt" -> "schwarzer_markt"), free among `taken`
export function idFor(title: string, taken: string[]): string {
  const plain = title.toLowerCase().replace(/\u00E4/g, "ae").replace(/\u00F6/g, "oe").replace(/\u00FC/g, "ue").replace(/\u00DF/g, "ss").normalize("NFD").replace(/[^a-z0-9]+/g, "_");
  const base = plain.replace(/^[^a-z]+|_+$/g, "").slice(0, 30) || "menu";
  let id = base;
  for (let n = 2; taken.includes(id); n++) id = `${base}_${n}`;
  return id;
}
export function newRow(rows: MenuRow[], type: RowType): MenuRow {
  // (never an id again: "only once" is remembered in savegames by it)
  const last = Math.max(0, ...rows.map((r) => Number(/^r(\d+)$/.exec(r.id)?.[1] ?? 0)));
  const row: MenuRow = { id: `r${last + 1}`, type };
  if (type === "picture") row.size = 64;
  if (type === "space") row.size = 12;
  if (type === "value") row.value = "money";
  if (type === "button") row.action = "close";
  return row;
}

export interface Rgb {
  r: number;
  g: number;
  b: number;
}
export const toHex = ({ r, g, b }: Rgb) => "#" + [r, g, b].map((n) => Math.max(0, Math.min(255, Math.round(n))).toString(16).padStart(2, "0")).join("");
export function fromHex(hex: string): Rgb {
  const n = parseInt(hex.slice(1), 16);
  return { r: (n >> 16) & 255, g: (n >> 8) & 255, b: n & 255 };
}
