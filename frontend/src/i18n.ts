// UI text from i18n/locales/<language>.json (copied to bin/web/locales). Every key exists in every language.
import { useSyncExternalStore } from "react";
import { readView, writeView } from "./services/viewState";

// every language X4 has texts in (t/0001-lNNN.xml; its menu, libraries/languages.xml, leaves out tr, bg and uk, which are
// unfinished there): the catalog's name, the language in itself, X4's own number for it
export const languageList = [
  { id: "en", name: "English", game: 44 },
  { id: "de", name: "Deutsch", game: 49 },
  { id: "fr", name: "Fran\u00E7ais", game: 33 },
  { id: "it", name: "Italiano", game: 39 },
  { id: "es", name: "Espa\u00F1ol", game: 34 },
  { id: "pt-BR", name: "Portugu\u00EAs (Brasil)", game: 55 },
  { id: "pl", name: "Polski", game: 48 },
  { id: "cs", name: "\u010Ce\u0161tina", game: 42 },
  { id: "ru", name: "\u0420\u0443\u0441\u0441\u043A\u0438\u0439", game: 7 },
  { id: "uk", name: "\u0423\u043A\u0440\u0430\u0457\u043D\u0441\u044C\u043A\u0430", game: 380 },
  { id: "bg", name: "\u0411\u044A\u043B\u0433\u0430\u0440\u0441\u043A\u0438", game: 359 },
  { id: "tr", name: "T\u00FCrk\u00E7e", game: 90 },
  { id: "zh-CN", name: "\u7B80\u4F53\u4E2D\u6587", game: 86 },
  { id: "zh-TW", name: "\u7E41\u9AD4\u4E2D\u6587", game: 88 },
  { id: "ja", name: "\u65E5\u672C\u8A9E", game: 81 },
  { id: "ko", name: "\uD55C\uAD6D\uC5B4", game: 82 },
] as const;
export type Language = (typeof languageList)[number]["id"];
const known = (id: string): id is Language => languageList.some((l) => l.id === id);

let catalog: Record<string, string> = {};
let version = 0;
const subscribers = new Set<() => void>();

// what the user chose (Settings), kept in the page's storage; "system": the system's language when X4Kit has it
export type LanguageSetting = Language | "system";
export function languageSetting(): LanguageSetting {
  const kept = readView<string>("language", "system");
  return known(kept) ? kept : "system";
}
export async function setLanguage(next: LanguageSetting): Promise<void> {
  writeView("language", next);
  await loadLanguage(pickLanguage());
}

export function pickLanguage(): Language {
  const chosen = languageSetting();
  if (chosen !== "system") return chosen;
  return nearestLanguage(navigator.languages?.length ? navigator.languages : [navigator.language]);
}

// the first of the wanted languages X4Kit has, whatever the country ("es-MX" is es, "pt-PT" pt-BR); Chinese goes by its script
export function nearestLanguage(wanted: readonly string[]): Language {
  for (const tag of wanted) {
    const [base] = tag.toLowerCase().split("-");
    if (base === "zh") return /hant|tw|hk|mo/i.test(tag.slice(2)) ? "zh-TW" : "zh-CN";
    const found = languageList.find((l) => l.id.toLowerCase().split("-")[0] === base);
    if (found) return found.id;
  }
  return "en";
}

// the language of what comes from the game (ships, wares, sectors ...): X4's number, or "page": the one of X4Kit's own texts
export type GameLanguageSetting = number | "page";
export function gameLanguageSetting(): GameLanguageSetting {
  const kept = readView<GameLanguageSetting>("gameLanguage", "page");
  return languageList.some((l) => l.game === kept) ? kept : "page";
}
export function setGameLanguage(next: GameLanguageSetting): void {
  writeView("gameLanguage", next);
  version++;
  subscribers.forEach((s) => s());
}
export function gameLanguage(): number {
  const chosen = gameLanguageSetting();
  return chosen !== "page" ? chosen : (languageList.find((l) => l.id === document.documentElement.lang)?.game ?? 44);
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
