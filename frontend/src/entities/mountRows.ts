// The rows of a ship's "mounts" (core/src/entities/ships.cpp): what hangs at a place, and which is its twin.
import { anglesText, mirrored, readAngles, standingOn, type Angles } from "../angles";
import { textValue, type Row } from "./model";

export type MountKind = "turret" | "weapon" | "engine" | "shield";

export function mountKind(r: Row): MountKind | "" {
  const tags = (r.tags?.text ?? "").split(/\s+/);
  return (["turret", "weapon", "engine", "shield"] as const).find((k) => tags.includes(k)) ?? "";
}

export function mountSize(r: Row): string {
  const tags = (r.tags?.text ?? "").split(/\s+/);
  return ["small", "medium", "large", "extralarge"].find((s) => tags.includes(s)) ?? "";
}

const at = (r: Row, axis: string) => Number(r[axis]?.text) || 0;

// the place of the same kind at the mirrored spot on the ship's other side
export function partnerOf(r: Row, rows: Row[]): Row | undefined {
  const x = at(r, "x"), y = at(r, "y"), z = at(r, "z");
  const near = Math.max(0.05, Math.hypot(x, y, z) * 0.01);
  if (Math.abs(x) <= near) return undefined;  // in the middle
  let best: Row | undefined, least = near;
  for (const o of rows) {
    if (o === r || mountKind(o) !== mountKind(r)) continue;
    const d = Math.hypot(at(o, "x") + x, at(o, "y") - y, at(o, "z") - z);
    if (d <= least) best = o, least = d;
  }
  return best;
}

// --- places of one's own (docs/ENTITIES.md, "New places")

export const kOwnPlace = "con_x4kit_";  // Field::own_rows
export const isOwnPlace = (r: Row) => (r.name?.text ?? "").startsWith(kOwnPlace);
export type Point = readonly [number, number, number];

const wordsOf = (r: Row | undefined, column: string) => (r?.[column]?.text ?? "").split(/\s+/).filter(Boolean);
const distance = (r: Row, p: Point) => Math.hypot(at(r, "x") - p[0], at(r, "y") - p[1], at(r, "z") - p[2]);
const nearest = (rows: Row[], p: Point) => rows.reduce<Row | undefined>((a, b) => (!a || distance(b, p) < distance(a, p) ? b : a), undefined);
const alike = (rows: Row[], kind: MountKind, size: string) => rows.filter((r) => mountKind(r) === kind && mountSize(r) === size);

// the sizes to choose from: what the ship has already, and what is sold for many ships (a weapon of size L fits one
// ship's own places only)
export function sizesFor(kind: MountKind, rows: Row[]): string[] {
  const usual = { turret: ["medium", "large"], weapon: ["small", "medium"], engine: [], shield: ["medium"] }[kind] as string[];
  return ["small", "medium", "large", "extralarge"].filter((s) => usual.includes(s) || alike(rows, kind, s).length);
}

// The words that say what fits: those of the nearest place of its kind and size, without what is about that place alone.
// Without one, what most ships of the game write there
export function tagsFor(kind: MountKind, size: string, rows: Row[], p: Point): string {
  const like = nearest(alike(rows, kind, size), p);
  if (like) return wordsOf(like, "tags").filter((w) => !/^(symmetry|platformcollision$|mandatory$)/.test(w)).join(" ");
  const has = (word: string) => rows.some((r) => wordsOf(r, "tags").includes(word));
  const grouped = rows.some((r) => wordsOf(r, "group").length), family = kind === "weapon" || (has("advanced") && !has("standard")) ? "advanced" : "standard";  // (most weapons on sale are "advanced")
  const hit = size === "medium" && kind !== "engine" ? (grouped ? "hittable" : "unhittable") : "";
  return [kind, size, family, kind === "turret" || kind === "weapon" ? "combat" : "", kind === "turret" && grouped ? "missile" : "", kind === "weapon" ? "missile" : "", hit].filter(Boolean).join(" ");
}

// On large ships turrets, engines and the shields beside them come in groups that are fitted together; every one of the
// game's does. One group holds only like places. What a place may join, the nearest first
export const needsGroup = (r: Row, rows: Row[]) =>
  rows.some((o) => wordsOf(o, "group").length && !isOwnPlace(o)) && !(mountKind(r) === "weapon" || (mountKind(r) === "shield" && ["large", "extralarge"].includes(mountSize(r))));
