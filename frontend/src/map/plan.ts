// What the view of a sector from above counts with: metres from the sector's middle, x to the east and z to the north
export interface PlanField { id: string; region: string; wares: string[]; x: number; y: number; z: number; radius: number; way: [number, number][]; own: boolean }
export interface PlanSpot { kind: "gate" | "highway" | "station"; id: string; name: string; owner: string; x: number; y: number; z: number; own: boolean; linked?: boolean; was?: Place }
export interface Plan {
  fields: PlanField[];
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
}
export interface Extent { x: number; z: number; across: number }
export interface Place { x: number; y: number; z: number }

// What the page changes of a plan, as the host takes it (map.h, arrange_sector). A draft holds it as text, "" for nothing
export interface Added extends Place { key: string; kind: "field" | "gate" | "station"; what: string }
export interface Changes { moved: Record<string, Place>; added: Added[]; gone: string[] }
export function parseChanges(text: string): Changes {
  if (!text) return { moved: {}, added: [], gone: [] };
  return JSON.parse(text) as Changes;
}
export const writeChanges = (c: Changes) => (Object.keys(c.moved).length || c.added.length || c.gone.length ? JSON.stringify(c) : "");

// one thing of the view that can be moved
export interface Item extends Place { key: string; kind: "field" | "gate" | "station"; field?: PlanField; spot?: PlanSpot; what?: string }
const stands = (p: Plan): Item[] => [
  ...p.fields.filter((f) => f.own).map((f): Item => ({ key: `field:${f.id}`, kind: "field", field: f, x: f.x, y: f.y, z: f.z })),
  ...p.spots.flatMap((s): Item[] => (s.kind === "highway" ? [] : [{ key: `${s.kind}:${s.id}`, kind: s.kind, spot: s, x: s.x, y: s.y, z: s.z }])),
];
export function itemsOf(plan: Plan, c: Changes): Item[] {
  const gone = new Set(c.gone);
  return [
    ...stands(plan).filter((i) => !gone.has(i.key)).map((i) => ({ ...i, ...c.moved[i.key] })),
    ...c.added.map((a): Item => {
      const ready = a.kind === "field" ? plan.ready.find((r) => r.region === a.what) : undefined;
      return { ...a, field: ready && { ...ready, id: a.key, x: a.x, y: a.y, z: a.z, way: [], own: true } };
    }),
  ];
}
export function moveItem(plan: Plan, c: Changes, key: string, to: Place): Changes {
  const at = { x: to.x, y: to.y, z: to.z };
  if (c.added.some((a) => a.key === key)) return { ...c, added: c.added.map((a) => (a.key === key ? { ...a, ...at } : a)) };
  const { [key]: _, ...moved } = c.moved, now = stands(plan).find((i) => i.key === key);
  return { ...c, moved: now && now.x === at.x && now.y === at.y && now.z === at.z ? moved : { ...moved, [key]: at } };
}
export function takeOut(c: Changes, key: string): Changes {
  if (c.added.some((a) => a.key === key)) return { ...c, added: c.added.filter((a) => a.key !== key) };
  const { [key]: _, ...moved } = c.moved;
  return { ...c, moved, gone: [...c.gone, key] };
}
export function addItem(c: Changes, what: Omit<Added, "key">): Changes {
  const n = Math.max(0, ...c.added.map((a) => Number(a.key.slice(4)))) + 1;
  return { ...c, added: [...c.added, { ...what, key: `new:${n}` }] };
}

// The gates, stations and the mod's own fields, and what of the game is near them: some of its fields lie 1,500 km out
export function view(plan: Plan): Extent {
  let far = 150_000;
  for (const s of plan.spots) if (Math.hypot(s.x, s.z) < 600_000) far = Math.max(far, Math.abs(s.x), Math.abs(s.z));
  for (const f of plan.fields) if (f.own) far = Math.max(far, Math.abs(f.x) + f.radius, Math.abs(f.z) + f.radius);
  return { x: 0, z: 0, across: far * 2.2 };
}

// what a field is there for comes first: a wreck field has some hydrogen as well, and every asteroid field a little nividium
const order = ["rawscrap", "rawkhaakscrap", "ore", "silicon", "ice"];
const rank = (ware: string) => (order.includes(ware) ? order.indexOf(ware) : order.length);
export const mainFirst = (wares: string[]) => [...wares].sort((a, b) => rank(a) - rank(b));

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
