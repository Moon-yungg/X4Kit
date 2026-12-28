// How highways look: the signs along the road (a ring round it or a mast beside it), their entrance and exit; and which model each gate has.
// Chosen on the pages of sectors and clusters (LookFields.tsx) and on a model's own page (ships/ModelUses.tsx)
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { plainText } from "../ui";
import type { WayPoint } from "./course";

export type LookPart = "sign" | "entry" | "exit";
export type LookParts = Record<LookPart, string>;  // macros; a superhighway has no signs
export interface HighwayLook {
  id: string;
  super: boolean;  // both directions; `to`, `toName`: where it ends
  sector: string;
  name: string;
  to?: string;
  toName?: string;
  number: number;
  of: number;  // highways in its sector
  now: LookParts;
  was: LookParts;  // without the mod
  way: WayPoint[];
}
export interface LookModel { macro: string; label: string; part: LookPart; own: boolean }
export interface GateEnd { id: string; sector: string; name: string; to: string; toName: string; model: string; chosen: boolean; accelerator: boolean }
export interface Looks { highways: HighwayLook[]; models: LookModel[]; gates: GateEnd[] }

// what a page chose, as the host takes it (map.setLooks); "": as in the game
export type LookChoices = Record<string, Partial<LookParts>>;

const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();
export const partsOf = (h: HighwayLook): LookPart[] => (h.super ? ["entry", "exit"] : ["sign", "entry", "exit"]);
export const partLabel = (p: LookPart) => ({ sign: t("Signs"), entry: t("Entrance"), exit: t("Exit") })[p];
export const savedLook = (h: HighwayLook, part: LookPart) => (same(h.now[part], h.was[part]) ? "" : h.now[part]);
// one part of several highways; as it is saved: nothing is left of the choice
export function chooseLook(choices: LookChoices, highways: HighwayLook[], part: LookPart, macro: string): LookChoices {
  const next = { ...choices };
  for (const h of highways) {
    if (!partsOf(h).includes(part)) continue;
    const { [part]: _, ...rest } = next[h.id] ?? {}, to = same(macro, h.was[part]) ? "" : macro;
    const now = same(savedLook(h, part), to) ? rest : { ...rest, [part]: to };
    if (Object.keys(now).length) next[h.id] = now;
    else delete next[h.id];
  }
  return next;
}
export const highwayName = (h: HighwayLook) => (h.super ? `${h.name} \u2013 ${h.toName}` : h.of > 1 ? t("Highway %1", h.number) : t("Highway"));

// `place`: a sector or cluster (macro); "": the whole map, with its gates. null: not known (yet)
export function useLooks(place: string | null): Looks | null {
  const generation = useGeneration();
  const [looks, setLooks] = useState<Looks | null>(null);
  useEffect(() => {
    if (place === null) return setLooks(null);
    let live = true;
    request<Looks>("map.looks", { place, lang: gameLanguage() }).then((l) => live && setLooks({
      ...l,
      highways: l.highways.map((h) => ({ ...h, name: plainText(h.name), toName: h.toName && plainText(h.toName) })),
      gates: l.gates.map((g) => ({ ...g, name: plainText(g.name), toName: plainText(g.toName) })),
    }), () => live && setLooks(null));
    return () => {
      live = false;
    };
  }, [place, generation]);
  return looks;
}

// a page is asked to open with something chosen (from the galaxy map): `key` as the page's own
let asked: { doc: string; key: string } | null = null;
const listeners = new Set<() => void>();
export function askToShow(doc: string, key: string) {
  asked = { doc, key };
  listeners.forEach((l) => l());
}
export function useAskedToShow(doc: string, show: (key: string) => void) {
  useEffect(() => {
    const look = () => {
      if (asked?.doc !== doc) return;
      const { key } = asked;
      asked = null;
      show(key);
    };
    look();
    listeners.add(look);
    return () => void listeners.delete(look);
  }, [doc]);  // eslint-disable-line react-hooks/exhaustive-deps
}
