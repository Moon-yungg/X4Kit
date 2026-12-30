// Who looks for something of a mod that is not loaded finds nothing: the search says so, and why
import { folded } from "../folded";
import type { Installed } from "../game";
import { t } from "../i18n";
import { openDocument } from "./workbench";

export function leftWhy({ why, detail = "" }: NonNullable<Installed["left"]>): string {
  if (why === "missing") return t("needs %1, which is not installed", detail);
  if (why === "off") return t("needs %1, which is not loaded either", detail);
  if (why === "ring") return t("its dependencies go round in a circle");
  if (why === "double") return t("the same mod is there twice, the one in the folder %1 counts", detail);
  if (why === "reserved") return t("names beginning with ego_ belong to Egosoft's own extensions");
  if (why === "nested") return t("its folder lies one level too deep: move the folder %1 directly into the extensions folder", detail);
  if (why === "broken") return t("its content.xml cannot be read");
  return t("its files cannot be read");
}

// The mods left out that a search may mean. Their things are not read, so only the mod's own names can match: all words, or, where
// the search found nothing (`empty`), any of them ("Nomad Raider" is a ship of "Enhanced Nomad")
export function notLoaded(installed: readonly Installed[] | undefined, query: string, empty: boolean): Installed[] {
  const words = folded(query).split(/\s+/).filter(Boolean);
  if (!words.length) return [];
  return (installed ?? []).filter((e) => {
    if (e.on) return false;
    const names = folded(`${e.name} ${e.id} ${e.dir}`);
    return words.every((w) => names.includes(w)) || (empty && words.some((w) => w.length > 2 && names.includes(w)));
  });
}

export const whyNotLoaded = (e: Installed) => (e.left ? leftWhy(e.left) : e.game ? t("it is switched off in X4Kit's settings") : t("it is switched off in the game"));

// the settings, at that mod
export function showExtension(id: string) {
  openDocument("settings");
  let tries = 60;
  const look = () => {
    const row = document.querySelector(`[data-extension="${CSS.escape(id)}"]`);
    if (row) row.scrollIntoView({ block: "center" });
    else if (--tries) requestAnimationFrame(look);
  };
  look();
}
