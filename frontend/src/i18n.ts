// UI text from i18n/locales/<language>.json (copied to bin/web/locales). Every key exists in every language.
import { useSyncExternalStore } from "react";
import { readView, writeView } from "./services/viewState";

export const languages = ["en", "de"] as const;
export type Language = (typeof languages)[number];

let catalog: Record<string, string> = {};
let version = 0;
const subscribers = new Set<() => void>();

// what the user chose (Settings), kept in the page's storage; "system": Windows' language when X4Kit has it
export type LanguageSetting = Language | "system";
export function languageSetting(): LanguageSetting {
  const kept = readView<string>("language", "system");
  return (languages as readonly string[]).includes(kept) ? (kept as Language) : "system";
}
export async function setLanguage(next: LanguageSetting): Promise<void> {
  writeView("language", next);
  await loadLanguage(pickLanguage());
}

export function pickLanguage(): Language {
  const chosen = languageSetting();
  if (chosen !== "system") return chosen;
  const nav = navigator.language.toLowerCase();
  return (languages.find((l) => nav.startsWith(l)) ?? "en") as Language;
}

export async function loadLanguage(lang: Language): Promise<void> {
  const res = await fetch(`locales/${lang}.json`);
  catalog = await res.json();
  document.documentElement.lang = lang;
  version++;
  subscribers.forEach((s) => s());
}

// hears of every language change after it is in force
export const onLanguage = (l: () => void) => void subscribers.add(l);

// for tests and the catalog check
export function setCatalog(c: Record<string, string>): void {
  catalog = c;
  version++;
  subscribers.forEach((s) => s());
}

// "{name}" placeholders are filled from args; a missing key shows itself, so gaps are visible
// a count of exactly 1 (args n or total) uses "<key>.one" when the catalog has it: "1 Datei", not "1 Dateien"
// Two kinds of keys: the English text itself with %1, %2 ("Save", "Load %1"; as CDKit's, English needs no entry), and
// the older dotted ids with {name} placeholders.
type Arg = string | number;
export function t(key: string, first?: Record<string, Arg> | Arg, ...rest: Arg[]): string {
  if (typeof first !== "object") {
    const all = first === undefined ? [] : [first, ...rest];
    return (catalog[key] || key).replace(/%(\d)/g, (m, n: string) => (all[Number(n) - 1] === undefined ? m : String(all[Number(n) - 1])));
  }
  const args = first;
  const one = (args.n === 1 || args.total === 1) && catalog[`${key}.one`] !== undefined;
  const text = (one ? catalog[`${key}.one`] : catalog[key]) ?? key;
  return text.replace(/\{(\w+)\}/g, (_, k: string) => (k in args ? String(args[k]) : `{${k}}`));
}

// re-render on a language change
export function useLanguage(): number {
  return useSyncExternalStore(
    (cb) => {
      subscribers.add(cb);
      return () => subscribers.delete(cb);
    },
    () => version,
  );
}
