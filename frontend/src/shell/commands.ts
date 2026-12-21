// The command registry: menus, the palette and the keys all run the same commands
import { t } from "../i18n";

export interface Command {
  id: string;
  label: string;  // catalog key
  group?: string;  // catalog key, shown before the label in the palette
  glyph?: number;
  shortcut?: string;  // "Ctrl+S"
  enabled?: () => boolean;
  run: () => void;
}
const commands = new Map<string, Command>();
export function registerCommands(list: Command[]) {
  for (const c of list) commands.set(c.id, c);
}
export const allCommands = () => [...commands.values()];
export function runCommand(id: string) {
  const c = commands.get(id);
  if (c && (c.enabled?.() ?? true)) c.run();
}
const combo = (e: KeyboardEvent) =>
  [e.ctrlKey && "Ctrl", e.shiftKey && "Shift", e.altKey && "Alt", e.key.length === 1 ? e.key.toUpperCase() : e.key].filter(Boolean).join("+");

// AltGr (Ctrl+Alt) types characters on many layouts and never runs a command; undo inside the code editor is its own
export function installKeys(): () => void {
  const keys = (e: KeyboardEvent) => {
    if ((e.ctrlKey && e.altKey) || e.defaultPrevented) return;
    const key = combo(e);
    const c = allCommands().find((x) => x.shortcut === key);
    if (!c) return;
    if ((key === "Ctrl+Z" || key === "Ctrl+Y") && (e.target as HTMLElement | null)?.closest?.(".monaco-editor")) return;
    e.preventDefault();
    if (c.enabled?.() ?? true) c.run();
  };
  window.addEventListener("keydown", keys);
  return () => window.removeEventListener("keydown", keys);
}

// key names as they stand on the user's keyboard
export const shortcutText = (shortcut: string) =>
  shortcut.split("+").map((k) => (k === "Ctrl" ? t("Ctrl") : k === "Shift" ? t("Shift") : k)).join("+");
