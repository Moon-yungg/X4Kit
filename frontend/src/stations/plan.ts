// A station's plan as the designer works with it: modules with their places and the joints they meet at. The rows are those of
// the entity's list "modules" (core/src/entities/gamestarts.cpp); the core numbers them anew on saving (settle_plan).
import { inverse, readAngles, rotate, rotationOf, times, type Quat } from "../angles";
import { textValue, type Row } from "../entities/model";

export type Point = [number, number, number];
export interface Snap { name: string; tags: string; at: Point; turn: Quat }  // +z points outwards
export interface ModuleInfo { class: string; name: string; points: Snap[] }  // host model.snaps
export type Infos = Readonly<Record<string, ModuleInfo | null>>;
export interface Place { at: Point; turn: Quat }

const kMeets = 1;  // metres between two points that count as joined
const number = (r: Row, key: string) => Number(r[key]?.text) || 0;
const same = (a: string | undefined, b: string | undefined) => (a ?? "").toLowerCase() === (b ?? "").toLowerCase();
export const keyOf = (r: Row) => r.index?.text ?? "";
export const macroOf = (r: Row) => (r.macro?.text ?? "").toLowerCase();
export const infoOf = (r: Row, infos: Infos) => infos[macroOf(r)] ?? null;
const add = (a: Point, b: Point): Point => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const less = (a: Point, b: Point): Point => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a: Point, b: Point) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const far = (a: Point, b: Point) => Math.hypot(...less(a, b));

// Turned as the game turns them (core, plan_place): its roll goes the other way than X4Kit shows one (angles.ts)
export function placeOf(r: Row): Place {
  const at: Point = [number(r, "x"), number(r, "y"), number(r, "z")];
  const written = ["yaw", "pitch", "roll"].some((k) => r[k]?.text);
  return { at, turn: written ? rotationOf([number(r, "yaw"), number(r, "pitch"), -number(r, "roll")]) : rotationOf(readAngles(r.turned?.text)) };
}
const written = (v: number, digits: number) => textValue(Math.abs(v) < 0.5 / 10 ** digits ? "" : String(Number(v.toFixed(digits))));
export function withPlace(r: Row, { at, turn }: Place): Row {
  const n = Math.hypot(...turn) || 1, q = turn.map((v) => v / n) as Quat, deg = 180 / Math.PI;
  const front = rotate(q, [0, 0, 1]), up = rotate(q, [0, 1, 0]), right = rotate(q, [1, 0, 0]);
  const steep = Math.abs(front[1]) > 0.999999;  // straight up or down: turn and roll are the same movement
  const yaw = steep ? Math.atan2(-right[2], right[0]) : Math.atan2(front[0], front[2]), roll = steep ? 0 : Math.atan2(right[1], up[1]);
  return { ...r, x: written(at[0], 3), y: written(at[1], 3), z: written(at[2], 3), yaw: written(yaw * deg, 3), pitch: written(Math.asin(Math.max(-1, Math.min(1, front[1]))) * deg, 3),
    roll: written(-roll * deg, 3), turned: textValue("0 0 0") };
}

// a point of a module, where that stands
export const worldOf = (p: Place, s: Snap): Place => ({ at: add(p.at, rotate(p.turn, s.at)), turn: times(p.turn, s.turn) });
// two points dock when both or neither is one of a venture (docs/MODELS.md, "Station plans")
const word = (s: Snap, w: string) => s.tags.split(/\s+/).includes(w);
export const fits = (a: Snap, b: Snap) => word(a, "venture") === word(b, "venture");

