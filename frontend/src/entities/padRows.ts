// The rows of a ship's "pads" (core/src/entities/ships.cpp): where other ships land on it.
import { anglesText, inverse, readAngles, rotate, rotationOf, times, type Quat } from "../angles";
import type { Flight } from "../flightLines";
import type { Space } from "../clearance";
import { partnerOf, type Point } from "./mountRows";
import { textValue, type Row, type Value } from "./model";

export const kOwnPad = "con_x4kitpad_";  // Field::own_rows
export const isOwnPad = (r: Row) => (r.name?.text ?? "").startsWith(kOwnPad);
export type PadSize = "s" | "m";
export const padSizes: PadSize[] = ["s", "m"];
export const padMacro = (r: Row) => (r.macro?.text ?? "").toLowerCase();

// what can lie there (host model.pads), the one most ships have first
export interface Pad {
  macro: string;
  ship: string;
  shipMacro: string;  // for its picture
  ships: number;
  own: boolean;  // of an import in this or another mod, called `title`
  title: string;
  bare: boolean;  // it has no shaft: a platform of its own
  seen: boolean;  // false: nothing of it is drawn, the ship's own hull has the opening
  paths: Point[][];  // the ways in and out it has itself, in flying order
  groups: string[];  // of the bays each path is for; then those without one, where it can be added
  joint: { at: Point; turn: Quat };  // where that is fixed to a ship, in its own model
  bays: { size: string; at: Point; from: Point; leave: Point; points: boolean; group: string; turn: Quat; across: boolean }[];  // from, leave: seen from `at`; points: it has both; turn: how it stands in the pad; across: ships stand crosswise in it
}
export const baysOf = (p: Pad | undefined, size: PadSize) => p?.bays.filter((b) => b.size.split(/\s+/).includes(`dock_${size}`)).length ?? 0;
export const padAt = (r: Row, pads: readonly Pad[]) => pads.find((p) => p.macro.toLowerCase() === padMacro(r));
export const hasSize = (rows: Row[], size: PadSize, pads: readonly Pad[]) => rows.some((r) => baysOf(padAt(r, pads), size) > 0);
// those for ships of that size alone first, few bays before many
export function padsFor(size: PadSize, pads: readonly Pad[]): Pad[] {
  const others = (p: Pad) => p.bays.length - baysOf(p, size);
  return pads.filter((p) => baysOf(p, size)).sort((a, b) => Number(others(a) > 0) - Number(others(b) > 0) || a.bays.length - b.bays.length || b.ships - a.ships);
}

// how many ships a new hangar takes: about what the game's ships with one pad have
export const kNewHangar: Record<PadSize, string> = { s: "10", m: "4" };

// The space each bay needs, from the size of the game's (docs/formats/docking.md); above it the height a ship of that size comes in at
export function spacesOf(p: Pad | undefined): Space[] {
  return (p?.bays ?? []).map((b) => (b.size.includes("dock_m") ? { half: [57.5, 92.5] as const, height: 60 } : { half: [20, 22.5] as const, height: 20 })).map((s, i) => {
    const { at, across } = p!.bays[i];
    return { height: s.height, half: across ? [s.half[1], s.half[0]] as const : s.half, at: [at[0], at[2]] as const };
  });
}

const metres = (v: number) => textValue(String(Math.round(v * 1000) / 1000 || 0));
const kAbove = 1;  // metres over the spot, or the hull shines through the floor
// How deep a bay's shaft reaches below its floor. Large ships have it inside the hull; a fighter would sit in the shaft, so there the
// whole bay stands on the ship
const shaftOf = (p: Pad | undefined) => (baysOf(p, "m") ? 116 : 31);
const halfWidth = (p: Pad | undefined) => Math.max(0, ...spacesOf(p).map((s) => Math.abs(s.at[0]) + s.half[0]));

