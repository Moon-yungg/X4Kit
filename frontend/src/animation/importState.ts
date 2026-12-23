// The animation being brought in, per page ("newanimation:new", or "newanimation:<id>" for one of the mod): kept outside
// React, so that other pages (an animation of the game, the webcam recorder) can begin one, and known as unfinished once
// something was filled in, so that closing asks (entities/drafts.ts setUnfinished)
import { useSyncExternalStore } from "react";
import { setUnfinished, unfinishedDocs } from "../entities/drafts";
import { t } from "../i18n";
import { askQuestion } from "../shell/questions";
import { openDocument } from "../shell/workbench";
import type { MotionClip } from "./clip";
import type { AnimationSpec } from "./model";

export interface AnimationStart {
  like?: string;      // the character it is for (a macro)
  clip?: MotionClip;  // made in the page; without one the page asks for a file
  replace?: string;   // virtual path of the game's motion it takes the place of
}
export interface AnimationChoices extends AnimationSpec {
  recorded: MotionClip | null;
}
export const freshAnimation: AnimationChoices = {
  id: "", title: "", like: "", source: "", clip: 0, bones: {}, face: false, from: 0, to: 0, speed: 1, loop: 0, way: "game", replace: [], name: "", gesture: false, recorded: null,
};
const all = new Map<string, AnimationChoices>();
const listeners = new Set<() => void>();
// (a recording made in the page is told apart by its object: its curves are long)
const sign = (c: AnimationChoices) => JSON.stringify({ ...c, recorded: null });
const begun = new Map<string, { sign: string; recorded: MotionClip | null }>();
const docOf = (page: string) => `newanimation:${page}`;
const tell = (page: string) => {
  const now = all.get(page), first = begun.get(page) ?? { sign: sign(freshAnimation), recorded: null };
  setUnfinished(docOf(page), now && (sign(now) !== first.sign || now.recorded !== first.recorded) ? () => endAnimation(page) : null);
  listeners.forEach((l) => l());
};

export function changeAnimation(page: string, next: Partial<AnimationChoices>) {
  all.set(page, { ...(all.get(page) ?? freshAnimation), ...next });
  tell(page);
}
// false: another one is under way and is to stay
export async function startAnimation(s: AnimationStart): Promise<boolean> {
  if (unfinishedDocs().includes(docOf("new"))) {
    openDocument(docOf("new"));
    if (!(await askQuestion({
      title: t("Begin a new animation?"), text: t("The one you are bringing in is not in your mod yet. It is dropped for the new one."),
      choices: [{ id: "discard", label: t("Discard it"), variant: "danger" }],
    }))) return false;
  }
  const first = { ...freshAnimation, like: s.like ?? "", recorded: s.clip ?? null, replace: s.replace ? [s.replace] : [], title: s.clip?.name ?? "", face: !!s.replace?.endsWith(".xpm") };
  all.set("new", first);
  begun.set("new", { sign: sign(first), recorded: null });  // (a recording is something to lose from the start)
  tell("new");
  openDocument(docOf("new"));
  return true;
}
// one of the mod again, with its choices; one that is under way goes on
export function editAnimation(spec: AnimationSpec & { recorded?: unknown }): void {
  if (!unfinishedDocs().includes(docOf(spec.id))) {
    const first = { ...freshAnimation, ...spec, recorded: null };
    all.set(spec.id, first);
    begun.set(spec.id, { sign: sign(first), recorded: null });
    tell(spec.id);
  }
  openDocument(docOf(spec.id));
}
export function endAnimation(page: string) {
  all.delete(page);
  begun.delete(page);
  tell(page);
}
export const useAnimationChoices = (page: string): AnimationChoices =>
  useSyncExternalStore((l) => {
    listeners.add(l);
    return () => void listeners.delete(l);
  }, () => all.get(page) ?? freshAnimation);
