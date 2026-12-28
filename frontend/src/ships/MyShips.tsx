// The ships, modules, weapons or cockpits the mod imported, above their area's list: which file each came from, whether it changed since, and
// reading it again (host ship.list, ship.reimport)
import { useEffect, useState } from "react";
import { openInBlender, readModelAgain } from "../blender";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, IconButton } from "../ui";
import { importDoc, type OwnKind } from "./ShipImport";

interface Mine {
  id: string;
  ware: string;
  source: string;
  state: "same" | "changed" | "missing";
  options: { name: string };
}

export function MyShips({ kind = "ship" }: { kind?: OwnKind }) {
  const project = useGame().project;
  const generation = useGeneration();
  const [mine, setMine] = useState<Mine[]>([]);
  const [busy, setBusy] = useState("");
  useEffect(() => {
    if (!project) return setMine([]);
    request<Mine[]>("ship.list", { kind }).then(setMine, () => setMine([]));
  }, [project, generation, kind]);
  if (!mine.length) return null;
  return (
    <div className="ship-mine" aria-label={{ ship: t("Your imported ships"), module: t("Your imported modules"), weapon: t("Your imported weapons"), cockpit: t("Your imported cockpits, bridges and rooms"), pad: t("Your landing pads"), gatemodel: t("Your gate models") }[kind]}>
      {mine.map((s) => (
        <div key={s.id} className="ship-mine-row">
          <button type="button" className="ship-mine-name" onClick={() => openDocument(kind === "cockpit" || kind === "pad" || kind === "gatemodel" ? importDoc(kind, s.id) : entityDoc(kind, s.ware))} title={s.source}>{s.options.name || s.id}</button>
          {s.state === "changed" && (
            <Button icon={Glyph.Refresh} disabled={!!busy} onClick={() => {
              setBusy(s.id);
              readModelAgain(kind, s.id, s.options.name || s.id).catch(fail).finally(() => setBusy(""));
            }}>{t("Read again")}</Button>
          )}
          {s.state === "missing" && <span className="form-note">{t("The file is gone")}</span>}
          {s.state !== "missing" && <IconButton icon={Glyph.Cube} label={t("Open in Blender")} onClick={() => void openInBlender(s.source).catch(fail)} />}
          <IconButton icon={Glyph.Edit} label={t("Change the import")} onClick={() => openDocument(importDoc(kind, s.id))} />
        </div>
      ))}
    </div>
  );
}