export interface Free { module: string; point: Snap; world: Place }
export const markOf = (f: Free) => `${f.module}|${f.point.name}`;
export function meets(a: Place, b: Place): boolean {
  return far(a.at, b.at) < kMeets && dot(rotate(a.turn, [0, 0, 1]), rotate(b.turn, [0, 0, 1])) < -0.99;
}
// the points nothing is docked at: neither by the plan, nor because another module happens to stand there
export function freePoints(rows: readonly Row[], infos: Infos): Free[] {
  const all = rows.flatMap((r) => {
    const place = placeOf(r);
    return (infoOf(r, infos)?.points ?? []).map((point): Free => ({ module: keyOf(r), point, world: worldOf(place, point) }));
  });
  const taken = new Set<string>(), joint = (module: string | undefined, name: string | undefined) => `${module}|${(name ?? "").toLowerCase()}`;
  for (const r of rows) if (r.to?.text) taken.add(joint(keyOf(r), r.connection?.text)).add(joint(r.to.text, r.to_connection?.text));
  // (a cell a metre wide and its neighbours: a large station has a thousand points)
  const cells = new Map<string, Free[]>(), cell = (p: Point, d = [0, 0, 0]) => p.map((v, i) => Math.floor(v / kMeets) + d[i]).join();
  for (const f of all) cells.set(cell(f.world.at), [...(cells.get(cell(f.world.at)) ?? []), f]);
  const near = [-1, 0, 1].flatMap((x) => [-1, 0, 1].flatMap((y) => [-1, 0, 1].map((z) => [x, y, z])));
  return all.filter((f) => !taken.has(joint(f.module, f.point.name))
    && !near.some((d) => cells.get(cell(f.world.at, d))?.some((o) => o.module !== f.module && far(o.world.at, f.world.at) < kMeets)));
}

// where a module stands that docks with its point `own` at `target`, in the four turns about the joint
const kFacing: Quat = [0, 1, 0, 0];
export function docked(own: Snap, target: Place): Place[] {
  return [0, 1, 2, 3].map((k) => {
    const a = (k * Math.PI) / 4, turn = times(times(times(target.turn, kFacing), [0, 0, Math.sin(a), Math.cos(a)]), inverse(own.turn));
    return { turn, at: less(target.at, rotate(turn, own.at)) };
  });
}
// upright before all, then facing as its neighbour does
const uprightness = (p: Place, beside: Quat) => dot(rotate(p.turn, [0, 1, 0]), [0, 1, 0]) * 10 + dot(rotate(p.turn, [0, 0, 1]), rotate(beside, [0, 0, 1]));
const best = (list: Place[], beside: Quat) => list.reduce((a, b) => (uprightness(b, beside) > uprightness(a, beside) + 1e-3 ? b : a));

const kUpright: Quat = [0, 0, 0, 1];
const turnOf = (rows: readonly Row[], key: string) => {
  const r = rows.find((x) => keyOf(x) === key);
  return r ? placeOf(r).turn : kUpright;
};
// `row` with its best point at `target`; null: none of its points fits there. `skip`: the point it has now, another one is wanted
function dockAt(row: Row, target: Free, rows: readonly Row[], infos: Infos, skip = ""): Row | null {
  const points = (infoOf(row, infos)?.points ?? []).filter((p) => fits(p, target.point));
  if (!points.length) return null;
  const beside = turnOf(rows, target.module);
  let own = points[0], place: Place;
  if (skip) {
    own = points[(points.findIndex((p) => same(p.name, skip)) + 1) % points.length];
    place = best(docked(own, target.world), beside);
  } else {
    const all = points.map((p) => ({ p, at: best(docked(p, target.world), beside) }));
    const one = all.reduce((a, b) => (uprightness(b.at, beside) > uprightness(a.at, beside) + 1e-3 ? b : a));
    own = one.p, place = one.at;
  }
  return { ...withPlace(row, place), connection: textValue(own.name.toLowerCase()), to: textValue(target.module), to_connection: textValue(target.point.name.toLowerCase()) };
}

