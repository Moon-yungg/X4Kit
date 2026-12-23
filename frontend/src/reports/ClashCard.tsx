// Two clusters in one place of the map: which, whose, and the way to take one of them out. In the mod check and beside
// the map
import { useState } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { showOnMap } from "../map/mapFocus";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { untilReloaded } from "../shell/reload";
import { Button, toast } from "../ui";
import { dropClashNote } from "./startChecks";
import type { Clash, ClashSide } from "./model";
import "./reports.css";

export const clashKey = (c: Clash) => [c.a, c.b].map((s) => `${s.connection}#${s.nth}`).join("|");
const modName = (s: ClashSide) => (s.owner === "" ? t("The game") : s.owner === gameState().project?.id ? t("your mod") : s.mod);

export function ClashCard({ clash, onMap }: { clash: Clash; onMap?: boolean }) {
  const [busy, setBusy] = useState(false);
  const takeOut = async (s: ClashSide) => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    try {
      await untilReloaded("map", () => request("report.takeOut", { connection: s.connection, nth: s.nth, lang: gameLanguage() }));
      dropClashNote();
      toast(t("%1 of %2 is off the map. \u201cMy mod\u201d can put it back.", s.name, modName(s)), { severity: "success" });
    } catch (e) {
      fail(e as Error);
    } finally {
      setBusy(false);
    }
  };
  return (
    <div className="clash" data-clash={clashKey(clash)}>
      <div className="clash-title">
        <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Warning)}</span>
        {clash.same ? t("The same cluster twice") : t("Two clusters in one place")}
      </div>
      {[clash.a, clash.b].map((s) => (
        <div key={`${s.connection}#${s.nth}`} className="clash-side">
          <div className="clash-name" title={s.connection}>{s.name}</div>
          <div className="clash-mod">{t("from: %1", modName(s))}</div>
          {s.removable && <Button icon={Glyph.Delete} disabled={busy} data-take-out={s.connection} onClick={() => void takeOut(s)}>{t("Take out this one")}</Button>}
        </div>
      ))}
      <p className="form-note">{t("The other mods stay as they are: your mod takes the cluster off the map, with its gates and stations, and loads after that mod.")}</p>
      {!onMap && <Button variant="quiet" icon={Glyph.Location} onClick={() => (dropClashNote(), showOnMap(clash.a.macro))}>{t("Show on the map")}</Button>}
    </div>
  );
}
