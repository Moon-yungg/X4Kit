// "Import from the game": the plans the player drew in the game's own planner, or another file of such plans, as a plan of
// the mod. The game's file is only read (host station.saved, entity.importPlan)
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { useEntities, useRemoved } from "../entities/model";
import { idFrom } from "../entities/newId";
import { gameLanguage, gameState, useGame } from "../game";
import { t } from "../i18n";
import { askForMod } from "../shell/ModDialogs";
import { fail } from "../shell/documents";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, cx, Dialog, plainText, Skeleton, Spinner, TextField } from "../ui";
import { VirtualList } from "../VirtualList";
import "./stations.css";

interface SavedPlan { id: string; name: string; modules: number; missing: string[]; extensions: string[] }
interface PlanFile { file: string; plans: SavedPlan[]; error: string }
type Choice = SavedPlan & { file: string };

const kRow = 36, kShown = 8;  // pixels, rows at once

export function ImportPlan({ onClose }: { onClose: () => void }) {
  const { project } = useGame();
  const [asked, setAsked] = useState("");  // another file than the game's own
  const [files, setFiles] = useState<PlanFile[] | null>(null);
  const [chosen, setChosen] = useState<Choice | null>(null);
  const [name, setName] = useState("");
  const [busy, setBusy] = useState(false);
  const { rows } = useEntities("stationplan"), gone = useRemoved("stationplan");
  useEffect(() => {
    let live = true;
    setFiles(null);
    setChosen(null);
    request<PlanFile[]>("station.saved", { file: asked }).then((f) => live && setFiles(f), (e: Error) => live && (fail(e), setFiles([])));
    return () => {
      live = false;
    };
  }, [asked]);
  const plans = (files ?? []).flatMap((f) => f.plans.map((p): Choice => ({ ...p, file: f.file })));
  const broken = files?.find((f) => f.error), titled = name.trim();
  const pick = async () => {
    const file = await request<string | null>("dialog.pickFile", { title: t("Choose a file with station plans"), kind: t("Station plans"), patterns: "*.xml" });
    if (file) setAsked(file);
  };
  const run = async () => {
    if (!chosen || (!gameState().project && !(await askForMod()))) return;
    setBusy(true);
    const id = idFrom(`${gameState().project?.id ?? project?.id ?? ""} ${titled}`, [...(rows ?? []), ...gone]);
    untilReloaded(entityDoc("stationplan", id), () => request("entity.importPlan", { kind: "stationplan", file: chosen.file, plan: chosen.id, newId: id, name: titled, lang: gameLanguage() })).then(() => {
      onClose();
      openDocument(entityDoc("stationplan", id));
    }, (e: Error) => {
      setBusy(false);
      fail(e);
    });
  };
  return (
    <Dialog title={t("Import a station plan")} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button data-other-file onClick={() => void pick().catch(fail)} disabled={busy}>{t("Another file")}</Button><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button>
        <Button variant="primary" data-import disabled={!chosen || !titled || busy} onClick={() => void run()}>{busy ? <><Spinner /> {t("Importing")}</> : t("Import")}</Button></>}>
      <p className="form-note">{asked || t("The plans you saved in the game's station planner. The game's file stays as it is.")}</p>
      {!files ? <Skeleton /> : !plans.length ? <p className="form-note">{broken ? broken.error : t("There are no saved plans.")}</p> : (
        <div style={{ height: Math.min(plans.length, kShown) * kRow }}>
          <VirtualList items={plans} rowHeight={kRow} label={t("Station plans")} render={(p) => (
            <button type="button" className={cx("station-row", chosen?.id === p.id && chosen.file === p.file && "station-row-on")} data-saved={p.id} onClick={() => (setChosen(p), setName(plainText(p.name) || p.id))}>
              <span>{plainText(p.name) || p.id}<small>{t("Modules in the station: %1", p.modules)}</small></span>
            </button>
          )} />
        </div>
      )}
      {chosen && <>
        <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} ariaLabel={t("Name")} invalid={!titled} /></div></div>
        {chosen.missing.length > 0 && <p className="form-warning" role="alert" title={chosen.missing.join("\n")}>{t("Left out, because the game does not have them as it is loaded now: %1", chosen.missing.slice(0, 4).join(", ") + (chosen.missing.length > 4 ? " \u2026" : ""))}</p>}
      </>}
    </Dialog>
  );
}
