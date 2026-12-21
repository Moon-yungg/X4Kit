// What is chosen for an import, per page ("newcharacter:new", or an imported character's id): kept while the tab is
// closed, so that a look at something else loses nothing
import { useSyncExternalStore } from "react";
import type { MyCharacter } from "./model";

export interface ImportChoices {
  source: string;
  title: string;
  like: string;
  randomName: boolean;
  bodyOnly: boolean;
  gameHead: boolean;
  replace: string[];
  groups: string[];
  bones: Record<string, string>;
  rigidBone: string;
  twoSided: boolean;
  maxTexture: number;
}
const fresh: ImportChoices = {
  source: "", title: "", like: "", randomName: true, bodyOnly: false, gameHead: false, replace: [], groups: [], bones: {}, rigidBone: "", twoSided: false, maxTexture: 2048,
};
const all = new Map<string, ImportChoices>();
const listeners = new Set<() => void>();

export function changeImport(id: string, next: Partial<ImportChoices>) {
  all.set(id, { ...(all.get(id) ?? fresh), ...next });
  listeners.forEach((l) => l());
}
// begins an import on a character of the game, or again with the choices of an imported one
export function startImport(from: Partial<MyCharacter>) {
  const known = Object.fromEntries(Object.keys(fresh).filter((k) => k in from).map((k) => [k, from[k as keyof MyCharacter]]));
  changeImport(from.id ?? "new", known);
}
export function endImport(id: string) {
  all.delete(id);
  listeners.forEach((l) => l());
}
export const useImport = (id: string): ImportChoices =>
  useSyncExternalStore((l) => {
    listeners.add(l);
    return () => {
      listeners.delete(l);
    };
  }, () => all.get(id) ?? fresh);
