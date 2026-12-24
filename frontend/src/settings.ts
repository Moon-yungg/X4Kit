// The host's settings (settings.json; host/settings.h) as one shared state: the settings page, the start page's recent
// mods and the new-mod dialog read the same values
import { useEffect, useSyncExternalStore } from "react";
import { request } from "./bridge";

export interface Place {
  folder: string;
  by: "commandLine" | "setting" | "found" | "";
}
export interface Settings {
  recentProjects?: string[];
  author?: string;
  modFolder?: string;
  gameFolder?: string;
  userFolder?: string;
  blenderFolder?: string;
  workshop: boolean;
  mcp: boolean;  // AI programs may work in this window
  updates: boolean;  // X4Kit looks for new versions of itself; on unless switched off
  cli: string;   // x4kit-cli.exe beside X4Kit
  extensions?: Record<string, boolean>;  // X4Kit's own on/off by id; an id left out follows the game
  game: Place;  // the folders in use, and why
  user: Place;
  blender: Place;
}
export type SettingValues = Partial<Record<"author" | "modFolder" | "gameFolder" | "userFolder" | "blenderFolder", string | null>> & { workshop?: boolean; mcp?: boolean; updates?: boolean; recentProjects?: null; extensions?: Record<string, boolean> | null };
export type Refused = "game" | "user" | "blender" | "folder";

let settings: Settings | null = null;
const listeners = new Set<() => void>();
function keep(next: Settings): Settings {
  settings = next;
  listeners.forEach((l) => l());
  return next;
}
export const readSettings = () => request<Settings>("settings.get").then(keep);

// answers when the change is in force: after another game folder that is when the game has been read. Resolves to what
// the host refused, null when it was taken
export async function changeSettings(values: SettingValues): Promise<Refused | null> {
  const answer = await request<Settings | { refused: Refused }>("settings.set", { values });
  if ("refused" in answer) return answer.refused;
  keep(answer);
  return null;
}

// `again`: read once more when it changes (the open mod: opening one adds it to the recent ones)
export function useSettings(again?: unknown): Settings | null {
  useEffect(() => {
    readSettings().catch(() => {});
  }, [again]);
  return useSyncExternalStore((l) => {
    listeners.add(l);
    return () => {
      listeners.delete(l);
    };
  }, () => settings);
}
