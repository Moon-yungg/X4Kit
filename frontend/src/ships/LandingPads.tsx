// Landing pads as a category of their own in "Ships and equipment": the list in the side bar and a page for each. One of the game is the
// beginning of an own one; an own one is changed, opened in Blender and removed here (ShipImport.tsx, kind "pad"; docs/MODELS.md)
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { openInBlender, readModelAgain } from "../blender";
import { request } from "../bridge";
import { textValue, useSummary, type Row } from "../entities/model";
import type { ModelScene } from "../modelScene";
import { useViewState } from "../services/viewState";
import { EntityIcon } from "../entities/EntityIcon";
import { EntityPicker } from "../entities/EntityPicker";
import { padHolds, padTitle, usePadList } from "../entities/usePadList";
import { baysOf, canPoint, cellsOf, flightsIn, hasOwnWays, movedInModel, pointAt, pointName, spotsIn, wayKeys, waysOf, type Pad, type Ways } from "../entities/padRows";
import { useHold, WayFields } from "../entities/Pads";
import { folded } from "../folded";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { GameIcon } from "../GameIcon";
import { glyph, Glyph } from "../icons";
import { discard, forgetSaved, isDirty, justSaved, redo, registerSaver, setFields, undo, useDraft, useSaving } from "../entities/drafts";
import { fail, saveDocument } from "../shell/documents";
import { askRemoval } from "../shell/questions";
import { closeDocument, openDocument, useWorkbench } from "../shell/workbench";
import { Button, Checkbox, cx, EmptyState, IconButton, ValueButton, ErrorState, SearchField, SidePane, Skeleton, toast, Toolbar, ToolbarSpacer } from "../ui";
import { VirtualList } from "../VirtualList";
import { importDoc } from "./ShipImport";

const ModelView = lazy(() => import("../ModelView"));

export const padDoc = (macro: string) => `landingpad:${macro}`;
export const newPadDoc = (like = "") => importDoc("pad", like ? `new@${like}` : "new");
const idOf = (macro: string) => macro.replace(/^pad_own_[a-z]+_/, "").replace(/_macro$/, "");

// (a ship's group names its size: "Small (S)")
const lands = (pad: Pad, group = "") => (["s", "m"] as const).some((s) => baysOf(pad, s) && group.includes(`(${s.toUpperCase()})`));

// by name, those of one ship by what lands there
const nameOf = (p: Pad) => (p.own ? padTitle(p) : p.ship);
const named = (pads: Pad[]) => pads.sort((a, b) => nameOf(a).localeCompare(nameOf(b), undefined, { numeric: true }) || padHolds(a).localeCompare(padHolds(b)) || a.macro.localeCompare(b.macro));

export function PadList() {
  const { pads, error } = usePadList();
  const { active } = useWorkbench();
  const [query, setQuery] = useState("");
  const list = useRef<HTMLDivElement>(null);
  const rows = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = (pads ?? []).filter((p) => words.every((w) => folded(`${p.title} ${p.ship} ${p.macro} ${padHolds(p)}`).includes(w)));
    const lent = (s: boolean, m: boolean) => named(hits.filter((p) => !p.own && !!baysOf(p, "s") === s && !!baysOf(p, "m") === m));
    return [[t("Own"), named(hits.filter((p) => p.own))] as const, [t("Small (S)"), lent(true, false)] as const, [t("Medium (M)"), lent(false, true)] as const,
      [t("Small and medium (S, M)"), lent(true, true)] as const, [t("Other sizes"), lent(false, false)] as const]
      .flatMap(([head, of]): ({ head: string; count: number } | Pad)[] => (of.length ? [{ head, count: of.length }, ...of] : []));
  }, [pads, query]);
  return (
    <div className="pad-list" ref={list} data-pad-list>
      <div className="ship-new"><Button icon={Glyph.Add} variant="primary" onClick={() => openDocument(newPadDoc())}>{t("New landing pad")}</Button></div>
      <div className="nav-search"><SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Landing pads"))} list={list} /></div>
      {error ? <ErrorState title={t("The list could not be read")} error={error} /> : !pads ? <Skeleton /> : !rows.length ? <EmptyState title={t("Nothing found")} />
        : <VirtualList label={t("Landing pads")} items={rows} rowHeight={36} render={(r) => ("head" in r
          ? <div className="interiors-head">{r.head}<span className="nav-count">{r.count}</span></div>
          : (
            <button type="button" className={cx("interiors-row pad-row", active === padDoc(r.macro) && "interiors-row-active")} data-landingpad={r.macro} title={r.macro} onClick={() => openDocument(padDoc(r.macro), { preview: true })}>
              <span className="entity-icon"><GameIcon name={r.shipMacro && `ship_${r.shipMacro}`} size={28} fallbackGlyph={Glyph.Download} /></span>
              <span className="pad-name">{nameOf(r)}</span>
              {!r.seen && <span className="ui-glyph pad-unseen" role="img" aria-label={t("Invisible")} title={t("Invisible")}>{glyph(Glyph.EyeOff)}</span>}
              {(["s", "m"] as const).map((size) => {
                const n = baysOf(r, size);
                return <span key={size} className={cx("pad-size", !n && "pad-size-none")} aria-hidden={!n || undefined}>{n ? `${n} \u00D7 ${size.toUpperCase()}` : ""}</span>;
              })}
            </button>
          ))} />}
    </div>
  );
}

