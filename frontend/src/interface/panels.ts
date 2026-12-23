// Panels of the mod's own and the HUD's places (host/interface.cpp "ui.panels", docs/formats/ui.md "Free layout").
// Everything is in pixels of a screen 1080 high and 1920 wide
import { registerSaver } from "../entities/drafts";
import { t } from "../i18n";
import { uiRequest, useAnswer } from "./model";
import { draftNote, startNote, useNote } from "./noteState";

export type PartType = "box" | "text" | "bar" | "picture";
export type Side = "left" | "centre" | "right";
export interface Rect {
  x: number;
  y: number;
  w: number;
  h: number;
}
export interface PanelPart extends Rect {
  id: string;
  type: PartType;
  colour: string;
  opacity: number;
  angle?: number;  // clockwise
  text?: string;
  size?: number;
  align?: Side;
  value?: string;
  faction?: string;
  picture?: string;
  back?: string;
}
export interface Panel {
  id: string;
  title: string;
  flight: boolean;
  foot: boolean;
  menus: boolean;
  side: Side;
  items: PanelPart[];
}
export interface HudPart {
  id: string;
  x: number;
  y: number;
  scale: number;
}
export interface HudPlace extends Rect {
  id: string;
  label: string;
  middle: number;  // the height it grows and shrinks around
}
export interface PanelsAnswer {
  panels: Panel[];
  values: { id: string; label: string; percent: boolean }[];
  hud: { places: HudPlace[]; parts: HudPart[]; stale: boolean; rival: string };
}

export const kHud = "uihud";
export const panelDoc = (id: string) => `uipanel:${id}`;
export const usePanels = () => useAnswer<PanelsAnswer>("ui.panels");

registerSaver("uipanel", (_, changes) => uiRequest("ui.savePanel", { panel: JSON.parse(changes.panel.text) }));
registerSaver(kHud, (_, changes) => uiRequest("ui.saveHud", { parts: JSON.parse(changes.parts.text) }));

export function usePanel(id: string) {
  const { data, error } = usePanels();
  const stored = data?.panels.find((p) => p.id === id);
  const { note, set } = useNote<Panel>(panelDoc(id), "panel", stored, data);
  return { panel: note, stored, data, error, set };
}
export const panelTitle = (id: string, panels: Panel[] | undefined): string =>
  (draftNote<Panel>(panelDoc(id), "panel") ?? panels?.find((p) => p.id === id))?.title || id;

export const samples: Record<string, string> = {
  hull: "87%", shield: "60%", speed: "144 m/s", ship: "Nova Vanguard", target: "Minotaur Raider", target_hull: "45%", target_shield: "20%",
  money: "1 250 000 Cr", name: "Val Selton", sector: "Argon Prime", relation: "+7", time: "12:34:56",
};
export const share = (value: string | undefined): number => (value && samples[value]?.endsWith("%") ? parseInt(samples[value]) : 50);

// --- parts ---------------------------------------------------------------------------------------------------------------

// the game counts a font's size in points: 24 is 32 pixels high (measured in a screenshot of 9.00)
export const fontPixels = (size: number) => (size * 4) / 3;
export const kLine = 1.35;
export const boxOf = (p: PanelPart): Rect => ({ x: p.x, y: p.y, w: p.w, h: p.type === "text" ? Math.round(fontPixels(p.size ?? 18) * kLine) : p.h });

export function bounds(rects: Rect[]): Rect {
  if (!rects.length) return { x: 0, y: 0, w: 0, h: 0 };
  const x = Math.min(...rects.map((r) => r.x)), y = Math.min(...rects.map((r) => r.y));
  return { x, y, w: Math.max(...rects.map((r) => r.x + r.w)) - x, h: Math.max(...rects.map((r) => r.y + r.h)) - y };
}
export const freeId = (items: { id: string }[]) => `i${Math.max(0, ...items.map((i) => Number(/^i(\d+)$/.exec(i.id)?.[1] ?? 0))) + 1}`;

export function newPart(items: PanelPart[], type: PartType): PanelPart {
  const all = bounds(items.map(boxOf));
  // below what is there, or where one sees it at once
  const x = items.length ? all.x + 20 : 760, y = items.length ? Math.min(1000, all.y + all.h + 10) : 400;
  const part: PanelPart = { id: freeId(items), type, x, y, w: 300, h: 20, colour: "#ffffff", opacity: 100 };
  if (type === "box") return { ...part, h: 120, colour: "#081828", opacity: 80 };
  if (type === "bar") return { ...part, h: 14, value: "hull", colour: "#78ffaa", back: "#283c50" };
  if (type === "picture") return { ...part, w: 64, h: 64 };
  return { ...part, size: 18, align: "left", text: t("Text") };
}

