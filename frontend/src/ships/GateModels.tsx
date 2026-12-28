// What gates and accelerators look like, a category of its own in "Universe": the list in the side bar and a page for each. Own ones are
// made of a 3D model (ShipImport.tsx, kind "gatemodel"; docs/MODELS.md) and chosen here (ModelUses.tsx) or on a sector's page
// (map/SectorView.tsx). So are the signs, entrances and exits of highways
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { openInBlender, readModelAgain } from "../blender";
import { request } from "../bridge";
import { discard, isSaving, redo, undo, useDraft } from "../entities/drafts";
import { folded } from "../folded";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { glyph, Glyph } from "../icons";
import { fail, saveDocument } from "../shell/documents";
import { askRemoval } from "../shell/questions";
import { closeDocument, openDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, IconButton, SearchField, Skeleton, toast, Toolbar, ToolbarSpacer } from "../ui";
import { VirtualList } from "../VirtualList";
import { ModelUses } from "./ModelUses";
import { importDoc } from "./ShipImport";

const kindName = (kind: string) => ({ gate: t("Jump gate"), accelerator: t("Accelerator"), highwaysign: t("Highway sign"), highwayentry: t("Highway entrance"), highwayexit: t("Highway exit") } as Record<string, string>)[kind] ?? kind;

const ModelView = lazy(() => import("../ModelView"));

export const gateModelDoc = (macro: string) => `gatemodel:${macro}`;

interface GateModel {
  macro: string;
  name: string;
  kind: string;  // what it is for: gate, accelerator, highwaysign, highwayentry, highwayexit
  mine?: { id: string; source: string; state: "same" | "changed" | "missing" };
}

function useGateModels() {
  const project = useGame().project;
  const generation = useGeneration();
  const [models, setModels] = useState<GateModel[] | null>(null);
  const [error, setError] = useState("");
  useEffect(() => {
    let live = true;
    setError("");
    Promise.all([
      request<{ macro: string; name: string; size: string }[]>("ship.templates", { kind: "gatemodel", lang: gameLanguage() }),
      project ? request<{ id: string; ware: string; source: string; state: "same" | "changed" | "missing"; options: { name: string } }[]>("ship.list", { kind: "gatemodel" }) : [],
    ]).then(([game, own]) => live && setModels([
      ...own.map((s) => ({ macro: `${s.ware}_macro`, name: s.options.name || s.id, kind: s.ware.split("_")[0], mine: { id: s.id, source: s.source, state: s.state } })),
      ...game.map((g) => ({ macro: g.macro, name: t(g.name), kind: g.size })),
    ]), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [project, generation]);
  return { models, error };
}

export function GateModelList() {
  const { models, error } = useGateModels();
  const { active } = useWorkbench();
  const [query, setQuery] = useState("");
  const list = useRef<HTMLDivElement>(null);
  const rows = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = (models ?? []).filter((m) => words.every((w) => folded(`${m.name} ${m.macro}`).includes(w)));
    const game = (...kinds: string[]) => hits.filter((m) => !m.mine && kinds.includes(m.kind));
    return [[t("Own"), hits.filter((m) => m.mine)] as const, [t("Gates"), game("gate")] as const, [t("Accelerators"), game("accelerator")] as const, [t("Highway signs"), game("highwaysign")] as const, [t("Highway entrances and exits"), game("highwayentry", "highwayexit")] as const]
      .flatMap(([head, of]): ({ head: string; count: number } | GateModel)[] => (of.length ? [{ head, count: of.length }, ...of] : []));
  }, [models, query]);
  return (
    <div className="pad-list" ref={list} data-gate-list>
      <div className="ship-new"><Button icon={Glyph.Import} variant="primary" onClick={() => openDocument(importDoc("gatemodel", "new"))}>{t("Import a model")}</Button></div>
      <div className="nav-search"><SearchField value={query} onChange={setQuery} placeholder={t("Search gates and highway models")} list={list} /></div>
      {error ? <ErrorState title={t("The list could not be read")} error={error} /> : !models ? <Skeleton /> : !rows.length ? <EmptyState title={t("Nothing found")} />
        : <VirtualList label={t("Gates and highways")} items={rows} rowHeight={36} render={(r) => ("head" in r
          ? <div className="interiors-head">{r.head}<span className="nav-count">{r.count}</span></div>
          : (
            <button type="button" className={cx("interiors-row pad-row", active === gateModelDoc(r.macro) && "interiors-row-active")} data-gatemodel={r.macro} title={r.macro} onClick={() => openDocument(gateModelDoc(r.macro), { preview: true })}>
              <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Routes)}</span>
              <span className="pad-name">{r.name}</span>
            </button>
          ))} />}
    </div>
  );
}

