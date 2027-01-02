// The rows of a ship's "mounts" (core/src/entities/ships.cpp): what hangs at a place, and which is its twin.
import { anglesOf, anglesText, inverse, mirrored, readAngles, rotationOf, standingOn, times, type Angles, type Quat } from "../angles";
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

// The game's places that were taken out: none for a copy, whose places the game does not know
export const goneRows = (rows: Row[], game: Row[] | undefined): Row[] => {
  const there = new Set(rows.map((r) => r.name?.text));
  return (game ?? []).filter((g) => !there.has(g.name?.text));
};
// a place and, with `both`, the one on the other side
const withTwin = (r: Row, rows: Row[], both: boolean) => new Set([r, both ? partnerOf(r, rows) : undefined].map((x) => x?.name?.text));
export function without(rows: Row[], row: Row, both: boolean): Row[] {
  const go = withTwin(row, rows, both);
  return rows.filter((r) => !go.has(r.name?.text));
}
// back in the game's order, so that nothing is left to save
export function broughtBack(rows: Row[], game: Row[], row: Row, both: boolean): Row[] {
  const back = withTwin(row, goneRows(rows, game), both), names = new Set(game.map((g) => g.name?.text));
  return [...game.flatMap((g) => rows.find((r) => r.name?.text === g.name?.text) ?? (back.has(g.name?.text) ? [g] : [])), ...rows.filter((r) => !names.has(r.name?.text))];
}
// a ship flies with one engine at least
export const canGo = (r: Row, rows: Row[], both: boolean) => mountKind(r) !== "engine" || without(rows, r, both).some((x) => mountKind(x) === "engine");

// --- places of one's own (docs/ENTITIES.md, "New places")

export const kOwnPlace = "con_x4kit_";  // Field::own_rows
export const isOwnPlace = (r: Row) => (r.name?.text ?? "").startsWith(kOwnPlace);
export type Point = readonly [number, number, number];

const wordsOf = (r: Row | undefined, column: string) => (r?.[column]?.text ?? "").split(/\s+/).filter(Boolean);
const distance = (r: Row, p: Point) => Math.hypot(at(r, "x") - p[0], at(r, "y") - p[1], at(r, "z") - p[2]);
const nearest = (rows: Row[], p: Point) => rows.reduce<Row | undefined>((a, b) => (!a || distance(b, p) < distance(a, p) ? b : a), undefined);
const alike = (rows: Row[], kind: MountKind, size: string) => rows.filter((r) => mountKind(r) === kind && mountSize(r) === size);

// what is on sale (host model.equipment). A place takes what has all its tags among the place's (docs/formats/xmf.md)
export interface Gear { macro: string; name: string; tags: string }
const needs = (g: Gear) => g.tags.split(/\s+/).filter((w) => w && w !== "component");
export const takes = (tags: string, gear: readonly Gear[]): Gear[] => {
  const has = new Set(tags.split(/\s+/));
  return gear.filter((g) => needs(g).length && needs(g).every((w) => has.has(w)));
};
const gearOf = (kind: MountKind, size: string, gear: readonly Gear[]) => gear.filter((g) => needs(g).includes(kind) && needs(g).includes(size) && !needs(g).includes("mandatory"));  // (one ship's own part, which it may not fly without)
const joined = (kind: MountKind, size: string, gear: readonly Gear[]) => [...new Set([kind, size, ...gear.flatMap(needs)])].join(" ");

const kLauncher = "missile";
export const fittedAsOne = (rows: Row[]) => rows.filter((r) => mountKind(r) === "weapon" && wordsOf(r, "tags").includes(kLauncher));

// what a place can be made to take: each kind of equipment that asks for the same tags, and all of its size together
export interface Offer { tags: string; gear: Gear[] }
// `guns`: all but missile launchers, where both are sold. The ship menu of the game fits every weapon place that takes launchers as
// one (mergecompatibilities in ui/core/lualibs/helper.lua): one choice for all of them, guns too
export function offersFor(kind: MountKind, size: string, gear: readonly Gear[]): { all: Offer | null; guns: Offer | null; each: Offer[] } {
  const of = gearOf(kind, size, gear), found = new Map<string, Offer>();
  for (const g of of) {
    const tags = joined(kind, size, [g]), fit = takes(tags, of);
    found.set(fit.map((x) => x.macro).join(), { tags, gear: fit });
  }
  const guns = kind === "weapon" ? of.filter((g) => !needs(g).includes(kLauncher)) : [];
  return { guns: guns.length && guns.length < of.length ? { tags: joined(kind, size, guns), gear: guns } : null, all: of.length ? { tags: joined(kind, size, of), gear: of } : null, each: [...found.values()] };
}

