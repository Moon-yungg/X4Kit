import { sameWay, smoothWay, type WayPoint } from "./course";
import type { LookChoices } from "./looks";
import type { Extent } from "./plan";

// What the view of a cluster from above counts with: its sectors and the superhighways between them, metres from its middle. A superhighway
// is both directions; its course is the middle between them
export interface ClusterSector { macro: string; name: string; x: number; y: number; z: number }
export interface ClusterWay { id: string; from: string; to: string; way: WayPoint[]; straight: boolean; own: boolean; was?: { way: WayPoint[]; straight: boolean } }
export interface ClusterPlan { cluster: string; sectors: ClusterSector[]; ways: ClusterWay[] }

// What the page changes, as the host takes it (map.h, arrange_cluster). A draft holds it as text, "" for nothing
export interface WayChanges { added: { key: string; from: string; to: string }[]; gone: string[]; ways: Record<string, WayPoint[]>; look: LookChoices }  // (no points: straight)
export const parseWays = (text: string): WayChanges => ({ added: [], gone: [], ways: {}, look: {}, ...(text ? (JSON.parse(text) as Partial<WayChanges>) : {}) });
export const writeWays = (c: WayChanges) => (c.added.length || c.gone.length || Object.keys(c.ways).length || Object.keys(c.look).length ? JSON.stringify(c) : "");

export interface Way { key: string; from: string; to: string; way: WayPoint[]; straight: boolean; saved?: ClusterWay }
const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();

// five points in a line, as the game's superhighways have
export function straightWay(a: { x: number; y: number; z: number }, b: { x: number; y: number; z: number }): WayPoint[] {
  return smoothWay([0, 1, 2, 3, 4].map((i) => ({ x: a.x + ((b.x - a.x) * i) / 4, y: a.y + ((b.y - a.y) * i) / 4, z: a.z + ((b.z - a.z) * i) / 4, tx: 0, ty: 0, tz: 1, before: 0, after: 0 })));
}
export function waysOf(plan: ClusterPlan, c: WayChanges): Way[] {
  const course = (key: string, way: WayPoint[], straight: boolean) => {
    const drawn = c.ways[key];
    return !drawn ? { way, straight } : drawn.length ? { way: drawn, straight: false } : { way: straightWay(way[0], way[way.length - 1]), straight: true };
  };
  const place = (macro: string) => plan.sectors.find((s) => same(s.macro, macro));
  return [
    ...plan.ways.filter((w) => !c.gone.includes(w.id)).map((w) => ({ key: w.id, from: w.from, to: w.to, saved: w, ...course(w.id, w.way, w.straight) })),
    ...c.added.flatMap((a) => {
      const from = place(a.from), to = place(a.to);
      return from && to ? [{ ...a, ...course(a.key, straightWay(from, to), true) }] : [];
    }),
  ];
}
// the pairs of sectors without one
export function freePairs(plan: ClusterPlan, ways: Way[]): [ClusterSector, ClusterSector][] {
  return plan.sectors.flatMap((a, i) => plan.sectors.slice(i + 1).flatMap((b): [ClusterSector, ClusterSector][] =>
    ways.some((w) => (same(w.from, a.macro) && same(w.to, b.macro)) || (same(w.from, b.macro) && same(w.to, a.macro))) ? [] : [[a, b]]));
}
export function addWay(c: WayChanges, from: string, to: string): WayChanges {
  const n = Math.max(0, ...c.added.map((a) => Number(a.key.slice(4)))) + 1;
  return { ...c, added: [...c.added, { key: `new:${n}`, from, to }] };
}
export function takeOutWay(c: WayChanges, key: string): WayChanges {
  const { [key]: _, ...ways } = c.ways;
  return c.added.some((a) => a.key === key) ? { ...c, ways, added: c.added.filter((a) => a.key !== key) } : { ...c, ways, gone: [...c.gone, key] };
}
// another course; []: straight. As it is saved: nothing is left of the change
export function bendWay(plan: ClusterPlan, c: WayChanges, key: string, way: WayPoint[]): WayChanges {
  const { [key]: _, ...ways } = c.ways, saved = plan.ways.find((w) => w.id === key);
  const as = way.length ? !!saved && sameWay(way, saved.way) : saved ? saved.straight : true;
  return { ...c, ways: as ? ways : { ...ways, [key]: way } };
}

export function clusterView(plan: ClusterPlan): Extent {
  const all = [...plan.sectors, ...plan.ways.flatMap((w) => w.way)];
  const xs = all.map((p) => p.x), zs = all.map((p) => p.z), left = Math.min(...xs), right = Math.max(...xs), low = Math.min(...zs), high = Math.max(...zs);
  return { x: (left + right) / 2, z: (low + high) / 2, across: Math.max(right - left, high - low, 1_000_000) * 1.5 };
}
