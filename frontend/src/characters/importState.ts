// What is chosen for an import, per page ("newcharacter:new", or an imported character's id): kept outside the page, and
// known as unfinished once something was filled in, so that closing asks (entities/drafts.ts setUnfinished)
import { useSyncExternalStore } from "react";
import { setUnfinished, unfinishedDocs } from "../entities/drafts";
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
const begun = new Map<string, string>();  // the choices the page opened with
const docOf = (id: string) => `newcharacter:${id}`;
const tell = (id: string) => {
  const now = all.get(id);
  setUnfinished(docOf(id), now && JSON.stringify(now) !== (begun.get(id) ?? JSON.stringify(fresh)) ? () => endImport(id) : null);
  listeners.forEach((l) => l());
};
const listeners = new Set<() => void>();

export function changeImport(id: string, next: Partial<ImportChoices>) {
  all.set(id, { ...(all.get(id) ?? fresh), ...next });
  tell(id);
}
// begins an import on a character of the game, or again with the choices of an imported one; one that is under way goes on
export function startImport(from: Partial<MyCharacter>) {
  const known = Object.fromEntries(Object.keys(fresh).filter((k) => k in from).map((k) => [k, from[k as keyof MyCharacter]]));
  const id = from.id ?? "new", going = unfinishedDocs().includes(docOf(id));
  if (going && from.id) return;
  if (!going) begun.set(id, JSON.stringify({ ...(all.get(id) ?? fresh), ...known }));
  changeImport(id, known);
}
export function endImport(id: string) {
  all.delete(id);
  begun.delete(id);
  tell(id);
}
export const useImport = (id: string): ImportChoices =>
  useSyncExternalStore((l) => {
    listeners.add(l);
    return () => {
      listeners.delete(l);
    };
  }, () => all.get(id) ?? fresh);
