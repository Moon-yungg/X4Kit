// The game and the open mod as the host reports them ("game" events); `generation` counts finished loads, so views
// know when to read again
import { useSyncExternalStore } from "react";
import { on, request } from "./bridge";
import { onLanguage } from "./i18n";
import type { ProjectInfo } from "./project";

export interface GameState {
  state: "loading" | "ready" | "error";
  folder?: string;
  version?: string;
  extensions?: { id: string; name: string; version: string }[];
  // every extension found: `game` whether the game loads it (your choice in its menu, else its content.xml), `on` whether
  // X4Kit does (its own switch in the settings goes first)
  installed?: { id: string; name: string; description: string; folder: string; game: boolean; on: boolean; egosoft: boolean; project: boolean; workshop: string }[];
  project?: ProjectInfo | null;
  error?: string;
  generation?: number;  // the host's number of this load (shell/reload.ts), not the page's own below
  noGame?: boolean;  // an error because there is no X4 folder
  // the mod open last time is not where it was, or X4Kit ended twice with it and so left it closed
  notice?: { missingProject?: string; failedProject?: string } | null;
}

let game: GameState = { state: "loading" };
let generation = 0;
const listeners = new Set<() => void>();

function set(next: GameState) {
  // a reload after saving keeps the last good data on screen instead of blanking every view
  game = next.state === "loading" && game.state === "ready" ? { ...game, project: next.project ?? game.project } : next;
  if (next.state === "ready") generation++;
  listeners.forEach((l) => l());
}

on<GameState>("game", set);
// the game's names come in the page's language: to every view a new language is a new load
let language = document.documentElement.lang;
onLanguage(() => {
  if (language === document.documentElement.lang) return;
  language = document.documentElement.lang;
  if (!generation) return;
  generation++;
  listeners.forEach((l) => l());
});
export const loadGame = () => request<GameState>("game.state").then(set, () => {});

const subscribe = (l: () => void) => {
  listeners.add(l);
  return () => {
    listeners.delete(l);
  };
};
export const gameState = () => game;
// resolves with the first state that passes, however long the game takes to read
export const gameWhen = (test: (g: GameState) => boolean) =>
  new Promise<GameState>((resolve) => {
    const look = () => {
      if (!test(game)) return;
      stop();
      resolve(game);
    };
    const stop = subscribe(look);
    look();
  });
export const useGame = () => useSyncExternalStore(subscribe, () => game);
export const useGeneration = () => useSyncExternalStore(subscribe, () => generation);

// X4's language ids are telephone country codes
export const gameLanguage = () => (document.documentElement.lang === "de" ? 49 : 44);
