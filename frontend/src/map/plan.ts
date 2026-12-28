import type { Row, Value } from "../entities/model";
import { sameWay, type WayPoint } from "./course";
import type { LookChoices } from "./looks";

// What the view of a sector from above counts with: metres from the sector's middle, x to the east and z to the north
export interface PlanField { id: string; region: string; wares: string[]; x: number; y: number; z: number; radius: number; way: WayPoint[]; own: boolean; round: boolean; was?: Place; shape?: { way: WayPoint[]; radius: number } }
// (way: of a belt, else empty; round: its size can be changed; was, shape: the game's, where the mod has it otherwise)
export interface PlanSpot { kind: "gate" | "highway" | "station"; id: string; name: string; owner: string; x: number; y: number; z: number; own: boolean; linked?: boolean; to?: string; accelerator?: boolean; yaw?: number; wasYaw?: number; model?: string; chosen?: boolean; away?: boolean; was?: Place }
// (to: the sector it leads to; accelerator: gates between the clusters of one star system are; chosen: its model is, whatever it leads to;
// away: a superhighway has two ends in a sector, and ships leave at this one)
export interface GateModel { macro: string; label: string; accelerator: boolean }
export interface Plan {
  fields: PlanField[];
  gone: PlanField[];  // of the game, taken out by the mod
  spots: PlanSpot[];
  ready: { region: string; wares: string[]; radius: number }[];
  designs: { station: string; owner: string; type: string }[];
  planets: { part: string; name: string }[];  // of the cluster
  cluster: string;
  clusterName: string;
  loose: number;  // stations the game finds a place for
  bounds: { x: number; z: number; wide: number; deep: number };  // 0: the resources may lie anywhere
  reach: number;
  automatic: boolean;   // X4Kit placed some of the fields, and still minds them
  canPlace: boolean;    // it can (since 9.00)
  beside: { macro: string; x: number; z: number }[];  // sectors of the same cluster, this one too, and where they lie in it
  inSystem: string[];  // of the other clusters in its star system
  models: GateModel[];
  everywhere: string[];  // wares that need no field
}
export interface Extent { x: number; z: number; across: number }
export interface Place { x: number; y: number; z: number }

// What the page changes of a plan, as the host takes it (map.h, arrange_sector). A draft holds it as text, "" for nothing
export type Kind = "field" | "gate" | "highway" | "station";
export interface Added extends Place { key: string; kind: Kind; what: string }
export interface Made { wares?: string[]; radius?: number; way?: WayPoint[] }  // what a field is to hold, and nothing else; its size; its course
export interface Changes { moved: Record<string, Place>; added: Added[]; gone: string[]; made: Record<string, Made>; to: Record<string, string>; model: Record<string, string>; turned: Record<string, number>; look: LookChoices }
// (to: the sector a gate or superhighway leads to from now on; model: of a gate, "": as its target asks for;
// turned: where a gate's front looks, degrees, 0 north, 90 east; look: what stands on a highway)
export function parseChanges(text: string): Changes {
  return { moved: {}, added: [], gone: [], made: {}, to: {}, model: {}, turned: {}, look: {}, ...(text ? (JSON.parse(text) as Partial<Changes>) : {}) };
}
export const writeChanges = (c: Changes) => ([c.moved, c.made, c.to, c.model, c.turned, c.look].some((o) => Object.keys(o).length) || c.added.length || c.gone.length ? JSON.stringify(c) : "");