registerSaver("landingpad", (doc, changes) => request("pad.save", { macro: doc.slice(padDoc("").length), changes }));

// Where ships come to a pad of the game and leave it, for all ships that have it: what the mod has of it and what is unsaved (EntityStore::PadPoints)
function usePoints(macro: string, wanted: boolean) {
  const doc = padDoc(macro), draft = useDraft(doc), generation = useGeneration();
  const [mod, setMod] = useState<Row | null>(null);
  useEffect(() => {
    if (!wanted) return setMod(null);
    let live = true;
    request<Record<string, string> | null>("pad.points", { macro }).then((p) => live && (forgetSaved(doc), setMod(p && Object.fromEntries(wayKeys.map((k) => [k, textValue(p[k])])))), fail);
    return () => {
      live = false;
    };
  }, [macro, doc, wanted, generation]);
  const after = justSaved(doc);
  const row = useMemo<Row | null>(() => mod && { ...mod, ...after, ...draft.changes }, [mod, after, draft.changes]);
  const set = (next: Row) => mod && setFields(doc, wayKeys.map((key) => ({ key, value: next[key], saved: after?.[key] ?? mod[key] })));
  return { row, set, draft };
}
const kNoTurns = new Map();
const kUpright = [0, 0, 0, 1] as [number, number, number, number];

