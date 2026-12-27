// A sky as the host has it (sky.list, sky.read; core/src/sky_json.cpp), what is unsaved of one, and where its parts are then
import { inverse, rotate, rotationOf, times, type Quat } from "../angles";
import { textValue, type Row } from "../entities/model";
import type { Look } from "./skyMaterials";

export type V3 = [number, number, number];
export interface SkyRow { id: string; title: string; own: boolean; changed: boolean; like: string; of: { id: string; name: string }[]; clusters: { id: string; name: string }[] }
export type SkyKind = "background" | "stars" | "nebula" | "planet" | "moon" | "atmosphere" | "ring" | "sun" | "object" | "hidden";
export interface SkyPart {
  id: string; name: string; parent: string; group: string; kind: SkyKind; materials: string[];
  at: V3; turn: Quat; middle: V3; radius: number; moves: boolean; picture: boolean; look: Look;
}
export interface SkyLight { name: string; sun: boolean; color: string; intensity: number; at: V3; lens: string }
export interface Sky extends SkyRow { stars: number; parts: SkyPart[]; lights: SkyLight[] }

export interface Place { at: V3; turn: Quat; scale: number }  // scale: of what it is in the mod
export const placeOf = (p: SkyPart): Place => ({ at: p.at, turn: p.turn, scale: 1 });
export const around = (p: SkyPart) => p.kind === "background" || p.kind === "stars" || (p.kind === "nebula" && p.radius > 2e8);  // seen wherever one looks

// what is unsaved, one key a thing, so that undo and the unsaved mark work as in every form (entities/drafts.ts)
export interface Edits {
  title?: string;
  places: Record<string, Place>;
  removed: Set<string>;
  looks: Record<string, Look>;
  pictures: Record<string, string>;
  lights: Record<string, SkyLight>;
  noStars: boolean;
}
export const editKeys = {
  title: "title", noStars: "nostars",
  place: (id: string) => `place:${id}`, removed: (id: string) => `removed:${id}`, look: (id: string) => `look:${id}`, picture: (id: string) => `picture:${id}`, light: (name: string) => `light:${name}`,
};
export function editsOf(changes: Row): Edits {
  const e: Edits = { places: {}, removed: new Set(), looks: {}, pictures: {}, lights: {}, noStars: false };
  for (const [key, { text }] of Object.entries(changes)) {
    const colon = key.indexOf(":"), kind = colon < 0 ? key : key.slice(0, colon), id = key.slice(colon + 1);
    if (key === editKeys.title) e.title = text;
    else if (!text) continue;
    else if (key === editKeys.noStars) e.noStars = true;
    else if (kind === "place") e.places[id] = JSON.parse(text) as Place;
    else if (kind === "removed") e.removed.add(id);
    else if (kind === "look") e.looks[id] = JSON.parse(text) as Look;
    else if (kind === "picture") e.pictures[id] = text;
    else if (kind === "light") e.lights[id] = JSON.parse(text) as SkyLight;
  }
  return e;
}
// as sky.save wants them
export function toSave(e: Edits) {
  return { ...(e.title !== undefined && { title: e.title }), places: Object.fromEntries(Object.entries(e.places).filter(([id]) => !e.removed.has(id))), removed: [...e.removed], looks: e.looks, pictures: e.pictures, lights: e.lights, no_stars: e.noStars };
}
export const changeOf = (key: string, value: unknown, saved: unknown) => ({ key, value: textValue(value === undefined ? "" : typeof value === "string" ? value : JSON.stringify(value)), saved: textValue(saved === undefined ? "" : typeof saved === "string" ? saved : JSON.stringify(saved)) });

// the part it hangs on: connections name the part, not its connection
export const holderOf = (parts: SkyPart[], p: SkyPart) => (p.parent ? parts.find((q) => q.name.toLowerCase() === p.parent.toLowerCase()) : undefined);
// with what hangs on them
export function withThose(parts: SkyPart[], ids: Iterable<string>): Set<string> {
  const out = new Set(ids);
  for (let more = true; more; ) {
    more = false;
    for (const p of parts) {
      const holder = holderOf(parts, p);
      if (holder && out.has(holder.id) && !out.has(p.id)) out.add(p.id), (more = true);
    }
  }
  return out;
}
export const membersOf = (parts: SkyPart[], group: string) => parts.filter((p) => p.group === group && p.kind !== "hidden");

// where a part is with the unsaved changes: what hangs on a moved one goes along with it
export function placeNow(parts: SkyPart[], places: Record<string, Place>, p: SkyPart, depth = 0): Place {
  const own = places[p.id];
  if (own) return own;
  const holder = depth < 32 ? holderOf(parts, p) : undefined;
  if (!holder) return placeOf(p);
  const now = placeNow(parts, places, holder, depth + 1);
  const turn = times(now.turn, inverse(holder.turn)), off = rotate(turn, [p.at[0] - holder.at[0], p.at[1] - holder.at[1], p.at[2] - holder.at[2]]);
  return { at: [now.at[0] + off[0], now.at[1] + off[1], now.at[2] + off[2]], turn: times(turn, p.turn), scale: 1 };
}
// a point of a part as it is in the mod, where it is now
export function pointNow(p: SkyPart, now: Place, point: V3): V3 {
  const local = rotate(inverse(p.turn), [point[0] - p.at[0], point[1] - p.at[1], point[2] - p.at[2]]);
  const off = rotate(now.turn, local.map((v) => v * now.scale));
  return [now.at[0] + off[0], now.at[1] + off[1], now.at[2] + off[2]];
}

// Several parts moved, turned and resized together, about a point: `by` moves, `turn` turns, `size` resizes
export function together(parts: SkyPart[], places: Record<string, Place>, ids: Iterable<string>, about: V3, by: V3, turn: Quat, size: number): Record<string, Place> {
  const out: Record<string, Place> = {};
  for (const id of ids) {
    const p = parts.find((q) => q.id === id);
    if (!p) continue;
    const now = placeNow(parts, places, p), off = rotate(turn, [now.at[0] - about[0], now.at[1] - about[1], now.at[2] - about[2]].map((v) => v * size));
    out[id] = { at: [about[0] + by[0] + off[0], about[1] + by[1] + off[1], about[2] + by[2] + off[2]], turn: times(turn, now.turn), scale: now.scale * size };
  }
  return out;
}
// turned so that a picture's front (-z) looks at the middle of the sky
export const facingMiddle = (at: V3): Quat => rotationOf([(Math.atan2(at[0], at[2]) * 180) / Math.PI, (Math.asin(at[1] / (Math.hypot(...at) || 1)) * 180) / Math.PI, 0]);
export const kFar = 1e10;  // the game draws nothing beyond (core/src/sky.cpp)
