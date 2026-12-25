// The rows of a ship's "motions" (core/src/entities/ships.cpp, ship_motion.h): a movement and a part of it each. How long it
// takes belongs to the movement, how far it goes to the part.
import { textValue, type Row, type Value } from "./model";

export type Three = [number, number, number];
export interface Movement {
  id: string;
  loop: boolean;
  there: number;
  back: number | null;
  parts: { name: string; row: Row }[];
}

const nameOf = (r: Row) => r.name?.text ?? "";
const kShift = ["x", "y", "z"] as const;

export const three = (text = ""): Three => {
  const v = text.trim().split(/\s+/).map(Number);
  return v.length === 3 && v.every(Number.isFinite) ? (v as Three) : [0, 0, 0];
};
export const shiftOf = (r: Row): Three => kShift.map((k) => Number(r[k]?.text) || 0) as Three;
const write = (v: number, digits: number) => String(Number(v.toFixed(digits)) || 0);

export function movements(value: Value | undefined): Movement[] {
  const out = new Map<string, Movement>();
  for (const row of value?.rows ?? []) {
    const name = nameOf(row), cut = name.indexOf("/"), id = name.slice(0, cut);
    if (cut < 1) continue;
    const m = out.get(id) ?? { id, loop: row.loop?.text === "1", there: Number(row.there?.text) || 0, back: row.back?.text ? Number(row.back.text) : null, parts: [] };
    m.parts.push({ name: name.slice(cut + 1), row });
    out.set(id, m);
  }
  return [...out.values()];
}

const changeRows = (value: Value, which: (name: string) => boolean, change: (r: Row) => Row): Value =>
  ({ ...value, rows: (value.rows ?? []).map((r) => (which(nameOf(r)) ? change(r) : r)) });

export const withSeconds = (value: Value, id: string, key: "there" | "back", seconds: number) =>
  changeRows(value, (n) => n.startsWith(`${id}/`), (r) => ({ ...r, [key]: textValue(write(seconds, 2)) }));
export const withShift = (value: Value, id: string, part: string, v: Three) =>
  changeRows(value, (n) => n === `${id}/${part}`, (r) => ({ ...r, ...Object.fromEntries(kShift.map((k, i) => [k, textValue(write(v[i], 3))])) }));
export const withTurn = (value: Value, id: string, part: string, v: Three) =>
  changeRows(value, (n) => n === `${id}/${part}`, (r) => ({ ...r, turn: textValue(v.map((x) => write(x, 2)).join(" ")) }));

const kCells = ["there", "back", "turn", ...kShift] as const;
export const differs = (r: Row, game: Row | undefined) => !!game && kCells.some((k) => (r[k]?.text ?? "") !== (game[k]?.text ?? ""));
export const gameRow = (game: Value | undefined, r: Row) => game?.rows?.find((g) => nameOf(g) === nameOf(r));
// a movement as the game has it; `part`: only how far that one goes
export const asGame = (value: Value, game: Value | undefined, id: string, part?: string) =>
  changeRows(value, (n) => (part === undefined ? n.startsWith(`${id}/`) : n === `${id}/${part}`), (r) => {
    const g = gameRow(game, r);
    return !g ? r : part === undefined ? g : { ...g, there: r.there, back: r.back };
  });