// A new pad on the hull, level as the game's are, and with `both` its twin on the other side: one in the middle where two would
// lie on each other. The places are in the model all variants of the hull share, so the ship is in their names
export function padsAt(ship: string, macro: string, rows: Row[], at: Point, both: boolean, pads: readonly Pad[] = [], small = false): Row[] {
  const pad = pads.find((p) => p.macro === macro), above = small && pad?.seen !== false && !pad?.bare ? shaftOf(pad) : kAbove;
  const middle = Math.abs(at[0]) <= Math.max(0.05, Math.hypot(...at) * 0.01) || (both && Math.abs(at[0]) < halfWidth(pad));
  const made: Row[] = [], start = kOwnPad + ship.toLowerCase().replace(/[^a-z0-9_]/g, "_") + "_";
  for (const x of middle ? [0] : both ? [at[0], -at[0]] : [at[0]]) {
    const names = new Set([...rows, ...made].map((r) => r.name?.text.toLowerCase()));
    let i = 1;
    while (names.has(start + String(i).padStart(2, "0"))) ++i;
    made.push({ name: textValue(start + String(i).padStart(2, "0")), macro: textValue(macro), x: metres(x), y: metres(at[1] + above), z: metres(at[2]), turn: textValue(anglesText([0, 0, 0])) });
  }
  return made;
}

// --- how ships come and go

// What can be taken hold of on a pad: a landing place itself, its two points, and the points of a path, one path for each group of places
export type PointKey = `bay${number}` | `line${number}` | `leave${number}` | `path${number}.${number}`;
export const pointName = (pad: string, key: PointKey) => `${pad}#${key}`;
export const pointAt = (name: string): [string, PointKey] | null => (name.includes("#") ? (name.split("#") as [string, PointKey]) : null);
export function keyParts(key: PointKey): { kind: "bay" | "line" | "leave" | "path"; n: number; i: number } {
  const [, kind, n, i] = /^([a-z]+)(\d+)(?:\.(\d+))?$/.exec(key)!;
  return { kind: kind as "bay", n: Number(n), i: Number(i ?? 0) };
}

const kShort = 1000;
const tidy = (p: Point): Point => p.map((v) => Math.round(v * kShort) / kShort || 0) as unknown as Point;
const textOf = (p: Point) => tidy(p).join(" ");
const pathText = (path: Point[]) => path.map(textOf).join(", ");
const readPoint = (s: string): Point => s.trim().split(/\s+/).map(Number) as unknown as Point;

export const canPoint = (p: Pad | undefined): p is Pad => !!p?.bays.some((b) => b.points);
export const slotOf = (p: Pad, bay: number) => p.groups.indexOf(p.bays[bay]?.group ?? "");  // of its path
export interface Ways { bays: { line: Point; leave: Point }[]; paths: Point[][] }  // points of a place seen from it, a path (one for each of Pad.groups) from the pad
// The cells hold an entry for each place or path with ";" between them, empty: as the pad has it (EntityStore::PadPoints)
const entry = (r: Row, key: string, i: number) => r[key]?.text.split(";")[i]?.trim() ?? "";
export function waysOf(r: Row, p: Pad): Ways {
  const point = (key: string, i: number, was: Point) => (entry(r, key, i) ? readPoint(entry(r, key, i)) : was);
  return {
    bays: p.bays.map((b, i) => ({ line: point("line", i, b.from), leave: point("leave", i, b.leave) })),
    paths: p.groups.map((_, i) => (entry(r, "path", i) ? entry(r, "path", i).split(",").map(readPoint) : (p.paths[i] ?? []))),
  };
}
export const wayKeys = ["line", "leave", "path"] as const;
export function cellsOf(w: Ways, p: Pad): Record<(typeof wayKeys)[number], Value> {
  const cell = (now: string[], was: string[]) => textValue(now.map((s, i) => (s === was[i] ? "" : s)).join("; ").replace(/[; ]+$/, ""));
  return {
    line: cell(w.bays.map((b) => textOf(b.line)), p.bays.map((b) => textOf(b.from))),
    leave: cell(w.bays.map((b) => textOf(b.leave)), p.bays.map((b) => textOf(b.leave))),
    path: cell(w.paths.map(pathText), p.groups.map((_, i) => pathText(p.paths[i] ?? []))),
  };
}
export const hasOwnWays = (r: Row) => wayKeys.some((k) => r[k]?.text);
export const forAll = (r: Row) => r.whole?.text === "1";