export function groupsFor(r: Row, rows: Row[]): string[] {
  const p: Point = [at(r, "x"), at(r, "y"), at(r, "z")], key = (o: Row) => wordsOf(o, "tags").sort().join(" "), found = new Map<string, number>();
  for (const g of new Set(rows.filter((o) => o !== r).flatMap((o) => wordsOf(o, "group")))) {
    const same = rows.filter((o) => o !== r && wordsOf(o, "group").includes(g) && mountKind(o) === mountKind(r));
    if (same.length && same.every((o) => key(o) === key(r))) found.set(g, Math.min(...same.map((o) => distance(o, p))));
  }
  return [...found].sort((a, b) => a[1] - b[1]).map(([g]) => g);
}
export function freshGroup(rows: Row[]): string {
  const used = new Set(rows.flatMap((r) => wordsOf(r, "group")));
  for (let i = 1; ; ++i) if (!used.has(`group_x4kit_${String(i).padStart(2, "0")}`)) return `group_x4kit_${String(i).padStart(2, "0")}`;
}

// a place moved or turned, and with `both` its twin on the other side alike. The game's own places only turn
export function placed(rows: Row[], row: Row, to: { at?: Point; turn?: Angles }, both: boolean): Row[] {
  const twin = both ? partnerOf(row, rows) : undefined;
  const put = (r: Row, side: 1 | -1): Row => ({
    ...r,
    ...(to.at && isOwnPlace(r) ? { x: metres(side * to.at[0]), y: metres(to.at[1]), z: metres(to.at[2]) } : {}),
    ...(to.turn ? { turn: textValue(anglesText(side === 1 ? to.turn : mirrored(to.turn))) } : {}),
  });
  return rows.map((r) => (r === row ? put(r, 1) : r === twin ? put(r, -1) : r));
}

const metres = (v: number) => textValue(String(Math.round(v * 1000) / 1000 || 0));
function made(kind: MountKind, size: string, rows: Row[], p: Point, turn: string): Row {
  const names = new Set(rows.map((r) => r.name?.text.toLowerCase()));
  let i = 1;
  while (names.has(`${kOwnPlace}${kind}_${String(i).padStart(2, "0")}`)) ++i;
  const r: Row = { name: textValue(`${kOwnPlace}${kind}_${String(i).padStart(2, "0")}`), tags: textValue(tagsFor(kind, size, rows, p)), group: textValue(""), x: metres(p[0]), y: metres(p[1]), z: metres(p[2]), turn: textValue(turn) };
  return needsGroup(r, rows) ? { ...r, group: textValue(groupsFor(r, rows)[0] ?? freshGroup(rows)) } : r;
}

// How far most models of a kind reach below the point they are fixed at, in metres (medians of the game's 290 turrets and
// weapons): the game's ships have a hollow or a pylon there, a bare hull has not, and the gun would sit inside it.
// The small ships' folding turrets are the ones "unhittable"
function liftOf(kind: MountKind, size: string, tags: string): number {
  if (kind === "turret") return size === "large" ? 0.4 : tags.split(" ").includes("unhittable") ? 2.7 : 0;
  return kind === "weapon" ? (size === "small" ? 0.3 : size === "medium" ? 1.3 : 0) : 0;
}

// a new place on the hull, and with `both` its twin on the other side, unless it is in the middle
export function placesAt(kind: MountKind, size: string, rows: Row[], spot: { at: Point; normal: Point }, both: boolean): Row[] {
  const middle = Math.abs(spot.at[0]) <= Math.max(0.05, Math.hypot(...spot.at) * 0.01);
  // (in the middle it stands straight, unless the surface there faces sideways)
  const normal: Point = middle && Math.abs(spot.normal[0]) < 0.5 ? [0, spot.normal[1], spot.normal[2]] : spot.normal;
  const up = liftOf(kind, size, tagsFor(kind, size, rows, spot.at)) / (Math.hypot(...normal) || 1);
  const p: Point = [middle ? 0 : spot.at[0] + normal[0] * up, spot.at[1] + normal[1] * up, spot.at[2] + normal[2] * up];
  const turn = kind === "engine" ? [0, 0, 0] as const : standingOn(normal);  // (an engine pushes to the front, wherever it sits)
  const first = made(kind, size, rows, p, anglesText([...turn]));
  if (!both || middle) return [first];
  return [first, made(kind, size, [...rows, first], [-p[0], p[1], p[2]], anglesText(mirrored(readAngles(first.turn.text))))];
}
