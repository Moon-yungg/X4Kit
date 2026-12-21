// Animations as the host describes them (host/animations.cpp), and readable names for what the game's files only call
// "anim_stand_idle_01". docs/ANIMATIONS.md
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { useGame, useGeneration } from "../game";
import { t } from "../i18n";
import type { Message } from "../characters/model";
import type { PackedClip } from "./clip";

export interface GameAnimation {
  path: string;
  face: boolean;
  group: string;
  mix: boolean;
  emotion: boolean;
  names: string[];        // what the kinds of character call it
  asked: string[];        // "type/behavior" of the sequences that play it
  components: string[];   // the kinds of character that have it
}
export type Way = "keep" | "stay" | "game";
// as the host's notes (.x4kit/animations/<id>.json) and animation.save have it
export interface AnimationSpec {
  id: string;
  title: string;
  like: string;
  source: string;
  clip: number;
  bones: Record<string, string>;
  face: boolean;
  from: number;
  to: number;  // 0: the end
  speed: number;
  loop: number;
  way: Way;
  replace: string[];
  name: string;
  gesture: boolean;
}
export interface MyAnimation extends AnimationSpec {
  recorded: boolean;
  state: "same" | "changed" | "missing" | "recorded";
  script: string;
  path: string;  // its file in the game view
}
export interface Animations {
  animations: GameAnimation[];
  mine: MyAnimation[];
}