// what a new panel starts with, so that nobody stands before an empty screen
export type Start = "ship" | "player" | "empty";
export function startPanel(id: string, title: string, start: Start): void {
  const text = (n: number, x: number, y: number, w: number, more: Partial<PanelPart>): PanelPart => ({ id: `i${n}`, type: "text", x, y, w, h: 20, size: 18, align: "left", colour: "#d2f0ff", opacity: 100, ...more });
  const box = (h: number): PanelPart => ({ id: "i1", type: "box", x: 60, y: 300, w: 420, h, colour: "#081828", opacity: 80 });
  const line: PanelPart = { id: "i2", type: "box", x: 60, y: 300, w: 420, h: 4, colour: "#5ac8ff", opacity: 100 };
  const bar = (n: number, y: number, value: string, colour: string): PanelPart => ({ id: `i${n}`, type: "bar", x: 190, y, w: 270, h: 14, value, colour, back: "#283c50", opacity: 100 });
  const items = start === "empty" ? [] : start === "ship"
    ? [box(190), line, text(3, 80, 314, 380, { size: 24, value: "ship" }), text(4, 80, 366, 100, { text: t("Hull"), size: 16 }), bar(5, 374, "hull", "#78ffaa"),
       text(6, 80, 398, 100, { text: t("Shield"), size: 16 }), bar(7, 406, "shield", "#5ac8ff"), text(8, 80, 438, 380, { value: "speed" })]
    : [box(150), line, text(3, 80, 314, 380, { size: 24, value: "name" }), text(4, 80, 366, 380, { value: "sector" }), text(5, 80, 402, 380, { value: "money", colour: "#ffcd5a" })];
  startNote<Panel>(panelDoc(id), "panel", { id, title, flight: true, foot: false, menus: false, side: "left", items });
}

// --- the screen ------------------------------------------------------------------------------------------------------------

export const screens = [
  { id: "16:9", ratio: 16 / 9 }, { id: "21:9", ratio: 43 / 18 }, { id: "32:9", ratio: 32 / 9 }, { id: "16:10", ratio: 1.6 },
];
export const screenWidth = (id: string) => Math.round(1080 * (screens.find((s) => s.id === id) ?? screens[0]).ratio);
// how far everything moves on a screen `width` wide (in the same pixels), for what keeps to one side
export const shift = (side: Side, width: number) => (side === "left" ? 0 : side === "right" ? width - 1920 : (width - 1920) / 2);

export function hudRect(place: HudPlace, part?: HudPart): Rect {
  const s = part?.scale ?? 1, middle = place.x + place.w / 2;
  return { x: middle - (place.w * s) / 2 + (part?.x ?? 0), y: place.middle - (place.middle - place.y) * s + (part?.y ?? 0), w: place.w * s, h: place.h * s };
}

export interface Guides {
  x?: number;
  y?: number;
}
// moves a rectangle by (dx, dy) and onto an edge or a middle of the others when it comes near one
export function snap(from: Rect, dx: number, dy: number, others: Rect[], width: number, near = 6): { dx: number; dy: number; guides: Guides } {
  const lines = (at: number, size: number) => [at, at + size / 2, at + size];
  const best = (mine: number[], theirs: number[]): { by: number; at: number } | null => {
    let found: { by: number; at: number } | null = null;
    for (const a of mine) for (const b of theirs) if (Math.abs(b - a) <= near && (!found || Math.abs(b - a) < Math.abs(found.by))) found = { by: b - a, at: b };
    return found;
  };
  const x = best(lines(from.x + dx, from.w), [width / 2, ...others.flatMap((o) => lines(o.x, o.w))]);
  const y = best(lines(from.y + dy, from.h), [540, ...others.flatMap((o) => lines(o.y, o.h))]);
  return { dx: dx + (x?.by ?? 0), dy: dy + (y?.by ?? 0), guides: { x: x?.at, y: y?.at } };
}

export type Handle = "n" | "s" | "e" | "w" | "ne" | "nw" | "se" | "sw";
export function resized(from: Rect, handle: Handle, dx: number, dy: number, least = 2): Rect {
  const r = { ...from };
  if (handle.includes("e")) r.w = Math.max(least, from.w + dx);
  if (handle.includes("s")) r.h = Math.max(least, from.h + dy);
  if (handle.includes("w")) r.w = Math.max(least, from.w - dx), r.x = from.x + from.w - r.w;
  if (handle.includes("n")) r.h = Math.max(least, from.h - dy), r.y = from.y + from.h - r.h;
  return r;
}