export function LandingPadPage({ macro }: { macro: string }) {
  const { pads, error } = usePadList();
  const generation = useGeneration();
  const pad = pads?.find((p) => p.macro.toLowerCase() === macro.toLowerCase());
  const [mine, setMine] = useState<{ source: string; state: string } | null>(null);
  const [busy, setBusy] = useState(false);
  const [ship, setShip] = useViewState(`landingpad.ship.${pad ? padHolds(pad).replace(/[^SM]/g, "") : ""}`, "");  // (the next pad of these sizes shows it, too)
  const [picking, setPicking] = useState(false);
  const landed = useSummary("ship", ship || undefined);
  const equip = useMemo(() => (landed?.macro ? { x4kit_ship: landed.macro } : undefined), [landed?.macro]);
  const [points, setPoints] = useViewState("landingpad.points", true);
  // (an own one has its points on the page it is made on)
  const editable = canPoint(pad) && !pad.own ? pad : undefined;
  const { row, set, draft } = usePoints(macro, !!editable);
  const hold = useHold(), saving = useSaving(), bay = points ? hold.of(editable) : -1;
  const scene = useRef<ModelScene | null>(null);
  const onScene = useMemo(() => (s: ModelScene | null) => void (scene.current = s), []);
  const ways = useMemo(() => pad && waysOf(row ?? {}, pad), [pad, row]);
  const flights = useMemo(() => (pad && points ? flightsIn(pad, ways, bay) : undefined), [pad, ways, points, bay]);
  const spots = useMemo(() => (editable && row && ways && points ? spotsIn(editable, ways, bay).map((s) => ({ ...s, at: s.at as [number, number, number], name: pointName("", s.key) })) : []), [editable, row, ways, points, bay]);
  const held = spots.find((s) => s.key === hold.point);
  const marks = useMemo(() => spots.filter((s) => s !== held), [spots, held]);
  const mount = useMemo(() => (held ? { name: held.name, at: held.at, turn: kUpright, still: true } : null), [held]);
  const put = (next: Ways) => set(cellsOf(next, editable!));
  const movedAt = (name: string, at: [number, number, number]) => movedInModel(ways!, editable!, pointAt(name)![1], at, hold.all);
  const kinds = new Set(flights?.map((f) => f.kind));
  const id = idOf(macro), own = !!pad?.own;
  useEffect(() => {
    if (!own) return;
    let live = true;
    request<{ id: string; source: string; state: string }[]>("ship.list", { kind: "pad" }).then((all) => live && setMine(all.find((s) => s.id === id) ?? null), () => {});
    return () => {
      live = false;
    };
  }, [own, id, generation]);
  if (error) return <ErrorState title={t("The list could not be read")} error={error} />;
  if (!pads) return <Skeleton />;
  if (!pad) return <EmptyState title={t("This landing pad is not there any more")} />;
  const title = own ? padTitle(pad) : t("Landing pad of %1", pad.ship);
  const save = async () => {
    const folder = await request<string | null>("dialog.pickFolder", { title: t("Where should the model go?") });
    if (!folder) return;
    const r = await request<{ file: string }>("ship.export", { kind: "pad", ware: pad.macro, folder, whole: true });
    toast(t("Saved: %1", r.file), { severity: "success", duration: 0 });
  };
  const remove = async () => {
    if (!(await askRemoval(title))) return;
    setBusy(true);
    try {
      await request("ship.remove", { kind: "pad", id, lang: gameLanguage() });
      discard(padDoc(macro));
      closeDocument(padDoc(macro));
      toast(t("%1 was removed from your mod", title), { severity: "success" });
    } catch (e) {
      fail(e as Error);
      setBusy(false);
    }
  };
  return (
    <div className="pad-page">
      <Toolbar label={title} className="entity-toolbar">
        {own ? <>
          <Button icon={Glyph.Edit} variant="primary" disabled={busy} onClick={() => openDocument(importDoc("pad", id))}>{t("Edit")}</Button>
          {mine?.source && mine.state !== "missing" && <Button icon={Glyph.Cube} disabled={busy} onClick={() => void openInBlender(mine.source).catch(fail)}>{t("Open in Blender")}</Button>}
          {mine?.state === "changed" && <Button icon={Glyph.Refresh} disabled={busy} onClick={() => {
            setBusy(true);
            readModelAgain("pad", id, title).catch(fail).finally(() => setBusy(false));
          }}>{t("Read again")}</Button>}
          {mine?.source && mine.state === "missing" && <span className="form-note">{t("The file is gone")}</span>}
        </> : <>
          {editable && <>
            <Button icon={Glyph.Save} variant="primary" disabled={saving || !isDirty(padDoc(macro))} onClick={() => void saveDocument(padDoc(macro))}>{t("Save")}</Button>
            <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={saving || !draft.past.length} onClick={() => undo(padDoc(macro))} />
            <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={saving || !draft.future.length} onClick={() => redo(padDoc(macro))} />
          </>}
          <Button icon={Glyph.Add} onClick={() => openDocument(newPadDoc(pad.macro))}>{t("Build one like it")}</Button>
          <Button icon={Glyph.Cube} onClick={() => void save().catch(fail)}>{t("Save as a 3D model\u2026")}</Button>
        </>}
        <ToolbarSpacer />
        {own && <Button variant="quiet" icon={Glyph.Delete} disabled={busy} onClick={() => void remove()}>{t("Remove")}</Button>}
      </Toolbar>
      <header className="entity-head"><div className="entity-title">
        <h1>{title}</h1>
        <div className="entity-sub">{[padHolds(pad), pad.ships ? t("Ships with it: %1", pad.ships) : t("Choose it on a ship's page under Landing pads"), !pad.seen && t("Invisible")].filter(Boolean).join(" \u00B7 ")}</div>
      </div></header>
      <div className="form-row"><span className="form-label">{t("Ship on it")}</span><div className="form-control">
        <ValueButton className="ref-value" aria-label={t("Ship on it")} data-landed onClick={() => setPicking(true)}>
          {landed && <EntityIcon kind="ship" icon={landed.icon} />}<span>{landed?.name ?? t("none")}</span>
        </ValueButton>
        {landed && <IconButton icon={Glyph.Delete} label={t("Without a ship")} onClick={() => setShip("")} />}
        <Checkbox checked={points} onChange={setPoints} label={t("Show landing points")} />
        {([["pad", t("Landing place")], ["arrival", t("Approach point")], ["departure", t("Departure point")], ["path", t("Flight path")]] as const).map(([kind, label]) => kinds.has(kind) && <span key={kind} className={`pad-key pad-key-${kind}`}>{label}</span>)}
      </div></div>
      {picking && <EntityPicker kind="ship" current={landed?.id} size={220} filter={(r) => !!r.macro && lands(pad, r.group)} onCancel={() => setPicking(false)} onPick={(chosen) => (setPicking(false), setShip(chosen))} />}
      <div className="pad-page-body">
        {pad.seen || equip || spots.length ? (
          <div className="pad-page-view"><Suspense fallback={<Skeleton />}><ModelView name={pad.macro} generation={own ? generation : 0 /* (saved points are no other model: the view stays as it is) */} panel={false} equip={equip} flights={flights} marks={marks} mount={mount} onScene={onScene}
            onChoose={(name) => hold.take(pointAt(name)![1])} onPlace={(name, to) => to.at && put(movedAt(name, to.at))} onDragged={(name, to) => {
              if (to.at) scene.current?.setFlights(flightsIn(pad, movedAt(name, to.at), bay));  // (the lines go along)
              return kNoTurns;
            }} /></Suspense></div>
        ) : <EmptyState title={t("Invisible")} />}
        {editable && row && ways && points && (
          <SidePane stateKey="landingpad.points" fallback={360} min={280} max={560} className="pad-page-side">
            <p className="form-note" data-applies>{t("Changes apply to all ships with this pad (%1). For a single ship, change them on its page.", pad.ships)}</p>
            <WayFields hold={hold} pad={editable} ways={ways} put={put}>
              {hasOwnWays(row) && <Button icon={Glyph.Reset} data-reset-ways onClick={() => (hold.setPoint(""), put(waysOf({}, editable)))}>{t("Back to the original")}</Button>}
            </WayFields>
          </SidePane>
        )}
      </div>
    </div>
  );
}