// The main guns of destroyers and battleships. Nearly each asks for a word of its one ship (arg_destroyer_01), so there are no usual words: a
// new place gets those of all that are sold, and "What fits here" narrows it down
const isMainGun = (kind: MountKind, size: string) => kind === "weapon" && ["large", "extralarge"].includes(size);

// Made for larger ships than this one? By the classes alone (`group`: the ship's, "Large (L)"), and not where the ship has such a
// place, or a larger one, by itself
const kSizes = ["small", "medium", "large", "extralarge"];
export function oversized(kind: MountKind, size: string, rows: Row[], group = ""): boolean {
  const ship = ["XS", "S", "M", "L", "XL"].indexOf(/\((XS|S|M|L|XL)\)/.exec(group)?.[1] ?? "") - 1, at = kSizes.indexOf(size);
  return ship >= -1 && at > ship && !rows.some((r) => !isOwnPlace(r) && mountKind(r) === kind && kSizes.indexOf(mountSize(r)) >= at);
}

// the sizes to choose from: what the ship has already, and what is sold for other ships too
export function sizesFor(kind: MountKind, rows: Row[], gear: readonly Gear[] = []): string[] {
  const usual = { turret: ["medium", "large"], weapon: ["small", "medium"], engine: [], shield: ["medium"] }[kind] as string[];
  return ["small", "medium", "large", "extralarge"].filter((s) => (isMainGun(kind, s) && gearOf(kind, s, gear).length) || (usual.includes(s) && (!gear.length || gearOf(kind, s, gear).length)) || alike(rows, kind, s).length);
}

// The words that say what fits: those of the nearest place of its kind and size, without what is about that place alone.
// Without one, what most ships of the game write there; and where that takes nothing (a mod with equipment of its own),
// whatever takes all that is sold. A weapon place takes launchers only when that is chosen: see offersFor
export function tagsFor(kind: MountKind, size: string, rows: Row[], p: Point, gear: readonly Gear[] = []): string {
  const like = nearest(alike(rows, kind, size).filter((r) => kind !== "weapon" || !wordsOf(r, "tags").includes(kLauncher)), p), offers = offersFor(kind, size, gear), any = offers.guns ?? offers.all;
  if (like && isOwnPlace(like)) return wordsOf(like, "tags").join(" ");
  if (like) return wordsOf(like, "tags").filter((w) => !/^(symmetry|platformcollision$|mandatory$|component$)/.test(w)).join(" ");
  if (isMainGun(kind, size)) return any?.tags ?? [kind, size].join(" ");
  const has = (word: string) => rows.some((r) => wordsOf(r, "tags").includes(word));
  const grouped = rows.some((r) => wordsOf(r, "group").length), family = kind === "weapon" || (has("advanced") && !has("standard")) ? "advanced" : "standard";  // (most weapons on sale are "advanced")
  const hit = size === "medium" && kind !== "engine" ? (grouped ? "hittable" : "unhittable") : "";
  const usual = [kind, size, family, kind === "turret" || kind === "weapon" ? "combat" : "", kind === "turret" && grouped ? "missile" : "", hit].filter(Boolean).join(" ");
  return takes(usual, gear).length ? usual : any?.tags ?? usual;
}

// On large ships turrets, engines and the medium shields beside them come in groups; every one of the game's does. The places
// of one kind in a group are alike and get the same equipment, and a shield in it is the shield of the turrets or engines there
export const needsGroup = (r: Row, rows: Row[]) =>
  rows.some((o) => wordsOf(o, "group").length && !isOwnPlace(o)) && !(mountKind(r) === "weapon" || (mountKind(r) === "shield" && ["large", "extralarge"].includes(mountSize(r))));