export function GateModelPage({ macro }: { macro: string }) {
  const { models, error } = useGateModels();
  const generation = useGeneration();
  const [busy, setBusy] = useState(false);
  const doc = gateModelDoc(macro), draft = useDraft(doc), dirty = Object.keys(draft.changes).length > 0;
  const model = models?.find((m) => m.macro.toLowerCase() === macro.toLowerCase());
  if (error) return <ErrorState title={t("The list could not be read")} error={error} />;
  if (!models) return <Skeleton />;
  if (!model) return <EmptyState title={t("This gate model is not there any more")} />;
  const { mine, name } = model;
  const save = async () => {
    const folder = await request<string | null>("dialog.pickFolder", { title: t("Where should the model go?") });
    if (!folder) return;
    const r = await request<{ file: string }>("ship.export", { kind: "gatemodel", ware: model.macro, folder });
    toast(t("Saved: %1", r.file), { severity: "success", duration: 0 });
  };
  const remove = async () => {
    if (!mine || !(await askRemoval(name))) return;
    setBusy(true);
    try {
      await request("ship.remove", { kind: "gatemodel", id: mine.id, lang: gameLanguage() });
      discard(gateModelDoc(macro));
      closeDocument(gateModelDoc(macro));
      toast(t("%1 was removed from your mod", name), { severity: "success" });
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    }
  };
  return (
    <div className="pad-page">
      <Toolbar label={name} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || busy || isSaving()} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        {mine ? <>
          <Button icon={Glyph.Edit} disabled={busy} onClick={() => openDocument(importDoc("gatemodel", mine.id))}>{t("Edit")}</Button>
          {mine.state !== "missing" && <Button icon={Glyph.Cube} disabled={busy} onClick={() => void openInBlender(mine.source).catch(fail)}>{t("Open in Blender")}</Button>}
          {mine.state === "changed" && <Button icon={Glyph.Refresh} disabled={busy} onClick={() => {
            setBusy(true);
            readModelAgain("gatemodel", mine.id, name).catch(fail).finally(() => setBusy(false));
          }}>{t("Read again")}</Button>}
          {mine.state === "missing" && <span className="form-note">{t("The file is gone")}</span>}
        </> : <>
          <Button icon={Glyph.Add} onClick={() => openDocument(importDoc("gatemodel", `new@${model.macro}`))}>{t("Build one like it")}</Button>
          <Button icon={Glyph.Save} onClick={() => void save().catch(fail)}>{t("Save as a 3D model\u2026")}</Button>
        </>}
        <ToolbarSpacer />
        {mine && <Button variant="quiet" icon={Glyph.Delete} disabled={busy} onClick={() => void remove()}>{t("Remove")}</Button>}
      </Toolbar>
      <header className="entity-head"><div className="entity-title">
        <h1>{name}</h1>
        <div className="entity-sub">{kindName(model.kind)}</div>
      </div></header>
      <div className="pad-page-body">
        <div className="pad-page-view"><Suspense fallback={<Skeleton />}><ModelView name={model.macro} generation={mine ? generation : 0} panel={false} /></Suspense></div>
        <ModelUses macro={model.macro} accelerator={model.kind === "accelerator"} />
      </div>
    </div>
  );
}
