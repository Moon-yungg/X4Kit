// The command registry: menus, the palette and the keys all run the same commands
import { t } from "../i18n";
import { kBackdrops } from "../useEscape";

export interface Command {
  id: string;
  label: string;  // catalog key
  group?: string;  // catalog key, shown before the label in the palette
  glyph?: number;
  shortcut?: string;  // "Ctrl+S"
  also?: string[];  // further keys a browser has for it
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

const typed = /^(text|search|number|email|url|tel|password|date|time|datetime-local|month|week)$/;
const typesIn = (e: Element | null): e is HTMLElement =>
  e instanceof HTMLInputElement ? typed.test(e.type) && !e.readOnly && !e.disabled : e instanceof HTMLTextAreaElement ? !e.readOnly && !e.disabled : e instanceof HTMLElement && e.isContentEditable;
// A field keeps what is typed until it is left or Enter is pressed (ui/Field.tsx): what acts on the whole page takes it
// first. (the code editor hands on every keystroke itself)
export function commitTyping() {
  const at = document.activeElement;
  if (!typesIn(at) || at.closest(".monaco-editor")) return;
  at.blur();
  if (at.isConnected) at.focus({ preventScroll: true });
}

// AltGr (Ctrl+Alt) types characters on many layouts and never runs a command; undo belongs to the field one types in,
// and what lies beneath a dialog rests
export function installKeys(): () => void {
  const keys = (e: KeyboardEvent) => {
    if ((e.ctrlKey && e.altKey) || e.defaultPrevented) return;
    const key = combo(e);
    const c = allCommands().find((x) => x.shortcut === key || x.also?.includes(key));
    if (!c) return;
    const at = e.target instanceof Element ? e.target : null;
    if ((key === "Ctrl+Z" || key === "Ctrl+Y") && (typesIn(at) || at?.closest(".monaco-editor"))) return;
    e.preventDefault();
    if (e.repeat || document.querySelector(kBackdrops)) return;
    commitTyping();
    if (c.enabled?.() ?? true) c.run();
  };
  window.addEventListener("keydown", keys);
  return () => window.removeEventListener("keydown", keys);
}

// The mouse's side buttons go through the tabs as they do through a browser's pages; the page itself has none to go to
export function installSideButtons(step: (by: -1 | 1) => void): () => void {
  const side = (e: MouseEvent) => {
    if (e.button !== 3 && e.button !== 4) return;
    e.preventDefault();
    if (e.type !== "mouseup" || document.pointerLockElement || document.querySelector(kBackdrops)) return;
    commitTyping();
    step(e.button === 3 ? -1 : 1);
  };
  const kinds = ["mousedown", "mouseup", "auxclick"] as const;
  kinds.forEach((k) => window.addEventListener(k, side, true));
  return () => kinds.forEach((k) => window.removeEventListener(k, side, true));
}

// key names as they stand on the user's keyboard
export const shortcutText = (shortcut: string) =>
  shortcut.split("+").map((k) => (k === "Ctrl" ? t("Ctrl") : k === "Shift" ? t("Shift") : k === "ArrowLeft" ? "\u2190" : k === "ArrowRight" ? "\u2192" : k)).join("+");