// one thing of the view that can be moved
export interface Item extends Place { key: string; kind: Kind; field?: PlanField; spot?: PlanSpot; what?: string; to?: string; model?: string; yaw?: number }  // (model: a chosen one; yaw: of a gate)
const fieldItem = (f: PlanField): Item => ({ key: `field:${f.id}`, kind: "field", field: f, x: f.x, y: f.y, z: f.z });
const stands = (p: Plan): Item[] => [
  ...p.fields.map(fieldItem),
  ...p.spots.map((s): Item => ({ key: `${s.kind}:${s.id}`, kind: s.kind, spot: s, x: s.x, y: s.y, z: s.z })),
];
const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();
export const among = (list: string[], id: string) => list.some((x) => same(x, id));
// a gate that is not saved yet becomes what the sector it leads to asks for
export const isAccelerator = (plan: Plan, i: Item) => {
  if (i.kind !== "gate") return false;
  const model = i.model && plan.models.find((m) => same(m.macro, i.model!));
  if (model) return model.accelerator;
  return i.spot && same(i.to ?? "", i.spot.to ?? "") && !!i.model === !!i.spot.chosen ? !!i.spot.accelerator : among(plan.inSystem, i.to ?? "");
};
export const inCluster = (plan: Plan, sector: string) => plan.beside.some((b) => same(b.macro, sector));
// no other connection can lead there: the sector itself, or where one leads already
export const leadsTo = (items: Item[], self: string) => {
  const taken = [self, ...items.filter((i) => i.kind === "gate" || i.kind === "highway").map((i) => i.to ?? "")];
  return (sector: string) => among(taken, sector);
};
// both ends of a superhighway in this sector go together
const together = (plan: Plan, key: string): string[] => {
  const spot = key.startsWith("highway:") && plan.spots.find((s) => `highway:${s.id}` === key);
  return spot ? plan.spots.filter((s) => s.kind === "highway" && same(s.to ?? "", spot.to ?? "")).map((s) => `highway:${s.id}`) : [key];
};
// where a new superhighway begins: 200 km from the middle towards the other sector, as the game's
export function wayPlace(plan: Plan, self: string, to: string): { x: number; z: number } {
  const a = plan.beside.find((b) => same(b.macro, self)), b = plan.beside.find((o) => same(o.macro, to));
  const x = (b?.x ?? 0) - (a?.x ?? 0), z = (b?.z ?? 0) - (a?.z ?? 0), far = Math.hypot(x, z);
  return far ? { x: Math.round((x * 200_000) / far), z: Math.round((z * 200_000) / far) } : { x: 200_000, z: 0 };
}
// another sector at its other end
export function leadTo(plan: Plan, c: Changes, key: string, to: string): Changes {
  if (c.added.some((a) => a.key === key)) return { ...c, added: c.added.map((a) => (a.key === key ? { ...a, what: to } : a)) };
  const now = { ...c.to }, spot = stands(plan).find((i) => i.key === key)?.spot;
  for (const k of together(plan, key)) delete now[k];
  return { ...c, to: same(spot?.to ?? "", to) ? now : { ...now, [key]: to } };
}
// how a gate looks; "": as its target asks for
export function chooseModel(plan: Plan, c: Changes, key: string, model: string): Changes {
  const { [key]: _, ...rest } = c.model, spot = stands(plan).find((i) => i.key === key)?.spot;
  return { ...c, model: same(spot?.chosen ? spot.model! : "", model) ? rest : { ...rest, [key]: model } };
}
// Where a gate's front looks from above: the game's look into their sector, and a new one looks to its middle
export const toMiddle = (at: { x: number; z: number }) => (Math.round(at.x) || Math.round(at.z) ? (Math.atan2(-at.x, -at.z) * 180) / Math.PI : 0);
const turnedBy = (a: number, b: number) => Math.abs(((((b - a) % 360) + 540) % 360) - 180);
export function turnGate(plan: Plan, c: Changes, key: string, yaw: number): Changes {
  const { [key]: _, ...rest } = c.turned, spot = stands(plan).find((i) => i.key === key)?.spot;
  const to = ((((Math.round(yaw * 10) / 10 + 180) % 360) + 360) % 360) - 180;
  return { ...c, turned: spot && turnedBy(spot.yaw ?? 0, to) < 0.06 ? rest : { ...rest, [key]: to } };
}
// what a field added begins as: one of the ready ones, or a copy of one that is there
const beginning = (plan: Plan, region: string) => plan.ready.find((r) => r.region === region) ?? [...plan.fields, ...plan.gone].find((f) => f.region === region);
export function itemsOf(plan: Plan, c: Changes): Item[] {
  const gone = new Set(c.gone);
  const made = (i: Item): Item => {
    const m = i.field && c.made[i.key];
    if (i.kind === "gate" || i.kind === "highway")
      return { ...i, to: together(plan, i.key).map((k) => c.to[k]).find(Boolean) ?? i.what ?? i.spot?.to, ...(i.kind === "gate" && { model: c.model[i.key] ?? (i.spot?.chosen ? i.spot.model : ""), yaw: c.turned[i.key] ?? i.spot?.yaw ?? toMiddle(i) }) };
    return m ? { ...i, field: { ...i.field!, wares: m.wares ? mainFirst(m.wares) : i.field!.wares, radius: m.radius ?? i.field!.radius, way: m.way ?? i.field!.way } } : i;
  };
  return [
    ...stands(plan).filter((i) => !gone.has(i.key)).map((i) => ({ ...i, ...c.moved[i.key] })),
    ...plan.gone.map(fieldItem).filter((i) => c.moved[i.key]),  // (brought back, to where they were)
    ...c.added.map((a): Item => {
      const from = a.kind === "field" ? beginning(plan, a.what) : undefined;
      return { ...a, field: from && { way: [], round: true, ...from, was: undefined, shape: undefined, id: a.key, x: a.x, y: a.y, z: a.z, own: true } };
    }),
  ].map(made);
}
export const goneFields = (plan: Plan, c: Changes): Item[] => [
  ...plan.gone.map(fieldItem).filter((i) => !c.moved[i.key]),
  ...plan.fields.filter((f) => !f.own).map(fieldItem).filter((i) => c.gone.includes(i.key)),
];
export function bringBack(c: Changes, i: Item): Changes {
  if (c.gone.includes(i.key)) return { ...c, gone: c.gone.filter((k) => k !== i.key) };
  return { ...c, moved: { ...c.moved, [i.key]: { x: i.x, y: i.y, z: i.z } } };
}
export function moveItem(plan: Plan, c: Changes, key: string, to: Place): Changes {
  const at = { x: to.x, y: to.y, z: to.z };
  if (c.added.some((a) => a.key === key)) return { ...c, added: c.added.map((a) => (a.key === key ? { ...a, ...at } : a)) };
  const { [key]: _, ...moved } = c.moved, now = stands(plan).find((i) => i.key === key);
  return { ...c, moved: now && now.x === at.x && now.y === at.y && now.z === at.z ? moved : { ...moved, [key]: at } };
}
// gives a field other wares or another size; as it was: nothing is left of the change
export function fillField(plan: Plan, c: Changes, key: string, to: Made): Changes {
  const { [key]: now, ...made } = c.made, next = { ...now, ...to };
  const was = itemsOf(plan, { ...c, made }).find((i) => i.key === key)?.field;
  if (!was) return c;
  if (next.wares && next.wares.length === was.wares.length && next.wares.every((w) => was.wares.includes(w))) delete next.wares;
  if (next.radius !== undefined && Math.abs(next.radius - was.radius) < 1) delete next.radius;
  if (next.way && sameWay(next.way, was.way)) delete next.way;
  return { ...c, made: next.wares || next.way || next.radius !== undefined ? { ...made, [key]: next } : made };
}
// one more field like this one. (Its wares are written down: the one it is a copy of may still get others)
export function copyField(c: Changes, i: Item, at: { x: number; z: number }): Changes {
  const next = addItem(c, { kind: "field", what: i.field!.region, x: at.x, y: i.y, z: at.z }), key = next.added[next.added.length - 1].key;
  return { ...next, made: { ...next.made, [key]: { wares: i.field!.wares, ...(i.field!.round && { radius: i.field!.radius }), ...(i.field!.way.length > 1 && { way: i.field!.way }) } } };
}
export function takeOut(plan: Plan, plain: Changes, key: string): Changes {
  const [first, ...more] = together(plan, key);
  return more.reduce(takeOne, takeOne(plain, first));
}
function takeOne(plain: Changes, key: string): Changes {
  const { [key]: _made, ...made } = plain.made, { [key]: _to, ...to } = plain.to, { [key]: _model, ...model } = plain.model, { [key]: _turned, ...turned } = plain.turned, c = { ...plain, made, to, model, turned };
  if (c.added.some((a) => a.key === key)) return { ...c, added: c.added.filter((a) => a.key !== key) };
  const { [key]: _, ...moved } = c.moved;
  return { ...c, moved, gone: [...c.gone, key] };
}
export function addItem(c: Changes, what: Omit<Added, "key">): Changes {
  const n = Math.max(0, ...c.added.map((a) => Number(a.key.slice(4)))) + 1;
  return { ...c, added: [...c.added, { ...what, key: `new:${n}` }] };
}