// what hangs at a module, however far, with itself
export function hangingAt(rows: readonly Row[], key: string): Set<string> {
  const out = new Set([key]);
  for (let grew = true; grew;) {
    grew = false;
    for (const r of rows) if (r.to?.text && out.has(r.to.text) && !out.has(keyOf(r))) out.add(keyOf(r)), (grew = true);
  }
  return out;
}
const none = textValue("");
const loose = (r: Row): Row => ({ ...r, connection: none, to: none, to_connection: none });
// The module at another place, what hangs at it goes along; `along`: these and no others
export function movedTo(rows: readonly Row[], key: string, to: Place, along: ReadonlySet<string> = hangingAt(rows, key)): Row[] {
  const row = rows.find((r) => keyOf(r) === key);
  if (!row) return [...rows];
  const was = placeOf(row), back = inverse(was.turn);
  return rows.map((r) => {
    if (r === row) return withPlace(r, to);
    if (!along.has(keyOf(r))) return r;
    const p = placeOf(r);
    return withPlace(r, { at: add(to.at, rotate(to.turn, rotate(back, less(p.at, was.at)))), turn: times(to.turn, times(back, p.turn)) });
  });
}
// what was moved by hand is docked no more where a joint between it and the others came apart
function parted(rows: Row[], moved: ReadonlySet<string>, infos: Infos): Row[] {
  const holds = (row: Row) => {
    const at = rows.find((r) => keyOf(r) === row.to.text);
    if (!at) return true;
    const a = infoOf(row, infos)?.points.find((p) => same(p.name, row.connection?.text)), b = infoOf(at, infos)?.points.find((p) => same(p.name, row.to_connection?.text));
    return !!a && !!b && meets(worldOf(placeOf(row), a), worldOf(placeOf(at), b));
  };
  return rows.map((r) => (crosses(r, moved) && !holds(r) ? loose(r) : r));
}
const crosses = (r: Row, keys: ReadonlySet<string>) => !!r.to?.text && keys.has(keyOf(r)) !== keys.has(r.to.text);
// Moved by hand; with `reach` it docks where one of its free points came that near to one of another module that it faces;
// one it would have to turn about for has to be nearer.
// `group`: these modules go together and leave behind what else hangs at them; any of them may dock
const kTurned = 80;  // metres
export function movedByHand(rows: readonly Row[], key: string, to: Place, infos: Infos, reach = 0, group?: ReadonlySet<string>): Row[] {
  const along = group ?? hangingAt(rows, key), next = parted(movedTo(rows, key, to, along), along, infos);
  if (!reach || !next.some((r) => keyOf(r) === key) || next.some((r) => crosses(r, along))) return next;
  const free = freePoints(next, infos), others = free.filter((f) => !along.has(f.module));
  let least = reach, found: { own: Free; at: Free } | null = null;
  for (const own of free) {
    if (group ? !group.has(own.module) : own.module !== key) continue;
    for (const at of others) {
      const d = far(own.world.at, at.world.at);
      const facing = dot(rotate(own.world.turn, [0, 0, 1]), rotate(at.world.turn, [0, 0, 1])) < -0.7;
      if (d < least && (facing || d < kTurned) && fits(own.point, at.point)) least = d, found = { own, at };
    }
  }
  if (!found) return next;
  const { own, at } = found, turn = turnOf(next, own.module), alike = (p: Place) => Math.abs(p.turn.reduce((n, v, i) => n + v * turn[i], 0));
  const place = docked(own.point, at.world).reduce((a, b) => (alike(b) > alike(a) + 1e-6 ? b : a));
  return rootedAt(movedTo(next, own.module, place, along), along, own.module).map((r) => (keyOf(r) === own.module ? { ...r, connection: textValue(own.point.name.toLowerCase()), to: textValue(at.module), to_connection: textValue(at.point.name.toLowerCase()) } : r));
}

// A module hangs at one other: for `key` to dock anew, the joints from it up through its group are told from the other side
function rootedAt(rows: readonly Row[], group: ReadonlySet<string>, key: string): Row[] {
  const by = new Map(rows.map((r) => [keyOf(r), r])), out = new Map<string, Row>();
  let row = by.get(key);
  if (!row?.to?.text || !group.has(row.to.text)) return [...rows];
  out.set(key, loose(row));
  while (row?.to?.text && group.has(row.to.text) && by.has(row.to.text)) {
    const up: Row = by.get(row.to.text)!;
    if (out.has(keyOf(up))) break;
    out.set(keyOf(up), { ...up, connection: row.to_connection, to: textValue(keyOf(row)), to_connection: row.connection });
    row = up;
  }
  return rows.map((r) => out.get(keyOf(r)) ?? r);
}

