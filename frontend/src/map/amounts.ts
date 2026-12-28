// What a sector holds of each resource, as numbers on the galaxy map: how much, how fast it is mined, and when it comes back
import { formatDecimal } from "../ui/numbers";
import type { Sector } from "./SectorSide";

export type Shown = "" | "holds" | "factor" | "respawn";
export interface Held { ware: string; areas: number; holds: number; factor: [number, number]; respawn: [number, number]; bare: boolean }  // from, to

// the game's wares in this order, a mod's after them: each keeps its place and colour
const known = ["ore", "silicon", "ice", "nividium", "hydrogen", "helium", "methane", "rawscrap", "rawkhaakscrap"];
export const wareOrder = (a: string, b: string) => (known.indexOf(a) + 1 || 99) - (known.indexOf(b) + 1 || 99) || a.localeCompare(b);
export const wareColour = (ware: string) => `var(--ware-${known.includes(ware) ? ware : "other"})`;

export function heldIn(s: Pick<Sector, "resources" | "bare">): Held[] {
  const out = new Map<string, Held>();
  const wide = (r: [number, number], n: number): [number, number] => [Math.min(r[0], n), Math.max(r[1], n)];
  for (const r of s.resources) {
    if (!r.holds || r.amount < 1) continue;
    const h = out.get(r.ware) ?? { ware: r.ware, areas: 0, holds: 0, factor: [r.factor, r.factor], respawn: [r.respawn, r.respawn], bare: !!s.bare?.includes(r.ware) };
    out.set(r.ware, { ...h, areas: h.areas + r.amount, holds: h.holds + r.amount * r.holds, factor: wide(h.factor, r.factor), respawn: wide(h.respawn, r.respawn) });
  }
  return [...out.values()].sort((a, b) => wareOrder(a.ware, b.ware));
}

// "500", "200k", "3.2M": three digits at most, read at a glance
export function shortAmount(n: number, language?: string): string {
  const [by, unit] = n >= 999_500 ? [1e6, "M"] : n >= 1000 ? [1e3, "k"] : [1, ""];
  const v = n / by;
  return formatDecimal(v >= 10 ? Math.round(v) : Math.round(v * 10) / 10, undefined, language) + unit;
}
const range = ([a, b]: [number, number], show: (n: number) => string) => (a === b ? show(a) : `${show(a)}\u2013${show(b)}`);
export function shownText(h: Held, what: Shown, language?: string): string {
  if (what === "holds") return shortAmount(h.holds, language);
  if (what === "factor") return `\u00d7${range(h.factor, (n) => formatDecimal(n, undefined, language))}`;
  return h.respawn[0] < 0 ? "\u2013" : `${range(h.respawn, (n) => formatDecimal(n, undefined, language))}\u2032`;
}

// Where the numbers go in a sector's hexagon, in screen pixels from its middle: with names when there is room, else side by side,
// else smaller, else only a dot for each. `from`: where they may begin (below the sector's name)
export interface Pill { i: number; x: number; y: number; w: number }
export interface Laid { how: "names" | "numbers" | "dots"; font: number; pills: Pill[] }
export function layOut(texts: string[], names: string[], radius: number, from: number | null): Laid | null {
  const half = radius * 0.866 - 3;  // (the hexagon's lower edge)
  const widthAt = (y: number) => 2 * (radius - Math.abs(y) / 1.732) - 8;
  const pillWidth = (text: string, font: number) => text.length * font * 0.62 + font * 0.8;
  const rowsOf = (widths: number[], row: number, gap: number): Pill[] | null => {
    // around the middle, or lower where the name needs the room
    for (let start = 0, tries = 0; tries < 8; tries++) {
      const pills: Pill[] = [];
      let y = start + row / 2, line: number[] = [], wide = 0;
      const flush = () => {
        let x = -wide / 2;
        for (const i of line) pills.push({ i, x, y, w: widths[i] }), (x += widths[i] + gap);
        line = [], wide = 0, y += row;
      };
      let fits = true;
      widths.forEach((w, i) => {
        if (line.length && wide + gap + w > widthAt(Math.abs(y) + row / 2)) flush();
        if (w > widthAt(Math.abs(y) + row / 2)) fits = false;
        wide += (line.length ? gap : 0) + w;
        line.push(i);
      });
      flush();
      {
        const next = Math.max(from ?? -half, -(y - row / 2 - start) / 2);
        if (Math.abs(next - start) < 0.5) return fits && y - row / 2 <= half ? pills : null;
        start = next;
      }
    }
    return null;
  };
  if (!texts.length) return null;
  // a list with names, its left edges in line
  const font = 11, row = 17, number = Math.max(...texts.map((t) => pillWidth(t, font))), wide = number + 5 + Math.max(...names.map((n) => n.length * 6.2)), top = Math.max(from ?? -radius, (-row * texts.length) / 2);
  if (top + row * texts.length <= half && wide <= widthAt(Math.max(Math.abs(top), top + row * texts.length)))
    return { how: "names", font, pills: texts.map((_, i) => ({ i, x: -wide / 2, y: top + row * (i + 0.5), w: number })) };
  for (const f of [11, 9]) {
    const pills = rowsOf(texts.map((t) => pillWidth(t, f)), f + 5, 3);
    if (pills) return { how: "numbers", font: f, pills };
  }
  const dots = rowsOf(texts.map(() => 5), 6, 2);
  return dots && { how: "dots", font: 0, pills: dots };
}
