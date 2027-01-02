// One entity as a page: who it is, then its sections as cards. The XML stays out of sight ("What gets written" shows
// the patch for those who want it).
import { useCallback, Fragment, lazy, Suspense, useEffect, useMemo, useRef, useState, type ReactNode, type SyntheticEvent } from "react";
import { request } from "../bridge";
import { gameLanguage, gameState, useGame, useGeneration } from "../game";
import { ClusterRemoval } from "../map/ClusterRemoval";
import { SkyRowOfCluster, useClusterSky } from "../map/SkyPicker";
import { askForMod } from "../shell/ModDialogs";
import { showOnMap } from "../map/mapFocus";
import { ClusterView, useClusterPlan } from "../map/ClusterView";
import { SectorView, useSectorPlan } from "../map/SectorView";
import { useMainGalaxy } from "../map/galaxyChoice";
import { t } from "../i18n";
import { fileDoc } from "../fileDraft";
import { Glyph } from "../icons";
import { shortcutText } from "../shell/commands";
import { fail, saveDocument } from "../shell/documents";
import { askRemoval, askTakeOut } from "../shell/questions";
import { reading, untilReloaded, useWorking } from "../shell/reload";
import { closeDocument, openDocument, pinDocument } from "../shell/workbench";
import { Button, Checkbox, cx, Dialog, EmptyState, EntityLink, ErrorState, GameText, IconButton, Picker, plainText, Section, Skeleton, Spinner, TextField, toast, Toolbar, ToolbarSpacer, ToolbarText } from "../ui";
import { canRedo, canUndo, currentValue, discard, endStep, entityDoc, forgetSaved, isDirty, justSaved, redo, refusalOf, setField, setFields, undo, useDraft, useDraftVersion, useSaving } from "./drafts";
import { EffectPreview } from "./EffectView";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { idFrom } from "./newId";
import { Refused } from "./fields";
import { reachOf, SaveNote } from "./InSave";
import { FactionJobs } from "./FactionJobs";
import { FlightCard } from "../ships/FlightCard";
import { ShieldEndurance, ShipEndurance } from "../combat/EnduranceCard";
import { GunCard } from "../combat/GunCard";
import { JobCard } from "../economy/JobCard";
import { ContentsCard, LootCard } from "../economy/LootCard";
import { ProfitCard } from "../economy/ProfitCard";
import { JobShips } from "./JobShips";
import { Buildable, VariantDialog } from "./ShipExtras";
import { madeNew } from "./making";
import { MakingBanner } from "./MakingBanner";
import { EntityPlace } from "./Translations";
import { kindById, plainEntity, sameValue, useEntities, useKinds, useRemoved, type Entity, type Field, type Value } from "./model";
import { startWidgets } from "./starts";
import { PlainFields, RowsWidget, widgets } from "./widgets";
import { ShipView } from "./Mounts";
import type { Mark } from "../modelScene";
import { DrawnModels, isDrawn, marksOf, ModulePlaces, placesIn } from "./Places";
import { PaintPreview } from "./paint";
import { rangeOf } from "./RangeWidget";
import { sameSort, shotFieldShown } from "./ShotWidget";
import { Cards } from "./Cards";
import { UsedBy } from "./uses";

// three.js loads with the first ship that is opened
const ModelView = lazy(() => import("../ModelView"));