const nextKey = (rows: readonly Row[]) => String(rows.reduce((n, r) => Math.max(n, Number(keyOf(r)) || 0), 0) + 1);
export function added(rows: readonly Row[], macro: string, name: string, target: Free | null, infos: Infos): Row[] {
  const fresh: Row = { index: textValue(nextKey(rows)), macro: textValue(macro.toLowerCase(), name), connection: none, to: none, to_connection: none, x: none, y: none, z: none, yaw: none, pitch: none, roll: none, turned: textValue("0 0 0") };
  const row = target ? dockAt(fresh, target, rows, infos) : fresh;
  return row ? [...rows, row] : [...rows];
}
// only this one: what hung at it stays where it is, free to dock elsewhere
export const withoutAll = (rows: readonly Row[], keys: Iterable<string>): Row[] => [...keys].reduce(without, [...rows]);
export const without = (rows: readonly Row[], key: string): Row[] => rows.filter((r) => keyOf(r) !== key).map((r) => (r.to?.text === key ? loose(r) : r));

const replaced = (rows: readonly Row[], key: string, row: Row | null): Row[] => {
  if (!row) return [...rows];
  return movedTo(rows, key, placeOf(row)).map((r) => (keyOf(r) === key ? { ...r, connection: row.connection, to: row.to, to_connection: row.to_connection } : r));
};
export const dockedElsewhere = (rows: readonly Row[], key: string, target: Free, infos: Infos): Row[] => {
  const row = rows.find((r) => keyOf(r) === key);
  return row ? replaced(rows, key, dockAt(row, target, rows, infos)) : [...rows];
};
// where a docked module hangs, as a point to dock at
function targetOf(rows: readonly Row[], row: Row, infos: Infos): Free | null {
  const at = rows.find((r) => keyOf(r) === row.to?.text), point = at && infoOf(at, infos)?.points.find((p) => same(p.name, row.to_connection?.text));
  return at && point ? { module: keyOf(at), point, world: worldOf(placeOf(at), point) } : null;
}
// docked with its next point that is free or its own
export function otherSide(rows: readonly Row[], key: string, infos: Infos): Row[] {
  const row = rows.find((r) => keyOf(r) === key), target = row && targetOf(rows, row, infos);
  if (!row || !target) return [...rows];
  const used = new Set(rows.filter((r) => r.to?.text === key).map((r) => (r.to_connection?.text ?? "").toLowerCase()));
  const info = infoOf(row, infos)!, open = { ...infos, [macroOf(row)]: { ...info, points: info.points.filter((p) => !used.has(p.name.toLowerCase())) } };
  return replaced(rows, key, dockAt(row, target, rows, open, row.connection?.text));
}
// a group a quarter about the vertical through its middle
export function groupTurned(rows: readonly Row[], key: string, group: ReadonlySet<string>, infos: Infos): Row[] {
  const places = rows.filter((r) => group.has(keyOf(r))).map(placeOf), row = rows.find((r) => keyOf(r) === key);
  if (!row) return [...rows];
  const middle = places.map((p) => p.at).reduce(add).map((v) => v / places.length) as Point, place = placeOf(row), quarter: Quat = [0, Math.SQRT1_2, 0, Math.SQRT1_2];
  return movedByHand(rows, key, { at: add(middle, rotate(quarter, less(place.at, middle))), turn: times(quarter, place.turn) }, infos, 0, group);
}
// a quarter about its joint, or about the vertical when it stands by itself
export function quarterTurned(rows: readonly Row[], key: string, infos: Infos): Row[] {
  const row = rows.find((r) => keyOf(r) === key);
  if (!row) return [...rows];
  const place = placeOf(row), target = targetOf(rows, row, infos), quarter = Math.SQRT1_2;
  if (!target) return movedTo(rows, key, { at: place.at, turn: times([0, quarter, 0, quarter], place.turn) });
  const [x, y, z] = rotate(target.world.turn, [0, 0, 1]), turn: Quat = [x * quarter, y * quarter, z * quarter, quarter], pivot = target.world.at;
  return movedTo(rows, key, { at: add(pivot, rotate(turn, less(place.at, pivot))), turn: times(turn, place.turn) });
}

