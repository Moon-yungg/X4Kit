// The ships the mod imported, above the ships area's list: which file each came from, whether it changed since, and
// reading it again (host ship.list, ship.reimport)
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, IconButton, toast } from "../ui";

interface Mine {
  id: string;
  ware: string;
  source: string;
  state: "same" | "changed" | "missing";
  options: { name: string };
}

export function MyShips() {
  const project = useGame().project;
  const generation = useGeneration();
  const [mine, setMine] = useState<Mine[]>([]);
  const [busy, setBusy] = useState("");
  useEffect(() => {
    if (!project) return setMine([]);
    request<Mine[]>("ship.list").then(setMine, () => setMine([]));
  }, [project, generation]);
  if (!mine.length) return null;
  return (
    <div className="ship-mine" aria-label={t("Your imported ships")}>
      {mine.map((s) => (
        <div key={s.id} className="ship-mine-row">
          <button type="button" className="ship-mine-name" onClick={() => openDocument(entityDoc("ship", s.ware))} title={s.source}>{s.options.name || s.id}</button>
          {s.state === "changed" && (
            <Button icon={Glyph.Refresh} disabled={!!busy} onClick={() => {
              setBusy(s.id);
              request("ship.reimport", { id: s.id }).then(() => toast(t("%1 was read again", s.options.name || s.id), { severity: "success" }), fail).finally(() => setBusy(""));
            }}>{t("Read again")}</Button>
          )}
          {s.state === "missing" && <span className="form-note">{t("The file is gone")}</span>}
          <IconButton icon={Glyph.Edit} label={t("Change the import")} onClick={() => openDocument("newship:" + s.id)} />
        </div>
      ))}
    </div>
  );
}