export function useEntity(kind: string, id: string) {
  const generation = useGeneration();
  const [state, setState] = useState<{ entity: Entity | null; error: string; missing: boolean }>({ entity: null, error: "", missing: false });
  useEffect(() => {
    if (!id) return;  // (none chosen yet)
    let live = true;
    reading(entityDoc(kind, id), request<Entity | null>("entity.get", { kind, id, lang: gameLanguage() }).then((e) => plainEntity(e, kind))).then(
      (entity) => {
        if (!live) return;
        forgetSaved(entityDoc(kind, id));
        setState({ entity, error: "", missing: !entity });
      },
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [kind, id, generation]);
  return state;
}

// the game's clusters and sectors cannot go: the whole galaxy hangs on them (core, remove_place)
const fixedPlaces = new Set(["cluster", "sector", "terraformingworld"]);

export const restore = (kind: string, id: string, name: string) =>
  untilReloaded(entityDoc(kind, id), () => request("entity.revert", { kind, id, lang: gameLanguage() })).then(() => void toast(t("%1 is back in the game", name), { severity: "success" }), fail);

// a new one: plain, or like a template
// (a kind without a plain one needs a template; `onModel`: from a 3D model instead)
export function NewEntityDialog({ kind, start, onModel, onClose }: { kind: string; start?: { id: string; name: string }; onModel?: () => void; onClose: () => void }) {
  const plain = !!kindById(kind)?.canCreate;
  const [like, setLike] = useState<{ id: string; name: string } | null>(plain ? null : start ?? null);
  const [picking, setPicking] = useState(false);
  const { entity, error } = useEntity(kind, like?.id ?? "");
  const template = like && entity?.summary.id === like.id ? entity : null;
  return (
    <>
      <MakeDialog kind={kind} entity={template} fresh waiting={like ? !template && !error : !plain} onClose={onClose} row={(
          <>{onModel && <div className="form-row"><span className="form-label" /><div className="form-control"><Button icon={Glyph.Import} data-own-model onClick={onModel}>{t("From your own 3D model\u2026")}</Button></div></div>}
          <div className="form-row"><span className="form-label">{plain ? t("Template") : t("Built like")}</span><div className="form-control new-template" data-new-template>
            <Button variant="quiet" onClick={() => setPicking(true)}>{like ? like.name : plain ? t("Without a template") : t("Choose\u2026")}</Button>
            {like && plain && <IconButton icon={Glyph.Cancel} label={t("Without a template")} onClick={() => setLike(null)} />}
          </div></div></>
        )} />
      {picking && <EntityPicker kind={kind} current={like?.id} title={t("Template")} onCancel={() => setPicking(false)} onPick={(id, name) => (setLike({ id, name }), setPicking(false))} />}
    </>
  );
}

export const newLabel = (kind: string) => (kind === "stationplan" ? t("New station plan") : kind === "gamestart" ? t("New game start") : t("New: %1", t(kindById(kind)?.label ?? kind)));

function MakeDialog({ kind, entity, fresh = false, waiting = false, row, onClose }: { kind: string; entity: Entity | null; fresh?: boolean; waiting?: boolean; row?: ReactNode; onClose: () => void }) {
  const { project } = useGame();
  const [name, setName] = useState(fresh || !entity ? "" : t("%1 (copy)", entity.summary.name));
  const [typed, setTyped] = useState(fresh || !entity ? "" : entity.summary.id + "_copy");
  const [busy, setBusy] = useState(false);
  const named = !!kindById(kind)?.sections.some((s) => s.fields.some((f) => f.key === "name"));
  const { rows } = useEntities(kind), gone = useRemoved(kind);
  const id = typed || (fresh ? idFrom(`${project?.id ?? ""} ${name}`, [...(rows ?? []), ...gone]) : "");
  // (macro names are read without regard to capitals: two ids that differ in them only would be one)
  const same = (r: { id: string }) => r.id.toLowerCase() === id.toLowerCase();
  const taken = !!rows?.some(same), removed = gone.some(same);
  const badId = !id ? t("It needs an id.") : !/^[A-Za-z0-9_]+$/.test(id) ? t("Only the letters a to z, digits and _ are possible.")
    : taken ? t("The game or your mod already has something with this id.") : removed ? t("Your mod removed something with this id from the game. Choose another.") : "";
  const badName = named && !name.trim() ? t("It needs a name.") : "";
  const valid = !badId && !badName;
  // a game start: what the copy leaves out
  const start = kind === "gamestart" && !!entity, locked = !!entity?.values.unlock?.rows?.length;
  const [open, setOpen] = useState(true);
  const [scripts, setScripts] = useState(!fresh);  // (they expect the place and ship of the original)
  const without = start ? [...(locked && open ? ["unlock"] : []), ...(scripts ? [] : ["scripts"])] : [];
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    untilReloaded(entityDoc(kind, id), () => entity ? request("entity.duplicate", { kind, id: entity.summary.id, newId: id, name: named ? name.trim() : "", without, lang: gameLanguage() })
      : request("entity.create", { kind, newId: id, name: name.trim(), lang: gameLanguage() })).then(
      () => {
        madeNew(kind, id, entityDoc(kind, id));
        onClose();
        openDocument(entityDoc(kind, id));
      },
      (e: Error) => {
        setBusy(false);
        fail(e);
      },
    );
  };
  return (
    <Dialog title={fresh || !entity ? newLabel(kind) : t("Duplicate %1", entity.summary.name)} onClose={busy ? null : onClose} size="narrow"
      footer={<><Button onClick={onClose} disabled={busy}>{t("Cancel")}</Button><Button variant="primary" onClick={() => void create()} disabled={!valid || busy || waiting}>{busy ? <><Spinner /> {t("Creating")}</> : t("Create")}</Button></>}>
      {named && <div className="form-row"><span className="form-label">{t("Name")}</span><div className="form-control"><TextField value={name} onChange={setName} autoFocus invalid={!!badName} ariaLabel={t("Name")} /></div></div>}
      {badName && !fresh && <p className="form-warning" role="alert">{badName}</p>}
      {row}
      <div className="form-row"><span className="form-label">{t("Id")}</span><div className="form-control"><TextField value={id} onChange={setTyped} invalid={!!badId} ariaLabel={t("Id")} /></div></div>
      {badId && <p className="form-warning" role="alert">{badId}</p>}
      <p className="form-note">{t("The id is the internal name; players never see it.")}</p>
      {start && locked && <Checkbox checked={open} onChange={setOpen} label={t("Open to all: the original has to be unlocked first")} />}
      {start && <Checkbox checked={scripts} onChange={setScripts} label={t("With the story and the extras of the original")} />}
      {start && <p className="form-note">{scripts ? t("The game's scripts for the original also run for the copy: its story, further ships, uncovered sectors.") : t("The copy is only what its form shows: no story, no further ships, no uncovered sectors.")}</p>}
    </Dialog>
  );
}

// per file: the plain patch (missions), or for an entity what the mod already changes of it ("mine", as its author
// wrote it) and what saving adds or takes out
type PatchFile = { path: string; shown?: string; binary?: string[]; diff?: string; mine?: string[]; added?: string; taken?: string[] };

export function PatchDialog({ method = "entity.preview", kind, id, changes, base, onClose }: { method?: string; kind?: string; id: string; changes: Record<string, unknown>; base?: Record<string, unknown>; onClose: () => void }) {
  const [files, setFiles] = useState<PatchFile[] | null>(null);
  useEffect(() => {
    request<PatchFile[]>(method, { kind, id, changes, base, lang: gameLanguage() }).then(setFiles, (e: Error) => {
      fail(e);
      onClose();
    });
  }, [method, kind, id, changes, base, onClose]);
  const empty = files?.every((f) => !f.diff && !f.mine?.length && !f.added && !f.taken?.length && !f.binary?.length);
  return (
    <Dialog title={t("What gets written")} size="wide" onClose={onClose} footer={<Button onClick={onClose}>{t("Close")}</Button>}>
      {!files ? <Skeleton /> : empty ? <p className="form-note">{t("Nothing differs from the game.")}</p> : <div className="patch-files">{files.map((f) => (
        <div key={f.path} className="patch-preview">
          <div className="patch-path">{f.binary?.length ? t("Meshes and pictures") : f.path}
            {/* the raw file, to read or to edit by hand */}
            {f.shown && !/\.ani$/.test(f.shown) && <Button variant="quiet" icon={Glyph.Code} onClick={() => (onClose(), openDocument(fileDoc(f.shown!)))}>{t("Open in Game files")}</Button>}
          </div>
          {!!f.binary?.length && <pre>{f.binary.join("\n")}</pre>}
          {f.diff !== undefined && <pre>{f.diff}</pre>}
          {!!f.mine?.length && <><div className="patch-part">{t("What your mod already changes here")}</div><pre>{f.mine.join("\n")}</pre></>}
          {!!f.taken?.length && <><div className="patch-part">{t("Saving takes out")}</div><pre className="patch-taken">{f.taken.join("\n")}</pre></>}
          {!!f.added && <><div className="patch-part">{t("Saving adds")}</div><pre className="patch-added">{f.added.trimEnd()}</pre></>}
          {f.diff === undefined && !f.added && !f.taken?.length && !f.binary?.length && <p className="form-note">{t("Your unsaved changes add nothing here.")}</p>}
        </div>
      ))}</div>}
    </Dialog>
  );
}

// A whole station to show: a start station by its plan ('ter_defence', in quotes) or finished macro;
// one the game picks by faction and kind has no model of its own
function wholeStation(kind: string, entity: Entity): { plan?: string; name?: string } | null {
  if (kind !== "startstation") return null;
  const plan = (entity.values.plan?.text ?? "").replace(/^['"]|['"]$/g, "").trim();
  if (plan) return { plan };
  const macro = entity.values.macro?.text?.trim();
  return macro ? { name: macro } : null;
}

// "Add a value": those the card leaves out, and the field that was chosen is ready to type in
function MoreValues({ fields, onAdd }: { fields: Field[]; onAdd: (key: string) => void }) {
  const [picking, setPicking] = useState(false);
  const button = useRef<HTMLDivElement>(null);
  return (
    <div ref={button}>
      <Button icon={Glyph.Add} variant="quiet" data-add-value title={t("Values this one does not have yet")} onClick={() => setPicking(true)}>{t("Add a value")}</Button>
      {picking && (
        <Picker title={t("Add a value")} placeholder={t("Search by name")} entries={fields.map((f) => ({ key: f.key, label: t(f.label), help: f.help && t(f.help) }))} renderLabel={(e) => <span title={e.help || undefined}>{e.label}</span>}
          onCancel={() => setPicking(false)}
          onPick={(key) => {
            const card = button.current?.parentElement;
            setPicking(false);
            onAdd(key);
            window.setTimeout(() => card?.querySelector<HTMLElement>(`[data-field="${key}"] :is(input, button)`)?.focus(), 60);
          }} />
      )}
    </div>
  );
}

export function EntityDocument({ kind: kindId, id }: { kind: string; id: string }) {
  useMainGalaxy(kindId === "gamestart");  // (which sections a start shows depends on it)
  useKinds();
  const kind = kindById(kindId);
  const doc = entityDoc(kindId, id);
  const { entity: loaded, error, missing } = useEntity(kindId, id);
  const draft = useDraft(doc);
  const saving = useSaving(), working = useWorking(doc);
  const [dialog, setDialog] = useState<"" | "duplicate" | "variant" | "patch" | "remove">("");
  const [wanted, setWanted] = useState<string[]>([]);  // shown though the file does not name them
  const plan = useSectorPlan(kindId === "sector" ? id : null);  // from above
  const inside = useClusterPlan(kindId === "cluster" ? id : null);
  const cluster = kindId === "cluster" ? id : plan?.cluster ?? null;
  const sky = useClusterSky(cluster);
  const place = useMemo(() => ({ kind: kindId, id }), [kindId, id]);
  // rings on the 3D model: what lies at a module (each list tells its own), or the places this page is about
  const [listed, setListed] = useState<Record<string, Mark[]>>({});
  const onMarks = useCallback((of: string, marks: Mark[]) => setListed((now) => (marks.length || now[of]?.length ? { ...now, [of]: marks } : now)), []);
  const ownPlaces = loaded && placesIn(kindId, (key) => currentValue({ ...loaded, values: { ...loaded.values, ...justSaved(doc) } }, draft, key));
  const marks = useMemo(() => (ownPlaces ? marksOf(kindId, ownPlaces) : Object.values(listed).flat()), [kindId, ownPlaces, listed]);
  useDraftVersion();

  // the numbers "Try out" in the 3D view works with: as typed, and as the game has them
  const figures = useMemo(() => {
    if (!loaded || !["ship", "weapon", "shield", "ware"].includes(kindId)) return null;
    const saved = { ...loaded, values: { ...loaded.values, ...justSaved(doc) } };
    const numbers = (of: (key: string) => Value | undefined) =>
      Object.fromEntries(Object.keys(loaded.values).flatMap((k) => {
        const text = of(k)?.text, n = Number(text);
        return text && Number.isFinite(n) ? [[k, n]] : [];
      }));
    return { now: numbers((k) => currentValue(saved, draft, k)), game: loaded.summary.added ? null : numbers((k) => loaded.game[k]) };
  }, [loaded, draft, kindId, doc]);
  const play = kindId === "ship" || kindId === "weapon" ? figures : null;

  const gone = useRemoved(missing ? kindId : undefined).find((r) => r.id === id);
  if (gone)
    return (
      <EmptyState icon={Glyph.Delete} title={t("%1 is removed from the game by your mod", gone.name)} text={t("Restored, it is again as the game has it.")}
        action={working ? undefined : { label: t("Restore"), icon: Glyph.Undo, onClick: () => void restore(kindId, id, gone.name) }}>
        {working ? <Spinner /> : <UsedBy kind={kindId} id={id} />}
      </EmptyState>
    );
  if (missing) return <ErrorState title={t("%1 is not in the game any more", id)} error={t("It may belong to an extension that is switched off.")} />;
  if (error && !loaded) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!loaded || !kind) return <Skeleton />;

  // what was just saved shows at once; the reloaded game confirms it a moment later
  const entity: Entity = { ...loaded, values: { ...loaded.values, ...justSaved(doc) } };
  const added = !!entity.summary.added;
  const value = (key: string) => currentValue(entity, draft, key);
  const game = (key: string) => (added ? undefined : (entity.game[key] ?? { text: "" }));
  const dirty = isDirty(doc);
  const changed = added || dirty || (kindId === "cluster" && !!sky?.changed) || Object.keys(entity.values).some((k) => !sameValue(value(k), entity.game[k]));
  const name = draft.changes.name?.text || entity.values.name?.display || entity.values.name?.text || entity.summary.name;
  const change = (key: string, v: Parameters<typeof setField>[2]) => {
    pinDocument(doc);
    setField(doc, key, v, entity.values[key]);
  };
  const changeAll = (fields: Record<string, Value>, join?: boolean) => {
    pinDocument(doc);
    setFields(doc, Object.entries(fields).map(([key, v]) => ({ key, value: v, saved: entity.values[key] })), join);
  };
  // (a sign, a place of finds: the model is another thing's and only shown)
  const hasModel = !!entity.macro && (!!entity.macroPath || kindId === "sign" || !!ownPlaces);
  const range = kindId === "weapon" ? rangeOf(value) : null;
  const labelOf = (key: string) => kind.sections.flatMap((s) => s.fields).find((f) => f.key === key)?.label ?? key;
  // "entity.revert" takes back every change; of a copy or a new item nothing is left then, so that asks first
  const remove = async () => {
    // (what names a faction goes with it, core: drop_faction: nothing to warn of)
    const faction = kindId === "faction";
    if (added && !(await askRemoval(name, faction ? undefined : { kind: kindId, id }, faction ? t("Its ships, stations and jobs go with it.") : ""))) return;
    try {
      await untilReloaded(doc, () => request("entity.revert", { kind: kindId, id, lang: gameLanguage() }));
    } catch (e) {
      return fail(e as Error);
    }
    discard(doc);
    if (added) closeDocument(doc);
    toast(added ? t("%1 was removed from your mod", name) : t("%1 is back to the game's own", name), { severity: "success" });
  };
  const takeOut = async () => {
    if (!(await askTakeOut(name, { kind: kindId, id })) || (!gameState().project && !(await askForMod()))) return;
    await untilReloaded(doc, () => request("entity.remove", { kind: kindId, id, lang: gameLanguage() })).then(() => {
      discard(doc);
      toast(t("%1 is removed from the game", name), { severity: "success" });
    }, fail);
  };
  // a name that is emptied is not taken (fields.tsx): said, as the old one comes back
  const emptied = (e: SyntheticEvent) => {
    const input = e.target;
    if (!(input instanceof HTMLInputElement || input instanceof HTMLTextAreaElement) || input.value.trim()) return;
    const key = input.closest("[data-field]")?.getAttribute("data-field") ?? "";
    const field = kind.sections.flatMap((s) => s.fields).find((f) => f.key === key);
    if (field?.type === "name" && !field.optional && value(key).text) toast(t("%1 cannot be empty: the old text stays.", t(field.label)), { severity: "warning" });
  };

  return (
    <div className="entity-page" onBlur={(e) => (emptied(e), endStep(doc))} onKeyDown={(e) => e.key === "Enter" && e.target instanceof HTMLInputElement && emptied(e)}>
      <Toolbar label={plainText(name)} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || saving || working} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty || saving} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!canUndo(doc)} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!canRedo(doc)} onClick={() => redo(doc)} />
        {dirty && <SaveNote reach={reachOf(kind, Object.keys(draft.changes), added)} />}
        {working && <ToolbarText><Spinner /> {t("X4Kit reads the game with the change")}</ToolbarText>}
        <ToolbarSpacer />
        {kindId === "ship" && <Button icon={Glyph.Add} variant="quiet" data-variant disabled={dirty || working} onClick={() => setDialog("variant")}>{t("New variant")}</Button>}
        {!kind?.noCopy && <Button icon={Glyph.Duplicate} variant="quiet" disabled={dirty || working} onClick={() => setDialog("duplicate")}>{t("Duplicate")}</Button>}
        {!added && changed && <Button icon={Glyph.Reset} variant="quiet" disabled={dirty || working} onClick={() => void remove()}>{t("Reset to game")}</Button>}
        {(added || !fixedPlaces.has(kindId)) && !kind.only && !kind.noRemove && (
          <Button icon={Glyph.Delete} variant="quiet" disabled={dirty || working} onClick={() => void (added ? remove() : takeOut())}>{added ? t("Remove from mod") : t("Remove from the game")}</Button>
        )}
        {!added && kindId === "cluster" && <Button icon={Glyph.Delete} variant="quiet" disabled={dirty || working} onClick={() => setDialog("remove")}>{t("Delete cluster")}</Button>}
        {cluster && <Button icon={Glyph.Location} variant="quiet" data-on-map onClick={() => showOnMap(cluster, kindId === "sector" ? id : "")}>{t("Show on the map")}</Button>}
        <IconButton icon={Glyph.Code} label={t("What gets written")} onClick={async () => (!("places" in draft.changes) || gameState().project || (await askForMod())) && setDialog("patch")} />
      </Toolbar>
      <Refused.Provider value={refusalOf(doc)}><div className="entity-scroll" inert={working}>
        <MakingBanner doc={doc} />
        <header className="entity-head">
          <EntityIcon kind={kindId} icon={entity.summary.icon} size={64} />
          <div className="entity-title">
            <h1><GameText text={name} /></h1>
            <div className="entity-sub">
              <span>{t(kind.label)}</span>
              {added ? <span className="badge badge-added">{t("New in your mod")}</span> : entity.summary.modified && <span className="badge badge-changed">{t("Changed by your mod")}</span>}
              <span className="entity-id">{id}</span>
              {plan && <span>{t("Cluster")}: <EntityLink onClick={() => openDocument(entityDoc("cluster", plan.cluster))}>{plan.clusterName}</EntityLink></span>}
              {inside?.sectors.length === 1 && <span>{t("Sector")}: <EntityLink onClick={() => openDocument(entityDoc("sector", inside.sectors[0].macro))}>{inside.sectors[0].name}</EntityLink></span>}
            </div>
          </div>
        </header>
        {added && kindId === "gamestart" && (
          <p className="form-note entity-note">{t("If the copy takes part in the scripts of its original, they expect its ship, people and place: after changing those, try the start in the game.")}</p>
        )}
        <EntityPlace.Provider value={place}>
        <Cards>
          {plan && (
            <Section title={t("From above")} className="entity-section entity-section-wide">
              <SectorView sector={id} name={plainText(name)} doc={doc} plan={plan} values={value} onValues={changeAll} columns={plan.canPlace ? (kind.sections.find((s) => s.id === "resources")?.fields[0].columns ?? null) : null}
                original={!added && entity.game.resourceareas?.rows && !sameValue(value("resourceareas"), entity.game.resourceareas) ? entity.game.resourceareas.rows : undefined} dirty={dirty || saving || working} />
            </Section>
          )}
          {inside && inside.sectors.length > 1 && (
            <Section title={t("From above")} className="entity-section entity-section-wide">
              <ClusterView name={plainText(name)} plan={inside} value={value("places").text} onChange={(text) => changeAll({ places: { text } })} />
            </Section>
          )}
          {!hasModel && wholeStation(kindId, entity) && (
            <Section title={t("3D model")} className="entity-section entity-section-wide">
              <div className="entity-model"><Suspense fallback={<Skeleton />}><ModelView {...wholeStation(kindId, entity)!} panel={false} /></Suspense></div>
            </Section>
          )}
          {hasModel && (
            <Section title={t("3D model")} className="entity-section entity-section-wide">
              {entity.values.mounts?.rows?.length || entity.values.motions?.rows?.length
                ? <ShipView id={id} macro={entity.macro} group={entity.summary.group} value={value("mounts")} game={game("mounts")} onChange={(v) => change("mounts", v)} play={play}
                    motions={entity.values.motions?.rows?.length ? { value: value("motions"), game: game("motions"), onChange: (v) => change("motions", v) } : undefined}
                    docks={entity.values.pads && { value: value("pads"), game: game("pads"), hangars: { s: { value: value("hangar_s"), game: game("hangar_s") }, m: { value: value("hangar_m"), game: game("hangar_m") } }, small: /\((XS|S)\)/.test(entity.summary.group ?? ""),
                      onChange: (rows, { s, m }) => changeAll({ pads: rows, ...(s && { hangar_s: s }), ...(m && { hangar_m: m }) }) }} />
                : <div className="entity-model"><Suspense fallback={<Skeleton />}><ModelView name={kindId === "sign" ? value("macro").text || entity.macro : entity.macro} panel={false} sign={kindId === "sign"} range={range} play={play} marks={marks} /></Suspense></div>}
            </Section>
          )}
          {kindId === "module" && entity.macro && <ModulePlaces page={doc} macro={entity.macro} onMarks={onMarks} />}
          {kindId === "sector" && <ModulePlaces page={doc} macro={id} sector onMarks={onMarks} />}
          {isDrawn(kindId) && <DrawnModels kind={kindId} value={value} />}
          {kindId === "effect" && (
            <Section title={t("Preview")} className="entity-section entity-section-wide"><EffectPreview id={id} changes={draft.changes} base={draft.base} /></Section>
          )}
          {kindId === "paint" && (
            <Section title={t("Preview")} className="entity-section entity-section-wide"><PaintPreview value={value} /></Section>
          )}
          {kind.sections.map((s) => {
            // a macro value the entity does not have at all stays out of the way
            const own = startWidgets[s.widget];
            if (own?.hidden?.(value, game)) return null;
            if (s.widget === "mounts" || s.widget === "motions") return null;  // below the 3D model
            if (s.id === "worlds" && plan && !plan.planets.length && !value("worlds").rows?.length) return null;  // no planet to choose
            if ((s.id === "resources" || s.id === "bounds") && (plan === undefined || plan?.canPlace)) return null;  // beside the view from above
            const fields = s.fields.filter((f) => s.widget === "shot" ? shotFieldShown(f.key, value, (k) => entity.game[k]) || f.key in draft.changes : !value(f.key).nowhere && (!f.ifThere || value(f.key).text !== "" || f.key in draft.changes) && (own || f.type === "rows" || !s.widget || ["price", "place", "colour", "factionlook", "paintpattern", "outcome"].includes(s.widget) || value(f.key).text !== "" || (entity.game[f.key]?.text ?? "") !== ""));
            if (!fields.length) return null;
            // values its file does not name are left out so that the card stays short: each can be added
            const more = s.widget === "stats" || s.widget === "shot" ? s.fields.filter((f) => !f.ifThere && !f.readonly && !fields.includes(f) && !wanted.includes(f.key) && (s.widget === "stats" || sameSort(f.key, fields.map((x) => x.key)))) : [];
            fields.push(...s.fields.filter((f) => wanted.includes(f.key) && !fields.includes(f)));
            fields.sort((a, b) => s.fields.indexOf(a) - s.fields.indexOf(b));
            // the planets a sector's workers come from are those of its cluster
            if (plan?.planets.length && s.id === "worlds")
              fields.forEach((f, i) => (fields[i] = { ...f, columns: f.columns?.map((c) => (c.key === "part" ? { ...c, type: "choice", choices: plan.planets.map((p) => ({ value: p.part, label: p.name })) } : c)) }));
            const Widget = own?.widget ?? (s.widget ? (widgets[s.widget] ?? RowsWidget) : PlainFields);
            const card = (
              <Section key={s.id} title={t(s.label)} className={cx("entity-section", !own?.narrow && s.widget !== "owners" && s.fields.some((f) => f.type === "rows") && "entity-section-wide")}>
                <Widget section={{ ...s, fields }} value={value} game={game} dirty={(k) => k in draft.changes} onChange={change} onChanges={changeAll} sameShot={entity.sameShot} saved={(k) => entity.values[k] ?? { text: "" }} labelOf={labelOf} id={id} group={entity.summary.group} />
                {more.length > 0 && <MoreValues fields={more} onAdd={(key) => setWanted([...wanted, key])} />}
                {sky && cluster && s.id === "general" && <SkyRowOfCluster cluster={cluster} name={plan ? plan.clusterName : plainText(name)} doc={doc} sky={sky} resting={dirty || saving || working} />}
              </Section>
            );
            // what the numbers of a card come to stands above it
            const about = { macro: entity.macro, group: entity.summary.group, onChanges: changeAll };
            const helper = figures && entity.macro && kindId === "ship" && s.id === "flight" ? <FlightCard {...about} numbers={figures} />
              : figures && entity.macro && kindId === "ship" && s.fields.some((f) => f.key === "hull") ? <ShipEndurance {...about} numbers={figures} />
              : figures && entity.macro && kindId === "weapon" && s.widget === "shot" ? <GunCard {...about} numbers={figures} />
              : figures && entity.macro && kindId === "shield" && s.fields.some((f) => f.key === "capacity") ? <ShieldEndurance {...about} numbers={figures} />
              : figures && kindId === "ware" && s.widget === "recipes" ? <ProfitCard id={id} field={s.fields[0]} value={value(s.fields[0].key)} numbers={figures} onChanges={changeAll} />
              : kindId === "droplist" && s.id === "drops" ? <LootCard value={value("drops")} game={game("drops")} onChange={(v) => change("drops", v)} />
              : kindId === "lootbasket" && s.id === "wares" ? <ContentsCard value={value("wares")} onChange={(v) => change("wares", v)} />
              : kindId === "job" && s.id === "quota" ? <JobCard id={id} value={value} game={game} onChanges={changeAll} /> : null;
            return helper ? <Fragment key={s.id}>{helper}{card}</Fragment> : card;
          })}
          {kindId === "job" && <JobShips values={{ faction: value("faction"), ship_faction: value("ship_faction"), ship_tags: value("ship_tags"), ship_size: value("ship_size") }} />}
          {kindId === "ship" && <Buildable id={id} />}
          {kindId === "faction" && <FactionJobs faction={id} />}
          <UsedBy kind={kindId} id={id} />
        </Cards>
        </EntityPlace.Provider>
      </div></Refused.Provider>
      {dialog === "remove" && kindId === "cluster" && (
        <ClusterRemoval cluster={id} name={plainText(name)} doc={doc} onClose={() => setDialog("")} onDone={() => (discard(doc), closeDocument(doc))} />
      )}
      {dialog === "variant" && <VariantDialog entity={entity} onClose={() => setDialog("")} />}
      {dialog === "duplicate" && <MakeDialog kind={kindId} entity={entity} onClose={() => setDialog("")} />}
      {dialog === "patch" && <PatchDialog kind={kindId} id={id} changes={draft.changes} base={draft.base} onClose={() => setDialog("")} />}
    </div>
  );
}