// --- a module with what hangs at it, once more ---

export const section = (rows: readonly Row[], key: string, group?: ReadonlySet<string>) => {
  const along = group ?? hangingAt(rows, key), root = rows.find((r) => keyOf(r) === key);
  return root ? [root, ...rows.filter((r) => r !== root && along.has(keyOf(r)))] : [];
};
// the points of a module that nothing of its own section hangs at
export function openPoints(rows: readonly Row[], key: string, infos: Infos): Snap[] {
  const row = rows.find((r) => keyOf(r) === key), used = new Set(rows.filter((r) => r.to?.text === key).map((r) => (r.to_connection?.text ?? "").toLowerCase()));
  return (row ? infoOf(row, infos)?.points ?? [] : []).filter((p) => !used.has(p.name.toLowerCase()));
}
// a group as it is copied: by its module `key`
export const groupFrom = (rows: readonly Row[], key: string, group?: ReadonlySet<string>) => section(group ? rootedAt(rows, group, key) : rows, key, group);
// docked at `target`, by the same point as the original where that fits; `group`: these modules and no others
export function copied(rows: readonly Row[], key: string, target: Free, infos: Infos, group?: ReadonlySet<string>): Row[] {
  const from = groupFrom(rows, key, group), root = from[0];
  if (!root) return [...rows];
  const open = openPoints(from, key, infos), usual = open.filter((p) => same(p.name, root.connection?.text) && fits(p, target.point));
  const info = infoOf(root, infos)!, at = dockAt(root, target, rows, { ...infos, [macroOf(root)]: { ...info, points: usual.length ? usual : open } });
  if (!at) return [...rows];
  const first = Number(nextKey(rows)), keys = new Map(from.map((r, i) => [keyOf(r), textValue(String(first + i))]));
  const was = placeOf(root), to = placeOf(at), back = inverse(was.turn);
  return [...rows, ...from.map((r) => {
    if (r === root) return { ...at, index: keys.get(key)! };
    const p = placeOf(r), turn = times(to.turn, times(back, p.turn)), inside = keys.get(r.to?.text ?? "");
    return { ...withPlace(inside ? r : loose(r), { at: add(to.at, rotate(to.turn, rotate(back, less(p.at, was.at)))), turn }), index: keys.get(keyOf(r))!, to: inside ?? none };
  })];
}

// These modules once more, beside them where nothing else is; joints among them stay
const kBeside = 100;  // metres between the docking points of the two
const kWide = 500;    // at least from one to the other: a tower has its points one above the other
export function duplicated(rows: readonly Row[], group: ReadonlySet<string>, infos: Infos): Row[] {
  const from = rows.filter((r) => group.has(keyOf(r)));
  if (!from.length) return [...rows];
  const around = (list: readonly Row[]) => {
    const all = list.flatMap((r) => [placeOf(r).at, ...(infoOf(r, infos)?.points ?? []).map((p) => worldOf(placeOf(r), p).at)]);
    return [0, 1, 2].map((k) => all.reduce(([a, b], p) => [Math.min(a, p[k]), Math.max(b, p[k])], [Infinity, -Infinity]));
  };
  const own = around(from), others = rows.filter((r) => !group.has(keyOf(r))).map((r) => around([r]));
  const ways = [[0, 1], [0, -1], [2, 1], [2, -1], [1, 1], [1, -1]].map(([k, side]) => [0, 1, 2].map((i) => (i === k ? side * Math.max(kWide, own[k][1] - own[k][0] + kBeside) : 0)) as Point);
  const open = (d: Point) => !others.some((o) => o.every(([a, b], k) => a < own[k][1] + d[k] + kBeside / 2 && b > own[k][0] + d[k] - kBeside / 2));
  const by = ways.find(open) ?? ways[0], first = Number(nextKey(rows)), keys = new Map(from.map((r, i) => [keyOf(r), textValue(String(first + i))]));
  return [...rows, ...from.map((r) => {
    const p = placeOf(r), inside = keys.get(r.to?.text ?? "");
    return { ...withPlace(inside ? r : loose(r), { at: add(p.at, by), turn: p.turn }), index: keys.get(keyOf(r))!, to: inside ?? none };
  })];
}