const plus = (a: Point, b: Point): Point => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const less = (a: Point, b: Point): Point => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const place = (r: Row): Point => [Number(r.x?.text) || 0, Number(r.y?.text) || 0, Number(r.z?.text) || 0];
const turnOf = (r: Row) => rotationOf(readAngles(r.turn?.text));
const onShip = (r: Row, p: Point) => plus(place(r), rotate(turnOf(r), p));
const inModel = (p: Pad, q: Point) => plus(p.joint.at, rotate(p.joint.turn, q));

// what is to be seen of a pad's points: its places, and of the chosen one the points in flying order; `at` as `to` puts it
export interface Spot { key: PointKey; at: Point; label?: string }
const kDown = "\u2193", kUp = "\u2191";
export function spotsOf(p: Pad, w: Ways, bay: number, to: (q: Point) => Point): Spot[] {
  const b = p.bays[bay], own = w.bays[bay], slot = b ? slotOf(p, bay) : -1;
  return [
    ...(p.bays.length > 1 ? p.bays.flatMap((x, i): Spot[] => (x.points && i !== bay ? [{ key: `bay${i}`, at: to(x.at) }] : [])) : []),
    ...(b?.points ? [{ key: `line${bay}`, at: to(plus(b.at, own.line)), label: kDown } as Spot, { key: `leave${bay}`, at: to(plus(b.at, own.leave)), label: kUp } as Spot] : []),
    ...(w.paths[slot] ?? []).map((q, i): Spot => ({ key: `path${slot}.${i}`, at: to(q), label: String(i + 1) })),
  ];
}
export const spotsOn = (r: Row, p: Pad, bay: number) => spotsOf(p, waysOf(r, p), bay, (q) => onShip(r, q));
export const spotsIn = (p: Pad, w: Ways, bay: number) => spotsOf(p, w, bay, (q) => inModel(p, q));

// One of them put somewhere else, seen from the pad. `all`: the same point of every place goes as far, each the way it stands
export function movedTo(w: Ways, p: Pad, key: PointKey, local: Point, all: boolean): Ways {
  const { kind, n, i } = keyParts(key);
  if (kind === "path") return { ...w, paths: w.paths.map((path, k) => (k === n ? path.map((x, m) => (m === i ? local : x)) : path)) };
  if (kind === "bay") return w;
  const from = p.bays[n], to = less(local, from.at), by = less(to, w.bays[n][kind]);
  return { ...w, bays: w.bays.map((b, k) => (k === n ? { ...b, [kind]: to } : all && p.bays[k].points ? { ...b, [kind]: plus(b[kind], rotate(times(p.bays[k].turn, inverse(from.turn)), by)) } : b)) };
}
export const movedPoint = (r: Row, p: Pad, key: PointKey, at: Point, all: boolean) => movedTo(waysOf(r, p), p, key, rotate(inverse(turnOf(r)), less(at, place(r))), all);
export const movedInModel = (w: Ways, p: Pad, key: PointKey, at: Point, all: boolean) => movedTo(w, p, key, rotate(inverse(p.joint.turn), less(at, p.joint.at)), all);

// a path begins with a point on either side of the approach point, far enough out to come and go; a new point lies halfway to the next one, after the last one
// as far on again
export function withPath(w: Ways, p: Pad, bay: number): Ways {
  const { line } = w.bays[bay], at = plus(p.bays[bay].at, line), far = Math.max(100, 2 * Math.hypot(...line)), ahead = Math.abs(line[2]) <= Math.hypot(line[0], line[1]);
  const beside = (d: number): Point => (ahead ? [at[0], at[1], at[2] + d] : [at[0] + d, at[1], at[2]]);
  return withPathOf(w, slotOf(p, bay), [beside(-far), beside(far)]);
}
export const withPathOf = (w: Ways, slot: number, path: Point[]): Ways => ({ ...w, paths: w.paths.map((x, k) => (k === slot ? path : x)) });
export function pointAdded(path: Point[], after: number): Point[] {
  const a = path[after], b = path[after + 1], before = path[after - 1] ?? [0, 0, 0];
  const made: Point = b ? [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2] : [2 * a[0] - before[0], 2 * a[1] - before[1], 2 * a[2] - before[2]];
  return [...path.slice(0, after + 1), made, ...path.slice(after + 1)];
}
export const pointRemoved = (path: Point[], i: number): Point[] => (path.length <= 2 ? [] : path.filter((_, k) => k !== i));