let known: { generation: number; promise: Promise<Animations>; data?: Animations } | null = null;
export function listAnimations(generation: number): Promise<Animations> {
  if (known?.generation === generation) return known.promise;
  const entry: NonNullable<typeof known> = { generation, promise: request<Animations>("animation.list"), data: known?.data };
  entry.promise.then((d) => (entry.data = d), () => known === entry && (known = null));
  known = entry;
  return entry.promise;
}
export function useAnimations(): { data: Animations | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ data: Animations | null; error: string }>({ data: known?.data ?? null, error: "" });
  useEffect(() => {
    if (!ready || !generation) return;
    let live = true;
    listAnimations(generation).then((data) => live && setState({ data, error: "" }), (e: Error) => live && setState((s) => ({ ...s, error: e.message })));
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return state;
}

export const animationDoc = (path: string) => `animation:${path}`;  // of the game
export const myAnimationDoc = (id: string) => `myanimation:${id}`;  // of the mod

const groups: Record<string, { label: string }> = {
  walk: { label: "Walking and turning" }, stand: { label: "Standing around" }, sit: { label: "Sitting" }, change: { label: "Sitting down and getting up" },
  talk: { label: "Talking" }, gesture: { label: "Gestures" }, work: { label: "At work" }, face: { label: "Face" }, other: { label: "Other" },
};
export const groupOrder = ["walk", "stand", "sit", "change", "talk", "gesture", "work", "face", "other"];
export const groupLabel = (g: string) => t((groups[g] ?? groups.other).label);

// the words of the game's names
const words: Record<string, { label: string }> = {
  stand: { label: "standing" }, sit: { label: "sitting" }, idle: { label: "waiting" }, conversation: { label: "talking" }, walking: { label: "walking" },
  walkingslow: { label: "walking slowly" }, running: { label: "running" }, turnleft90: { label: "turn left" }, turnright90: { label: "turn right" },
  turnleft180: { label: "turn round to the left" }, turnright180: { label: "turn round to the right" }, climbup: { label: "climb up" }, climbdown: { label: "climb down" },
  blink: { label: "blink" }, eyesclosed: { label: "eyes closed" }, smile: { label: "smile" }, angry: { label: "angry" }, anger: { label: "angry" }, sad: { label: "sad" },
  fear: { label: "afraid" }, laugh: { label: "laugh" }, cold: { label: "cold" }, cruel: { label: "cruel" }, dumb: { label: "dull" }, excuse: { label: "excuse" }, warm: { label: "warm" },
  crossarms: { label: "arms crossed" }, disapproval: { label: "disapproval" }, facepalm: { label: "facepalm" }, gesticulate: { label: "gesture while speaking" },
  lookdown: { label: "look down" }, lookup: { label: "look up" }, nod: { label: "nod" }, punchhand: { label: "fist in hand" }, punchfist: { label: "fist in hand" },
  rolleyes: { label: "roll the eyes" }, roleeyes: { label: "roll the eyes" }, scratchhead: { label: "scratch the head" }, shrug: { label: "shrug" }, thinking: { label: "thinking" },
  tran: { label: "from" }, marshal: { label: "landing signals" }, terminal: { label: "at a terminal" }, sitterminal: { label: "at a terminal, sitting" }, standterminal: { label: "at a terminal" },
  busyfront: { label: "busy" }, busyleft: { label: "busy, left" }, busyright: { label: "busy, right" }, sitpilot: { label: "piloting" }, piloting: { label: "" },
  standcaptain: { label: "captain's pose" }, toolcrouch: { label: "crouching with a tool" }, toolstand: { label: "standing with a tool" }, search: { label: "searching" },
  "1htooluse": { label: "using a tool" }, "2htooluse": { label: "using a tool with both hands" }, locker: { label: "locker" }, putin: { label: "put in" }, takeout: { label: "take out" },
  coffeemachine: { label: "coffee machine" }, vending: { label: "vending machine" }, pressbutton: { label: "press a button" }, freeze: { label: "frozen" },
  hover: { label: "hover" }, standby: { label: "stand by" }, land: { label: "land" }, dispatch: { label: "send off" }, lying: { label: "lying" }, drink: { label: "drink" },
  anim: { label: "" }, mix: { label: "" }, right: { label: "right" }, left: { label: "left" }, arm: { label: "arm" }, carry: { label: "carry" },
};
// "anim_stand_idle_03" -> "Standing, waiting 3"
export function animationName(name: string): string {
  // ("walking01": the number is glued on)
  const parts = name.toLowerCase().split(/[_\-]+/).filter(Boolean).flatMap((p) => /^([a-z]+?)(\d+)$/.exec(p)?.slice(1) ?? [p]);
  let number = "";
  const said: string[] = [];
  for (const p of parts) {
    if (/^\d+$/.test(p)) {
      number = String(Number(p));
      continue;
    }
    const w = words[p] ? t(words[p].label) : p;
    if (w && !said.includes(w)) said.push(w);
  }
  const text = said.join(", ") || name;
  return text.charAt(0).toUpperCase() + text.slice(1) + (number && number !== "1" ? " " + number : "");
}
export const fileStem = (path: string) => path.slice(path.lastIndexOf("/") + 1).replace(/\.x[sp]m$/, "");
export const gameAnimationName = (a: GameAnimation) => (a.names.length ? animationName(a.names[0]) : fileStem(a.path));

// who has it: "character_argon_female_01" -> "Argon, female"
const peoples: Record<string, { label: string }> = {
  argon: { label: "Argon" }, teladi: { label: "Teladi" }, paranid: { label: "Paranid" }, split: { label: "Split" }, terran: { label: "Terran" },
  boron: { label: "Boron" }, robot: { label: "Robot" }, male: { label: "male" }, female: { label: "female" }, player: { label: "player" }, deco: { label: "decoration" },
  decoration: { label: "decoration" }, suit: { label: "suit" },
};
export function kindName(component: string): string {
  const said = component.replace(/^character_/, "").split("_").filter((w) => !/^\d+$/.test(w)).map((w) => (peoples[w] ? t(peoples[w].label) : w));
  return said.join(", ");
}
export const whoHasIt = (a: GameAnimation) => [...new Set(a.components.map(kindName))].join("; ");

// what a sequence is for: "idle/stand" -> "waiting, standing"
export const askedName = (asked: string) => asked.split("/").map(animationName).join(" \u2013 ");

export interface Preview {
  clip?: PackedClip;
  clips?: string[];
  face?: boolean;
  whole?: number;
  fitted?: boolean;
  scale?: number;
  slide?: number;
  travel?: number;
  gameTravel?: number;
  gameDuration?: number;
  hasFace?: boolean;
  hasBody?: boolean;
  lost?: string[];
  bones?: { source: string; target: string }[];
  unusedShapes?: string[];
  notes?: Message[];
  script?: string;
  gameBones?: string[];
  error?: Message;
}
