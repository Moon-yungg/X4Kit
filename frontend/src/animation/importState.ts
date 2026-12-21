// The animation being brought in, per page ("newanimation:new", or "newanimation:<id>" for one of the mod): kept outside
// React, so that other pages (an animation of the game, the webcam recorder) can begin one and a closed tab loses nothing
import { useSyncExternalStore } from "react";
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
const tell = () => listeners.forEach((l) => l());

export function changeAnimation(page: string, next: Partial<AnimationChoices>) {
  all.set(page, { ...(all.get(page) ?? freshAnimation), ...next });
  tell();
}
export function startAnimation(s: AnimationStart): void {
  all.set("new", { ...freshAnimation, like: s.like ?? "", recorded: s.clip ?? null, replace: s.replace ? [s.replace] : [], title: s.clip?.name ?? "", face: !!s.replace?.endsWith(".xpm") });
  tell();
  openDocument("newanimation:new");
}
// one of the mod again, with its choices
export function editAnimation(spec: AnimationSpec & { recorded?: unknown }): void {
  all.set(spec.id, { ...freshAnimation, ...spec, recorded: null });
  tell();
  openDocument("newanimation:" + spec.id);
}
export function endAnimation(page: string) {
  all.delete(page);
  tell();
}
export const useAnimationChoices = (page: string): AnimationChoices =>
  useSyncExternalStore((l) => {
    listeners.add(l);
    return () => void listeners.delete(l);
  }, () => all.get(page) ?? freshAnimation);
