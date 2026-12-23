// What X4Kit looks at by itself once the game is read: clusters of two mods in one place (told once per opened mod), and
// this version's values, kept so that the next update of the game can be compared (docs/REPORTS.md)
import { useEffect } from "react";
import { request } from "../bridge";
import { gameLanguage, useGame } from "../game";
import { t } from "../i18n";
import { showOnMap } from "../map/mapFocus";
import { dismissToast, toast } from "../ui";
import type { Clash } from "./model";

const told = new Set<string>();
let kept = false;
let note = 0;
// what it says has been seen or settled
export const dropClashNote = () => dismissToast(note);
export function useStartChecks() {
  const game = useGame();
  const ready = game.state === "ready", folder = game.project?.folder ?? "";
  useEffect(() => {
    if (!ready) return;
    // (after what the start page and the open tabs ask for)
    const later = setTimeout(() => {
      request<Clash[]>("report.clashes", { lang: gameLanguage() }).then((all) => {
        const fresh = all.filter((c) => !told.has(`${folder}|${c.a.connection}|${c.b.connection}`));
        if (!fresh.length) return;
        for (const c of fresh) told.add(`${folder}|${c.a.connection}|${c.b.connection}`);
        const c = fresh[0], name = (s: Clash["a"]) => s.mod || t("The game");
        note = toast(t("%1 and %2 put a cluster in the same place of the map.", name(c.a), name(c.b)), {
          severity: "warning", duration: 20000, action: { label: t("Show on the map"), run: () => showOnMap(c.a.macro) },
        });
      }, () => {});  // (the mod check says what went wrong)
      if (!kept) request("report.versions", { remember: true }).then(() => (kept = true), () => {});
    }, 4000);
    return () => clearTimeout(later);
  }, [ready, folder]);
}