export const membersOf = (g: string, rows: Row[], but?: Row): Row[] => (g ? rows.filter((o) => o !== but && wordsOf(o, "group").includes(g)) : []);
// what a place may join: the groups with like places first, then those without one of its kind that it completes (a shield those of
// turrets or engines, these the ones of shields alone), the nearest first in each. No group of the game mixes turrets and engines
export function groupsFor(r: Row, rows: Row[], alikeOnly = false): string[] {
  const p: Point = [at(r, "x"), at(r, "y"), at(r, "z")], key = (o: Row) => wordsOf(o, "tags").filter((w) => w !== "component").sort().join(" "), shield = mountKind(r) === "shield";
  const like = new Map<string, number>(), other = new Map<string, number>();
  for (const g of new Set(rows.filter((o) => o !== r).flatMap((o) => wordsOf(o, "group")))) {
    const all = membersOf(g, rows, r), same = all.filter((o) => mountKind(o) === mountKind(r));
    if (same.length ? !same.every((o) => key(o) === key(r)) : !all.every((o) => (shield ? ["turret", "engine"].includes(mountKind(o)) : mountKind(o) === "shield"))) continue;
    (same.length ? like : other).set(g, Math.min(...(same.length ? same : all).map((o) => distance(o, p))));
  }
  return [like, ...(alikeOnly ? [] : [other])].flatMap((m) => [...m].sort((a, b) => a[1] - b[1]).map(([g]) => g));
}
// the group a new place gets by itself. A shield set down beside places of one's own that have none becomes theirs; else like joins like
function groupOf(r: Row, rows: Row[]): string {
  if (mountKind(r) === "shield") {
    const p: Point = [at(r, "x"), at(r, "y"), at(r, "z")], near = nearest(rows.filter((o) => o !== r && ["turret", "engine"].includes(mountKind(o)) && wordsOf(o, "group").length), p);
    const g = near && isOwnPlace(near) ? wordsOf(near, "group")[0] : "";
    if (g && groupsFor(r, rows).includes(g)) return g;
  }
  return groupsFor(r, rows, true)[0] ?? freshGroup(rows);
}
// a place of one's own made to take other things, and with `both` its twin. Where its group has places that are not like it now, it leaves that
export function taking(rows: Row[], row: Row, tags: string, both: boolean): Row[] {
  const twin = both ? partnerOf(row, rows) : undefined;
  let next = rows;
  for (const r of [row, twin]) {
    if (!r || !isOwnPlace(r)) continue;
    const to = { ...r, tags: textValue(tags) };
    const rest = next.map((x) => (x === r ? to : x));
    const stays = groupsFor(to, rest).includes(wordsOf(to, "group")[0] ?? "");
    const fits = !needsGroup(to, rest) || stays ? to : { ...to, group: textValue(groupOf(to, rest)) };
    next = rest.map((x) => (x === to ? fits : x));
  }
  return next;
}
export function freshGroup(rows: Row[]): string {
  const used = new Set(rows.flatMap((r) => wordsOf(r, "group")));
  for (let i = 1; ; ++i) if (!used.has(`group_x4kit_${String(i).padStart(2, "0")}`)) return `group_x4kit_${String(i).padStart(2, "0")}`;
}
// a place of one's own put into group `g` (empty: one of its own), and with `both` its twin into the one across the ship
export function grouped(rows: Row[], row: Row, g: string, both: boolean): Row[] {
  const twin = both ? partnerOf(row, rows) : undefined, into = (list: Row[], r: Row, name: string) => list.map((x) => (x === r ? { ...x, group: textValue(name) } : x));
  const next = into(rows, row, g || freshGroup(rows));
  if (!twin || !isOwnPlace(twin)) return next;
  if (!g) return into(next, twin, freshGroup(next));
  const may = groupsFor(twin, next), across = membersOf(g, rows, row).filter((r) => r !== twin).map((r) => partnerOf(r, rows)).flatMap((r) => (r ? wordsOf(r, "group") : [g]));
  const to = across.find((x) => may.includes(x));
  return to ? into(next, twin, to) : next;
}

// a place moved or turned, and with `both` its twin on the other side alike
export function placed(rows: Row[], row: Row, to: { at?: Point; turn?: Angles }, both: boolean): Row[] {
  const twin = both ? partnerOf(row, rows) : undefined;
  const put = (r: Row, side: 1 | -1): Row => ({
    ...r,
    ...(to.at ? standing(r, [side * to.at[0], to.at[1], to.at[2]]) : {}),
    ...(to.turn ? { turn: textValue(anglesText(side === 1 ? to.turn : mirrored(to.turn))) } : {}),
  });
  return rows.map((r) => (r === row ? put(r, 1) : r === twin ? put(r, -1) : r));
}