// The gates, stations and the mod's fields, and what of the game is near them: some of its fields lie 1,500 km out
export function view(plan: Plan): Extent {
  let far = 150_000;
  for (const s of plan.spots) if (Math.hypot(s.x, s.z) < 600_000) far = Math.max(far, Math.abs(s.x), Math.abs(s.z));
  for (const f of plan.fields)
    if (f.own) for (const p of f.way.length ? f.way : [{ x: 0, z: 0 }]) far = Math.max(far, Math.abs(f.x + p.x) + f.radius, Math.abs(f.z + p.z) + f.radius);
  return { x: 0, z: 0, across: far * 2.2 };
}

// what a field is there for comes first: a wreck field has some hydrogen as well, and every asteroid field a little nividium
const order = ["rawscrap", "rawkhaakscrap", "ore", "silicon", "ice"];
const rank = (ware: string) => (order.includes(ware) ? order.indexOf(ware) : order.length);
export const mainFirst = (wares: string[]) => [...wares].sort((a, b) => rank(a) - rank(b));

// A ware's amount comes and goes with the fields that hold it: the rows once `after` is what the fields hold. `kept` remembers those that
// went, so that ticking a ware again brings its own numbers back
export function rowsFor(rows: Row[], before: string[], after: string[], everywhere: string[], kept: Map<string, { at: number; row: Row }[]>, start: (ware: string) => Row): Row[] {
  const is = (r: Row, w: string) => (r.ware?.text ?? "").toLowerCase() === w;
  let out = rows;
  for (const w of new Set(before))
    if (!after.includes(w) && !everywhere.includes(w) && out.some((r) => is(r, w))) {
      kept.set(w, out.flatMap((row, at) => (is(row, w) ? [{ at, row }] : [])));
      out = out.filter((r) => !is(r, w));
    }
  for (const w of new Set(after))
    if (!before.includes(w) && !out.some((r) => is(r, w))) {
      out = [...out];
      // (at their old places, so that nothing of the change is left)
      for (const { at, row } of kept.get(w) ?? [{ at: out.length, row: start(w) }]) out.splice(at, 0, row);
    }
  return out;
}