// the points on the other side of a ship: those of a place go to the one across, what the pad has itself stays
function mirroredWays(w: Ways, p: Pad): Ways {
  const other = ([x, y, z]: Point): Point => [-x, y, z];
  const across = (i: number) => {
    const [x, y, z] = other(p.bays[i].at), k = p.bays.findIndex((b) => Math.hypot(b.at[0] - x, b.at[1] - y, b.at[2] - z) < 0.5);
    return k < 0 ? i : k;
  };
  const out = waysOf({}, p);
  w.bays.forEach((b, i) => {
    const to = out.bays[across(i)], was = p.bays[i];
    if (textOf(b.line) !== textOf(was.from)) to.line = other(b.line);
    if (textOf(b.leave) !== textOf(was.leave)) to.leave = other(b.leave);
  });
  w.paths.forEach((path, k) => {
    const bay = p.bays.findIndex((_, i) => slotOf(p, i) === k);
    if (pathText(path) !== pathText(p.paths[k] ?? [])) out.paths[bay < 0 ? k : slotOf(p, across(bay))] = path.map(other);
  });
  return out;
}

// Other ways for a pad; with `both` its twin gets them mirrored. For all ships with the pad they stand in the pad itself, so all of
// this ship's are alike then
export function withWays(rows: Row[], row: Row, pad: Pad, w: Ways | null, whole: boolean, both: boolean): Row[] {
  const cells = (ways: Ways | null) => {
    const own = ways ? cellsOf(ways, pad) : { line: textValue(""), leave: textValue(""), path: textValue("") };
    return { ...own, whole: textValue(whole && hasOwnWays(own) ? "1" : "") };
  };
  const twin = both ? partnerOf(row, rows) : undefined, alike = (r: Row) => padMacro(r) === padMacro(row);
  return rows.map((r) => (r === row ? { ...r, ...cells(w) } : (whole || forAll(row)) && alike(r) && (whole || forAll(r)) ? { ...r, ...cells(w) } : r === twin && alike(r) ? { ...r, ...cells(w && mirroredWays(w, pad)) } : r));
}

// what the 3D view draws of a pad: all its ways when it is chosen; the outline of one that has no shape, and of the landing place in hand
export const flightsOf = (r: Row, p: Pad, chosen: boolean, bay = -1) => flights(p, (q) => onShip(r, q), !p.seen, chosen, waysOf(r, p), bay);
// the same in the pad's own model
export const flightsIn = (p: Pad, w = waysOf({}, p), bay = -1) => flights(p, (q) => inModel(p, q), true, true, w, bay);
function flights(p: Pad, to: (q: Point) => Point, stands: boolean, chosen: boolean, w: Ways, bay: number): Flight[] {
  const out: Flight[] = [];
  for (const [i, s] of spacesOf(p).entries()) {
    const held = p.bays.length > 1 && i === bay;
    if (!stands && !held) continue;
    const y = p.bays[i].at[1], [x, z] = s.at, [a, b] = s.half;
    out.push({ kind: held ? "chosen" : "pad", points: [[x - a, y, z - b], [x + a, y, z - b], [x + a, y, z + b], [x - a, y, z + b], [x - a, y, z - b]].map(([u, v, k]) => to([u, v, k])) });
  }
  if (!chosen) return out;
  p.bays.forEach((b, i) => {
    if (!b.points) return;
    out.push({ kind: "arrival", points: [to(plus(b.at, w.bays[i].line)), to(b.at)] });
    out.push({ kind: "departure", points: [to(b.at), to(plus(b.at, w.bays[i].leave))] });
  });
  for (const path of w.paths) if (path.length > 1) out.push({ kind: "path", points: path.map(to) });
  return out;
}

// another look for a pad of one's own, and with `both` for its twin
export function lookOf(rows: Row[], row: Row, macro: string, both: boolean): Row[] {
  const twin = both ? partnerOf(row, rows) : undefined;
  return rows.map((r) => (r === row || (r === twin && isOwnPad(r)) ? { ...r, macro: textValue(macro), line: textValue(""), leave: textValue(""), path: textValue(""), whole: textValue("") } : r));
}
