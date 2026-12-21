// What an NPC is made of, as the page edits it: a list of slots with the models the game picks from
import { useEffect, useState } from "react";
import { request } from "../bridge";
import type { Value } from "../entities/model";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { modelName } from "./model";

export interface Part { ref: string; weight: number }
export interface Slot { slot: string; parts: Part[] }
export type Look = Slot[];
export interface Offer {
  ref: string;
  slot: string;
  kind: string;
  proof: "together" | "alike" | "other";
  words: string[];
  like: string;
  race: string;
  used: number;
}

export const isNothing = (ref: string) => ref.toLowerCase() === "none";
export const refWords = (ref: string) => ref.slice(Math.max(ref.lastIndexOf("/"), ref.lastIndexOf("\\")) + 1).split(/[_. ]+/).filter(Boolean);
const said: Record<string, RegExp> = { head: /^(face|blend)$/i, hair: /^hair(db)?$/i, beard: /^beard$/i, glasses: /^(glasses|brille)$/i, torso: /^(body|torso)$/i, hands: /^hands$/i, tentacles: /^tentacles$/i };
// `kind`: shown before it already, so not said twice
export function partName(ref: string, kind = ""): string {
  if (isNothing(ref)) return t("nothing");
  const words = refWords(ref), rest = said[kind] ? words.filter((w) => !said[kind].test(w)) : words;
  const short = modelName(rest);
  return modelName(/\p{L}{2}/u.test(short) ? rest : words);  // (not only "A 1")
}
// parts another mod brings: one's own would not work without it
export function foreignMods(look: Look, own: string | undefined): string[] {
  const mods = look.flatMap((s) => s.parts.map((p) => /^extensions[/\\]([^/\\]+)/i.exec(p.ref)?.[1] ?? "")).filter((m) => m && !m.toLowerCase().startsWith("ego_dlc_") && m !== own);
  return [...new Set(mods)];
}

const kinds: Record<string, { label: string }> = {
  head: { label: "Head" }, torso: { label: "Body" }, hands: { label: "Hands" }, legs: { label: "Legs" }, tentacles: { label: "Tentacles" },
  hair: { label: "Hair" }, beard: { label: "Beard" }, glasses: { label: "Glasses" }, headwear: { label: "Headwear" }, gear: { label: "Clothes and gear" },
};
export const kindName = (kind: string) => (kinds[kind] ? t(kinds[kind].label) : kind);
export const isProp = (slot: string) => /^props\d*$/i.test(slot);
// as x4::part_kind (core/src/character_parts.cpp)
export function kindOf(slot: string, ref: string): string {
  const s = slot.toLowerCase(), name = refWords(ref).join("_").toLowerCase();
  for (const k of ["head", "torso", "hands", "legs", "tentacles"]) if (s.startsWith(k)) return k;
  const has = (...words: string[]) => words.some((w) => name.includes(w));
  if (has("beard")) return "beard";
  if (has("hair", "braid", "ponytail", "mohawk", "cornrows", "afro")) return "hair";
  if (has("glasses", "brille", "goggles")) return "glasses";
  if (has("helmet", "_hat_", "mask", "headset", "prop_head")) return "headwear";
  return "gear";
}
export function slotKinds(s: Slot): string[] {
  const all = [...new Set(s.parts.filter((p) => !isNothing(p.ref)).map((p) => kindOf(s.slot, p.ref)))];
  return all.length ? all : [isProp(s.slot) ? "gear" : kindOf(s.slot, "")];
}

// a look as a draft's value, and back
export const lookValue = (look: Look): Value => ({
  text: "", rows: look.flatMap((s) => s.parts.map((p) => ({ slot: { text: s.slot }, ref: { text: p.ref }, weight: { text: String(p.weight) } }))),
});
export function lookOf(v: Value | undefined): Look {
  const out: Look = [];
  for (const r of v?.rows ?? []) {
    let s = out.find((x) => x.slot === r.slot.text);
    if (!s) out.push((s = { slot: r.slot.text, parts: [] }));
    s.parts.push({ ref: r.ref.text, weight: Number(r.weight.text) || 0 });
  }
  return out;
}

export const modelPath = (ref: string) => (/\.xac$/i.test(ref) ? ref : ref + ".xac").replace(/\\/g, "/").toLowerCase();
// one model per slot: the chosen one, else the first
export const shownRefs = (look: Look, shown: Record<string, string>) =>
  look.map((s) => s.parts.find((p) => p.ref === shown[s.slot])?.ref ?? s.parts.find((p) => !isNothing(p.ref))?.ref ?? s.parts[0].ref);

const replaced = (look: Look, at: number, next: Slot | null): Look => look.flatMap((s, i) => (i === at ? (next ? [next] : []) : [s]));
// (a list may name one model several times: shown once with the chances added, and written so when it is changed)
export const choices = (parts: Part[]): Part[] => parts.reduce<Part[]>((out, p) => {
  const same = out.find((x) => x.ref === p.ref);
  if (same) same.weight += p.weight;
  else out.push({ ...p });
  return out;
}, []);
const withParts = (look: Look, slot: number, next: Part[]): Look => {
  const parts = choices(next);
  if (parts.length === 1) parts[0].weight = 0;  // nothing to choose from
  return replaced(look, slot, parts.some((p) => !isNothing(p.ref)) ? { ...look[slot], parts } : null);
};
export const swapPart = (look: Look, slot: number, old: string, ref: string): Look =>
  withParts(look, slot, look[slot].parts.map((p) => (p.ref === old ? { ...p, ref } : p)));
// one more the game may choose, as often as the others on average
export function addChoice(look: Look, slot: number, ref: string): Look {
  const parts = choices(look[slot].parts).map((p) => ({ ...p, weight: p.weight || 1 }));
  const mean = parts.reduce((a, p) => a + p.weight, 0) / Math.max(1, parts.length);
  return withParts(look, slot, [...parts, { ref, weight: Math.max(1, Math.round(mean)) }]);
}
export const removePart = (look: Look, slot: number, ref: string): Look => withParts(look, slot, look[slot].parts.filter((p) => p.ref !== ref));
// the numbers of the slots for hair, glasses ... mean nothing: a free one is as good
export function freeSlot(look: Look, wish: string): string | null {
  const taken = new Set(look.map((s) => s.slot.toLowerCase()));
  return [wish, "props", ...Array.from({ length: 13 }, (_, i) => `props${i + 1}`)].find((s) => isProp(s) && !taken.has(s.toLowerCase())) ?? null;
}

export function useOffers(id: string, look: Look, wanted: boolean): Offer[] | null {
  const generation = useGeneration();
  const [offers, setOffers] = useState<Offer[] | null>(null);
  const question = JSON.stringify(look);
  useEffect(() => {
    if (!wanted) return;
    let live = true;
    setOffers(null);
    request<Offer[]>("character.offers", { id, look, lang: gameLanguage() }).then((o) => live && setOffers(o), () => live && setOffers([]));
    return () => {
      live = false;
    };
  }, [id, question, wanted, generation]);  // eslint-disable-line react-hooks/exhaustive-deps
  return offers;
}

// models of a look that is not written yet, the last ones kept
const models = new Map<string, Promise<string>>();
export function partModel(ref: string): Promise<string> {
  let p = models.get(ref);
  if (p) models.delete(ref);
  else {
    p = request<{ glb: string }>("character.part", { ref }).then((r) => r.glb);
    p.catch(() => models.delete(ref));
  }
  models.set(ref, p);
  while (models.size > 24) models.delete(models.keys().next().value!);
  return p;
}