// the rows of a sector's resourceareas, ware by ware: the first as the game's list has them
export function depositsOf(rows: Row[]): { ware: string; count: number; rows: number[] }[] {
  const out = new Map<string, { ware: string; count: number; rows: number[] }>();
  rows.forEach((r, i) => {
    const ware = (r.ware?.text ?? "").toLowerCase();
    const d = out.get(ware) ?? { ware, count: 0, rows: [] };
    out.set(ware, { ...d, count: d.count + Number(r.amount?.text || 1), rows: [...d.rows, i] });
  });
  return [...out.values()];
}

// the box a sector keeps its deposits in, half as long as `wide`; null: anywhere
export const limitKeys = ["bounds_x", "bounds_y", "bounds_z", "centre_x", "centre_y", "centre_z"];
export function limitOf(value: (key: string) => Value): { x: number; z: number; wide: number; deep: number } | null {
  if (limitKeys.every((k) => !value(k).text)) return null;
  const n = (key: string) => Number(value(key).text) || 0;
  return { x: n("centre_x"), z: n("centre_z"), wide: n("bounds_x") || Infinity, deep: n("bounds_z") || Infinity };
}

// a place for one more field: 40 km from everything at least, in rings around the middle of the view
export function freePlace(taken: { x: number; z: number }[], view: Extent, reach: number): { x: number; z: number } {
  let best = within(Math.round(view.x), Math.round(view.z), reach), most = -1;
  for (const out of [0, 0.15, 0.25, 0.35].map((s) => s * view.across))
    for (let k = 0; k < 12; k++) {
      const a = (k * Math.PI) / 6, p = within(Math.round(view.x + out * Math.cos(a)), Math.round(view.z + out * Math.sin(a)), reach);
      const d = Math.min(Infinity, ...taken.map((o) => Math.hypot(o.x - p.x, o.z - p.z)));
      if (d >= 40_000) return p;
      if (d > most) [best, most] = [p, d];
    }
  return best;
}

// the point, or the one at the edge of the sector in its direction
export function within(x: number, z: number, reach: number): { x: number; z: number } {
  const far = Math.hypot(x, z), most = Math.floor(reach) - 1;
  return far <= most ? { x, z } : { x: Math.trunc((x * most) / far), z: Math.trunc((z * most) / far) };
}

// how far apart the rings are: 1, 2 or 5 times a power of ten, some four of them from the middle to the edge
export function grid(across: number): number {
  const wanted = across / 8, ten = 10 ** Math.floor(Math.log10(wanted));
  return [1, 2, 5, 10].map((n) => n * ten).find((n) => n >= wanted)!;
}