const kAxes: Record<"x" | "y" | "z", Point> = { x: [1, 0, 0], y: [0, 1, 0], z: [0, 0, 1] };
const reflected = (v: Point, n: Point): Point => {
  const d = 2 * dot(v, n);
  return [v[0] - d * n[0], v[1] - d * n[1], v[2] - d * n[2]];
};
// A model cannot be turned inside out: it stands as the one of its own mirrorings that its points take best
function ownMirror(points: readonly Snap[]): Point {
  const kept = (n: Point) => points.filter((p) => {
    const at = reflected(p.at, n), out = reflected(rotate(p.turn, [0, 0, 1]), n);
    return points.some((o) => far(o.at, at) < kMeets && dot(rotate(o.turn, [0, 0, 1]), out) > 0.99);
  }).length;
  return (["x", "z", "y"] as const).map((k) => ({ n: kAxes[k], kept: kept(kAxes[k]) })).reduce((a, b) => (b.kept > a.kept ? b : a)).n;
}
// The section once more on the other side: "x" left and right, "z" ahead and astern, of the module it docks at, or of the
// others' middle. null: it lies in the middle itself, or something is docked there already
export function mirrored(rows: readonly Row[], key: string, axis: "x" | "z", infos: Infos, group?: ReadonlySet<string>): Row[] | null {
  const outer = group && rows.find((r) => group.has(keyOf(r)) && crosses(r, group)), from = section(rows, outer ? keyOf(outer) : key, group), root = from[0];
  if (!root) return null;
  const others = rows.filter((r) => !from.includes(r)), at = others.find((r) => keyOf(r) === root.to?.text);
  if (!others.length) return null;
  const middle = others.map((r) => placeOf(r).at).reduce(add).map((v) => v / others.length) as Point;
  const about: Place = at ? placeOf(at) : { at: middle, turn: kUpright }, n = rotate(about.turn, kAxes[axis]) as Point;
  const first = Number(nextKey(rows)), keys = new Map(from.map((r, i) => [keyOf(r), String(first + i)]));
  const made = from.map((r): Row => {
    const p = placeOf(r), m = rotate(p.turn, ownMirror(infoOf(r, infos)?.points ?? [])) as Point;
    // (two mirrorings one after the other are a turn: the product of their normals)
    const turn: Quat = [n[1] * m[2] - n[2] * m[1], n[2] * m[0] - n[0] * m[2], n[0] * m[1] - n[1] * m[0], -dot(n, m)];
    return { ...loose(withPlace(r, { at: add(about.at, reflected(less(p.at, about.at), n)), turn: times(turn, p.turn) })), index: textValue(keys.get(keyOf(r))!) };
  });
  const free = new Set(freePoints(rows, infos).map(markOf));
  const joined = made.map((r, i) => {
    const was = from[i];
    if (!was.to?.text) return r;
    const inside = keys.get(was.to.text), beside = inside ? made.find((x) => keyOf(x) === inside) : others.find((x) => keyOf(x) === was.to.text);
    if (!beside) return r;
    for (const own of infoOf(r, infos)?.points ?? [])
      for (const other of infoOf(beside, infos)?.points ?? []) {
        if (!fits(own, other) || !meets(worldOf(placeOf(r), own), worldOf(placeOf(beside), other))) continue;
        if (!inside && !free.has(`${keyOf(beside)}|${other.name}`)) continue;  // (something docks there: it stands by itself)
        return { ...r, connection: textValue(own.name.toLowerCase()), to: textValue(keyOf(beside)), to_connection: textValue(other.name.toLowerCase()) };
      }
    return r;
  });
  return [...rows, ...joined];
}