// Several places moved or turned with the one in hand: each about its own middle, by the same angle. With `both` those on
// the ship's other side do it mirrored and every twin goes along
const side = (r: Row) => (Math.abs(at(r, "x")) <= Math.max(0.05, distance(r, [0, 0, 0]) * 0.01) ? 0 : Math.sign(at(r, "x")));
const across = (a: Row, b: Row) => side(a) * side(b) < 0;
function companions(rows: Row[], row: Row, also: ReadonlySet<string>, both: boolean): Set<Row> {
  const found = new Set(rows.filter((r) => also.has(r.name?.text ?? "")));
  if (both) for (const r of [...found]) for (const twin of [partnerOf(r, rows)]) if (twin) found.add(twin);
  found.delete(row);
  if (both) found.delete(partnerOf(row, rows)!);  // (`placed` takes it along)
  return found;
}
export function placedTogether(rows: Row[], row: Row, also: ReadonlySet<string>, to: { at?: Point; turn?: Angles }, both: boolean): Row[] {
  const others = companions(rows, row, also, both), by = to.turn && times(rotationOf(to.turn), inverse(rotationOf(readAngles(row.turn?.text))));
  const step = to.at && (["x", "y", "z"] as const).map((k, i) => to.at![i] - at(row, k));
  const with_ = (r: Row): Row => {
    const other = both && across(r, row), next = { ...r };
    if (step) Object.assign(next, standing(r, [at(r, "x") + (other ? -step[0] : step[0]), at(r, "y") + step[1], at(r, "z") + step[2]]));
    if (by) next.turn = textValue(anglesText(anglesOf(times(other ? [by[0], -by[1], -by[2], by[3]] as Quat : by, rotationOf(readAngles(r.turn?.text))))));
    return next;
  };
  const alone = placed(rows, row, to, both);
  return rows.map((r, i) => (others.has(r) ? with_(r) : alone[i]));
}
// all of them facing as the one in hand does
export function alignedWith(rows: Row[], row: Row, also: ReadonlySet<string>, both: boolean): Row[] {
  const others = companions(rows, row, also, both), turn = readAngles(row.turn?.text), alone = placed(rows, row, { turn }, both);
  return rows.map((r, i) => (others.has(r) ? { ...r, turn: textValue(anglesText(both && across(r, row) ? mirrored(turn) : turn)) } : alone[i]));
}
export const likePlaces = (rows: Row[], row: Row): Row[] => rows.filter((r) => mountKind(r) === mountKind(row) && mountSize(r) === mountSize(row));

// (what did not move keeps the file's own spelling)
const standing = (r: Row, p: Point): Row => Object.fromEntries((["x", "y", "z"] as const).map((k, i) => [k, r[k] && Math.abs(at(r, k) - p[i]) < 0.0005 ? r[k] : metres(p[i])]));
const metres = (v: number) => textValue(String(Math.round(v * 1000) / 1000 || 0));
function made(kind: MountKind, size: string, rows: Row[], p: Point, turn: string, gear: readonly Gear[]): Row {
  const names = new Set(rows.map((r) => r.name?.text.toLowerCase()));
  let i = 1;
  while (names.has(`${kOwnPlace}${kind}_${String(i).padStart(2, "0")}`)) ++i;
  const r: Row = { name: textValue(`${kOwnPlace}${kind}_${String(i).padStart(2, "0")}`), tags: textValue(tagsFor(kind, size, rows, p, gear)), group: textValue(""), x: metres(p[0]), y: metres(p[1]), z: metres(p[2]), turn: textValue(turn) };
  return needsGroup(r, rows) ? { ...r, group: textValue(groupOf(r, rows)) } : r;
}

// How far most models of a kind reach below the point they are fixed at, in metres (medians of the game's 290 turrets and
// weapons): the game's ships have a hollow or a pylon there, a bare hull has not, and the gun would sit inside it.
// The small ships' folding turrets are the ones "unhittable"
function liftOf(kind: MountKind, size: string, tags: string): number {
  if (kind === "turret") return size === "large" ? 0.4 : tags.split(" ").includes("unhittable") ? 2.7 : 0;
  return kind === "weapon" ? (size === "small" ? 0.3 : size === "medium" ? 1.3 : size === "large" ? 7.5 : 0) : 0;
}

// a new place on the hull, and with `both` its twin on the other side, unless it is in the middle
export function placesAt(kind: MountKind, size: string, rows: Row[], spot: { at: Point; normal: Point }, both: boolean, gear: readonly Gear[] = []): Row[] {
  const middle = Math.abs(spot.at[0]) <= Math.max(0.05, Math.hypot(...spot.at) * 0.01);
  // (in the middle it stands straight, unless the surface there faces sideways)
  const normal: Point = middle && Math.abs(spot.normal[0]) < 0.5 ? [0, spot.normal[1], spot.normal[2]] : spot.normal;
  const tags = tagsFor(kind, size, rows, spot.at, gear);
  // (a place for everything on sale holds a mod's guns: how deep those reach, nobody has measured)
  const up = (tags === offersFor(kind, size, gear).all?.tags && !(isMainGun(kind, size) && size === "large") ? 0 : liftOf(kind, size, tags)) / (Math.hypot(...normal) || 1);
  const p: Point = [middle ? 0 : spot.at[0] + normal[0] * up, spot.at[1] + normal[1] * up, spot.at[2] + normal[2] * up];
  const turn = kind === "engine" ? [0, 0, 0] as const : standingOn(normal);  // (an engine pushes to the front, wherever it sits)
  const first = made(kind, size, rows, p, anglesText([...turn]), gear);
  if (!both || middle) return [first];
  return [first, made(kind, size, [...rows, first], [-p[0], p[1], p[2]], anglesText(mirrored(readAngles(first.turn.text))), gear)];
}
