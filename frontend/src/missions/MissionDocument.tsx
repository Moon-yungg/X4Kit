// One mission script as a page: the missions and their texts on top, then the course, step by step, with every value
// one can change safely. What the game computes is shown as written and marked as such (docs/MISSIONS.md).
import { useVirtualizer } from "@tanstack/react-virtual";
import { useLayoutEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { discard, draftOf, endStep, isDirty, justSaved, missionDoc, operation, redo, replaceChanges, setFields, undo, useDraft, useSaving } from "../entities/drafts";
import { PatchDialog } from "../entities/EntityDocument";
import type { Value } from "../entities/model";
import { gameLanguage, gameState, useGame } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { shortcutText } from "../shell/commands";
import { fail, saveDocument } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { askRemoval } from "../shell/questions";
import { untilReloaded, useWorking } from "../shell/reload";
import { closeDocument, pinDocument } from "../shell/workbench";
import { BlockDialog, useBlocks } from "./blocks";
import { Banner, Button, cx, EmptyState, ErrorState, IconButton, SearchField, Skeleton, Spinner, Switch, Tabs, toast, Toolbar, ToolbarSpacer, ToolbarText } from "../ui";
import { RewardsDocument } from "./RewardsDocument";
import { blockGlyph, kOps, kRewards, missionEntries, sameText, sentence, shownCues, stepGlyph, useMission, valuesOf, withOperation, type MissionOp, type MissionValue, type ShownCue } from "./model";
import { blockOf, CueBody, cueTitle, StepActions, summaryOf, useLevels, type Edit } from "./parts";
import { Course, Overview } from "./views";
import { folded } from "../folded";
import "./missions.css";

function CueCard({ shown, open, changed, onToggle, edit }: { shown: ShownCue; open: boolean; changed: boolean; onToggle: () => void; edit: Edit }) {
  const { cue, steps } = shown;
  const block = blockOf(cue, edit);
  const kinds = [...new Set(steps.map((s) => s.kind))].slice(0, 6);
  return (
    <div className={cx("mission-cue", open && "mission-cue-open", changed && "mission-cue-changed")} data-cue={cue.name}>
      <div className="mission-cue-line">
      <button type="button" className="mission-cue-head" aria-expanded={open} title={[cue.name, cue.note].filter(Boolean).join("\n")} onClick={onToggle}>
        <span className="ui-glyph" aria-hidden="true">{glyph(open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
        {block && <span className="ui-glyph" aria-hidden="true">{glyph(blockGlyph(block.id))}</span>}
        <span className="mission-cue-title">{cueTitle(cue, edit)}</span>
        {cue.library && <span className="badge">{t("Building block")}</span>}
        <span className="mission-headline">{!open && (steps.length ? summaryOf(steps) : t("Waits until: %1", sentence(cue.conditions.find((k) => k.values.length)?.words ?? [])))}</span>
        {!open && <span className="mission-kinds" aria-hidden="true">{kinds.map((k) => <span key={k} className="ui-glyph">{glyph(stepGlyph(k))}</span>)}</span>}
      </button>
      {cue.can && <StepActions place={cue.name + ":"} can={cue.can} step edit={edit} />}
      </div>
      {open && (
        <div className="mission-cue-body">
          <CueBody shown={shown} edit={edit} />
        </div>
      )}
    </div>
  );
}

const kIndent = 5;  // deeper steps stay at this indent: the text needs the room

export function MissionDocument({ id }: { id: string }) {
  return id === kRewards ? <RewardsDocument /> : <ScriptDocument id={id} />;
}

function ScriptDocument({ id }: { id: string }) {
  const doc = missionDoc(id);
  const draft = useDraft(doc);
  const saving = useSaving(), working = useWorking(doc);
  const queue = useRef<Promise<unknown>>(Promise.resolve()), last = useRef("");
  const ops = draft.changes[kOps]?.text ?? "";
  const { mission, error, missing } = useMission(id, ops);
  const blocks = useBlocks()?.blocks ?? [];
  const [inserting, setInserting] = useState<{ at: string; steps: boolean } | null>(null);
  const project = useGame().project;
  const difficulty = useLevels();
  const [patch, setPatch] = useState(false);
  const [view, setView] = useViewState("missionView", "overview");
  const [chosen, setChosen] = useState("");
  const [inner, setTechnical] = useViewState("missionTechnical", false);
  const detail = view === "detail", technical = detail && inner;
  const [onlyChanged, setOnlyChanged] = useState(false);
  const [query, setQuery] = useState("");
  const [toggled, setToggled] = useState<{ all: boolean | null; cues: ReadonlySet<string> }>({ all: null, cues: new Set() });
  const scroll = useRef<HTMLDivElement>(null);
  const top = useRef<HTMLDivElement>(null);
  const [margin, setMargin] = useState(0);

  const all = useMemo(() => (mission ? valuesOf(mission) : new Map<string, MissionValue>()), [mission]);
  const same = useMemo(() => sameText(all), [all]);
  const entries = useMemo(() => (mission ? missionEntries(mission) : []), [mission]);
  const saved = (v: MissionValue): Value => justSaved(doc)?.[v.key] ?? { text: v.text, display: v.display };
  const value = (v: MissionValue): Value => draft.changes[v.key] ?? saved(v);
  const differs = (v: MissionValue) => v.key in draft.changes || (v.game !== undefined && v.text !== v.game.text);
  const words = useMemo(() => folded(query).split(/\s+/).filter(Boolean), [query]);
  const watched = onlyChanged ? draft.changes : null;  // the drafts matter to the list only while it shows what changed
  const cues = useMemo(
    () => (mission ? shownCues(mission, { technical, words, changed: watched ? (v) => v.key in watched || (v.game !== undefined && v.text !== v.game.text) : undefined }) : []),
    [mission, technical, words, watched],
  );
  // a short script reads best open, a story of hundreds of steps as an overview
  const openByDefault = toggled.all ?? (words.length > 0 || onlyChanged || cues.length <= 12);
  const isOpen = (name: string) => openByDefault !== toggled.cues.has(name);

  const virtual = useVirtualizer({
    count: cues.length,
    getScrollElement: () => scroll.current,
    estimateSize: (i) => (isOpen(cues[i].cue.name) ? 48 + cues[i].steps.length * 64 : 36),
    getItemKey: (i) => cues[i].cue.name,
    overscan: 6,
    scrollMargin: margin,
  });
  // the course begins below the head, whose height changes with the mission chosen there
  const loaded = mission !== null;
  useLayoutEffect(() => {
    if (!loaded || !top.current) return;
    const measure = () => setMargin(top.current?.offsetHeight ?? 0);
    const watch = new ResizeObserver(measure);
    watch.observe(top.current);
    measure();
    return () => watch.disconnect();
  }, [loaded, view]);

  if (missing) return <ErrorState title={t("%1 is not in the game any more", id)} error={t("It may belong to an extension that is switched off.")} />;
  if (error && !mission) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!mission) return <Skeleton />;

  const { summary } = mission;
  const dirty = isDirty(doc);
  // Changes of the steps one after the other, each made from the draft the one before left; the host tries each first:
  // what it refuses never becomes part of the draft
  const operate = (op: MissionOp): Promise<void> => {
    const chosen = ops + JSON.stringify(op);  // on this outline: a second click on the same button before the new one is there
    const next = queue.current.then(async () => {
      if (last.current === chosen && (draftOf(doc).changes[kOps]?.text ?? "") !== ops) return;
      if (!gameState().project && !(await askForMod())) return;
      for (;;) {
        const before = draftOf(doc).changes, changes = withOperation(before, op);
        await request("mission.get", { id, lang: gameLanguage(), changes });
        if (draftOf(doc).changes !== before) continue;  // (a value was typed, or a save ended, while it was tried)
        pinDocument(doc);
        replaceChanges(doc, changes);
        last.current = chosen;
        return;
      }
    });
    queue.current = next.catch(() => {});
    return operation(doc, next);
  };
  const edit: Edit = {
    value,
    operate,
    insert: (at, steps) => setInserting({ at, steps }),
    blocks,
    dirty: (key) => key in draft.changes,
    levels: difficulty,
    readonly: false,
    technical,
    places: (key) => same.get(key)?.length ?? 1,
    change: (v, next) => {
      pinDocument(doc);
      const keys = v.type === "text" ? (same.get(v.key) ?? [v.key]) : [v.key];
      setFields(doc, keys.map((key) => {
        const place = all.get(key)!;
        return { key, value: { text: next.text, display: next.display, was: place.text }, saved: saved(place) };
      }));
    },
  };
  const removeOwn = async () => {
    if (!(await askRemoval(summary.name, { kind: "script", id }))) return;
    await untilReloaded(doc, () => request("mission.remove", { id })).then(() => {
      discard(doc);
      closeDocument(doc);
      toast(t("%1 was removed from your mod", summary.name), { severity: "success" });
    }, fail);
  };
  const revert = () =>
    untilReloaded(doc, () => request("mission.revert", { id, lang: gameLanguage() })).then(() => {
      discard(doc);
      toast(t("%1 is back to the game's own", summary.name), { severity: "success" });
    }, fail);
  const toggle = (name: string) => {
    const next = new Set(toggled.cues);
    if (!next.delete(name)) next.add(name);
    setToggled({ ...toggled, cues: next });
  };

  const changedCue = (c: ShownCue) => c.steps.some((s) => s.values.some(differs)) || c.cue.conditions.some((k) => k.values.some(differs));
  const head = (
    <>
      <header className="entity-head">
        <span className="entity-icon entity-icon-large mission-icon" aria-hidden="true"><span className="ui-glyph">{glyph(Glyph.Quest)}</span></span>
        <div className="entity-title">
          <h1>{summary.name}</h1>
          <div className="entity-sub">
            <span>{t(summary.group)}</span>
            {summary.own ? <span className="badge badge-added">{t("New in your mod")}</span> : summary.modified && <span className="badge badge-changed">{t("Changed by your mod")}</span>}
            <span className="entity-id">{id}</span>
          </div>
        </div>
      </header>
      {(summary.own || ops) && <div className="mission-note"><Banner severity="info">{t("New and changed steps are checked against the game's rules for scripts. How they play has not been tried: test them in the game.")}</Banner></div>}
    </>
  );
  return (
    <div className="entity-page mission-page" onBlur={() => endStep(doc)}>
      <Toolbar label={summary.name} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || saving || working} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty || saving} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        {working && <ToolbarText><Spinner /> {t("X4Kit reads the game with the change")}</ToolbarText>}
        <ToolbarSpacer />
        {summary.own ? <Button icon={Glyph.Delete} variant="quiet" disabled={dirty || working} onClick={() => void removeOwn()}>{t("Remove from mod")}</Button>
          : <Button icon={Glyph.Reset} variant="quiet" disabled={!project || dirty || working || !summary.modified} onClick={() => void revert()}>{t("Reset to game")}</Button>}
        <IconButton icon={Glyph.Code} label={t("What gets written")} onClick={async () => (project || (await askForMod())) && setPatch(true)} />
      </Toolbar>
      <Tabs label={t("Views")} className="mission-tabs" active={view} onChange={setView}
        tabs={[{ id: "overview", label: t("Overview") }, { id: "course", label: t("Course") }, { id: "detail", label: t("Advanced") }]} />
      {view !== "overview" && <div className="mission-bar" role="toolbar" aria-label={t("Course of the mission")}>
        <span className="mission-steps">{cues.length === 1 ? t("1 step") : t("%1 steps", cues.length.toLocaleString(document.documentElement.lang || undefined))}</span>
        <SearchField value={query} onChange={setQuery} placeholder={t("Search in the steps")} />
        <Switch label={t("Only changes")} checked={onlyChanged} onChange={setOnlyChanged} />
        {detail && <Switch label={t("Inner workings too")} checked={technical} onChange={setTechnical} />}
        <ToolbarSpacer />
        {detail && <Button variant="quiet" icon={openByDefault ? Glyph.ChevronUp : Glyph.ChevronDown} onClick={() => setToggled({ all: !openByDefault, cues: new Set() })}>
          {openByDefault ? t("Close all") : t("Open all")}
        </Button>}
      </div>}
      {view === "course" ? (cues.length > 0
        ? <Course cues={cues} all={words.length > 0 || onlyChanged} chosen={chosen} onChoose={setChosen} changed={changedCue} edit={edit} />
        : <EmptyState title={onlyChanged ? t("Your mod changes nothing here yet") : t("Nothing found")} />
      ) : view !== "detail" ? (
        <div className="entity-scroll" inert={working}>
          {head}
          <Overview mission={mission} entries={entries} edit={edit} onCourse={(cue) => { setChosen(cue ?? ""); setQuery(""); setOnlyChanged(false); setView("course"); }} />
        </div>
      ) : (
      <div className="entity-scroll" ref={scroll} inert={working}>
          <div ref={top} className="mission-top">
            {head}
          </div>
          {cues.length > 0 && (
            <div className="mission-course" style={{ height: virtual.getTotalSize() }}>
              {virtual.getVirtualItems().map((item) => {
                const c = cues[item.index];
                return (
                  <div key={item.key} ref={virtual.measureElement} data-index={item.index} className="mission-row"
                    style={{ transform: `translateY(${item.start - margin}px)`, paddingLeft: `calc(var(--space-24) + ${Math.min(c.depth, kIndent)} * var(--mission-indent))` }}>
                    <CueCard shown={c} open={isOpen(c.cue.name)} changed={changedCue(c)} onToggle={() => toggle(c.cue.name)} edit={edit} />
                  </div>
                );
              })}
            </div>
          )}
        {cues.length === 0 && <EmptyState title={onlyChanged ? t("Your mod changes nothing here yet") : t("Nothing found")} />}
      </div>
      )}
      {inserting && (
        <BlockDialog steps={inserting.steps} onClose={() => setInserting(null)}
          onInsert={(block, values) => operate({ kind: "insert", at: inserting.at, block, values })} />
      )}
      {patch && <PatchDialog method="mission.preview" id={id} changes={draft.changes} onClose={() => setPatch(false)} />}
    </div>
  );
}
