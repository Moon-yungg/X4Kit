// What the page "Media" shows of the open mod's pictures, recordings and films (host media.list)
import { folded } from "../folded";
export interface MediaFile { kind: "picture" | "sound" | "film"; path: string; size: number; replaces: boolean; voice: number; usedBy: string[] }

export const mediaName = (path: string) => path.slice(path.lastIndexOf("/") + 1);
export const mediaFolder = (path: string) => path.slice(0, Math.max(0, path.lastIndexOf("/"))).replace(/^extensions\/[^/]+\/?/, "");
// nothing leads to it as far as files tell; a spoken text is found by its number, one of the game's by its place
export const isIdle = (m: MediaFile) => !m.replaces && !m.voice && !m.usedBy.length;
export function shownMedia(all: MediaFile[], query: string, kind: string): MediaFile[] {
  const words = folded(query).split(/\s+/).filter(Boolean);
  return all.filter((m) => (!kind || (kind === "idle" ? isIdle(m) : m.kind === kind)) && words.every((w) => folded(m.path).includes(w)));
}
