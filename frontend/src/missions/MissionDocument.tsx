// One mission script as a page: the missions and their texts on top, then the course, step by step, with every value
// one can change safely. What the game computes is shown as written and marked as such (docs/MISSIONS.md).
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useLayoutEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { discard, endStep, isDirty, justSaved, missionDoc, redo, replaceChanges, setFields, undo, useDraft } from "../entities/drafts";
import { PatchDialog } from "../entities/EntityDocument";
import { FieldRow, showNumber } from "../entities/fields";
import type { Field, Value } from "../entities/model";
import { gameLanguage, gameState, useGame } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { fail, saveDocument } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { closeDocument, pinDocument } from "../shell/workbench";
import { BlockDialog, useBlocks, type Block } from "./blocks";
import { Banner, Button, cx, EmptyState, ErrorState, IconButton, SearchField, Section, Skeleton, Switch, toast, Toolbar, ToolbarSpacer } from "../ui";
import { RewardsDocument } from "./RewardsDocument";
import { blockGlyph, headline, kOps, kRewards, missionEntries, sameText, sentence, shownCues, stepGlyph, useMission, valuesOf, withOperation, type Ability, type MissionCondition, type MissionCue, type MissionEntry, type MissionOp, type MissionStep, type MissionValue, type ShownCue } from "./model";
import "./missions.css";

const levels = ["trivial", "veryeasy", "easy", "medium", "hard", "veryhard", "impossible"];
// the difficulty names are the game's own texts {1001,4001} ...
export function useLevels(): { value: string; label: string }[] {
  const [names, setNames] = useState<string[]>(levels);
  useEffect(() => {
    let live = true;
    request<string[]>("text.resolve", { values: levels.map((_, i) => `{1001,${4001 + i}}`), lang: gameLanguage() }).then((x) => live && setNames(x), () => {});
    return () => {
      live = false;
    };
  }, []);
  return levels.map((l, i) => ({ value: "level." + l, label: names[i] ?? l }));
}

// what the page passes down: the value of a place now, and how to change it
interface Edit {
  value: (v: MissionValue) => Value;
  dirty: (key: string) => boolean;
  change: (v: MissionValue, next: Value) => void;
  places: (key: string) => number;
  levels: { value: string; label: string }[];
  readonly: boolean;
  technical: boolean;  // the inner workings show, computed values too
  operate: (op: MissionOp) => Promise<void>;  // a change of the steps; refused ones reject
  insert: (at: string, steps: boolean) => void;  // asks what to put there
  blocks: Block[];
}

// what may be done with a step as a whole
function StepActions({ place, can, step, edit }: { place: string; can: Ability[]; step?: boolean; edit: Edit }) {
  const run = (op: MissionOp) => void edit.operate(op).catch(fail);
  const has = (a: Ability) => can.includes(a);
  if (!can.some((a) => a !== "insert")) return null;
  return (
    <span className="mission-actions" onClick={(e) => e.stopPropagation()}>
      {(has("up") || has("down")) && <IconButton icon={Glyph.Up} label={t("Move up")} disabled={!has("up")} onClick={() => run({ kind: "move", at: place, by: -1 })} />}
      {(has("up") || has("down")) && <IconButton icon={Glyph.ChevronDown} label={t("Move down")} disabled={!has("down")} onClick={() => run({ kind: "move", at: place, by: 1 })} />}
      {has("duplicate") && <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={() => run({ kind: "duplicate", at: place })} />}
      {has("remove") && <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => run({ kind: "remove", at: place })} />}
      {has("after") && <IconButton icon={Glyph.Add} label={step ? t("Add a step after this one") : t("Add an action after this one")} onClick={() => edit.insert(place, !!step)} />}
    </span>
  );
}

const fieldTypes = { text: "name", gametext: "name", string: "name", number: "number", integer: "integer", bool: "bool", choice: "choice", ref: "ref", expression: "text" } as const;

function ValueRow({ v, edit }: { v: MissionValue; edit: Edit }) {
  const places = edit.places(v.key);
  const help = [
    v.via && t("Set in the step \u201c%1\u201d", v.via),
    v.type === "expression" && t("The game computes this while the mission runs. Change it only if you know the script's language."),
    v.spoken && t("Only the written line changes: the recorded voice stays as it is."),
    v.type === "gametext" && t("Changes the game's own text, in this language only."),
    places > 1 && t("The same text stands at %1 places of this script; all of them change together.", places),
  ].filter(Boolean).join("\n");
  const field: Field = {
    key: v.key, label: v.label, type: fieldTypes[v.type], path: v.key, unit: v.unit, ref: v.ref, min: v.min, max: v.max, help: help || undefined,
    choices: v.type === "choice" ? edit.levels : undefined,
  };
  return (
    <fieldset disabled={edit.readonly} className={cx("mission-value", v.type === "expression" && "mission-computed")}>
      <FieldRow field={field} value={edit.value(v)} game={v.game} dirty={edit.dirty(v.key)} onChange={(next) => edit.change(v, next)} />
    </fieldset>
  );
}

// the missions of the script (or a generic mission's text variants): a list when there are several, one form at a time
function Entries({ entries, variants, edit }: { entries: MissionEntry[]; variants: boolean; edit: Edit }) {
  const [chosen, setChosen] = useState("");
  const entry = entries.find((e) => e.key === chosen) ?? entries[0];
  const nameOf = (e: MissionEntry) => (e.name ? edit.value(e.name).display ?? edit.value(e.name).text : t("In every variant"));
  const changed = (e: MissionEntry) => e.values.some((v) => v.game && edit.value(v).text !== v.game.text);
  const form = <div className="mission-form">{entry.values.map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}</div>;
  return (
    <Section className="mission-entries" title={variants ? t("Text variants") : entries.length > 1 ? t("Missions in this script") : t("Mission")}
      hint={variants ? t("The game picks one of these for each offer.") : undefined}>
      {entries.length === 1 ? form : (
        <div className="mission-split">
          <div className="mission-names" role="listbox" aria-label={t("Missions")}>
            {entries.map((e) => (
              <button key={e.key} type="button" role="option" aria-selected={e === entry} className={cx("mission-name", e === entry && "mission-name-active")} onClick={() => setChosen(e.key)}>
                <span>{nameOf(e)}</span>
                {changed(e) && <span className="nav-mark" title={t("Changed by your mod")} />}
              </button>
            ))}
          </div>
          {form}
        </div>
      )}
    </Section>
  );
}

function Step({ step, edit }: { step: MissionStep; edit: Edit }) {
  // what the game computes is named, its formula is part of the inner workings (unless the mod has changed it)
  const hidden = (v: MissionValue) => v.type === "expression" && !edit.technical && !edit.dirty(v.key) && (!v.game || v.game.text === v.text);
  const computed = [...new Set(step.values.filter(hidden).map((v) => t(v.label)))];
  return (
    <div className="mission-step" data-step={step.kind}>
      {step.kind !== "task" && <span className="ui-glyph mission-step-glyph" aria-hidden="true">{glyph(stepGlyph(step.kind))}</span>}
      <div className="mission-step-body">
        <div className="mission-step-head" hidden={step.kind === "task"}>
          <span>{t(step.label)}</span>
          {step.kind === "if" && step.words && <span className="mission-words">{sentence(step.words)}</span>}
          {step.caption && (step.kind !== "text" || edit.technical) && <span className="mission-caption" title={step.caption}>{step.caption}</span>}
          {step.condition && (
            <span className="mission-condition" title={step.condition === "else" ? t("Only when the condition before it does not hold") : t("Only when: %1", step.words?.length ? sentence(step.words) : step.condition)}>
              {step.condition === "else" ? t("otherwise") : t("conditional")}
            </span>
          )}
          {step.place && step.can && <StepActions place={step.place} can={step.can} edit={edit} />}
        </div>
        {step.values.filter((v) => !hidden(v)).map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}
        {step.values.some((v) => v.spoken) && <div className="mission-computed-note">{t("The recorded voice stays as it is.")}</div>}
        {computed.length > 0 && <div className="mission-computed-note">{t("The game works out: %1", computed.join(", "))}</div>}
      </div>
    </div>
  );
}

// what starts a step, in words; the things and numbers it asks for can be changed right there
function Conditions({ conditions, edit }: { conditions: MissionCondition[]; edit: Edit }) {
  return (
    <div className="mission-conditions">
      {conditions.map((k, i) => (
        <div key={i} className="mission-when" style={{ paddingLeft: `calc(${Math.min(k.depth, 4)} * var(--mission-indent))` }}>
          <div className={cx("mission-when-words", (k.kind === "any" || k.kind === "all") && "mission-when-group")}>{sentence(k.words)}</div>
          {k.values.map((v) => <ValueRow key={v.key} v={v} edit={edit} />)}
        </div>
      ))}
    </div>
  );
}

// a closed step in a few words: the first text a player would read there, else what happens
function summaryOf(steps: MissionStep[]): string {
  const text = headline(steps);
  if (text) return text;
  const words = steps.map((s) => {
    const n = s.values.find((v) => v.type === "number" || v.type === "integer");
    const detail = s.caption || (n && (s.kind === "wait" || s.kind === "reward") ? `${showNumber(Number(n.text))} ${n.unit ?? ""}`.trim() : "");
    return detail ? `${t(s.label)}: ${detail}` : t(s.label);
  });
  return [...new Set(words)].slice(0, 3).join(" \u00b7 ");
}

function CueCard({ shown, open, changed, onToggle, edit }: { shown: ShownCue; open: boolean; changed: boolean; onToggle: () => void; edit: Edit }) {
  const { cue, steps } = shown;
  const block = cue.step ? edit.blocks.find((b) => b.id === cue.step) : undefined;
  const kinds = [...new Set(steps.map((s) => s.kind))].slice(0, 6);
  const triggers = cue.triggers.map((x) => [x.label && t(x.label), x.detail && (x.label ? `(${x.detail})` : x.detail)].filter(Boolean).join(" "));
  return (
    <div className={cx("mission-cue", open && "mission-cue-open", changed && "mission-cue-changed")} data-cue={cue.name}>
      <div className="mission-cue-line">
      <button type="button" className="mission-cue-head" aria-expanded={open} title={[cue.name, cue.note].filter(Boolean).join("\n")} onClick={onToggle}>
        <span className="ui-glyph" aria-hidden="true">{glyph(open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
        {block && <span className="ui-glyph" aria-hidden="true">{glyph(blockGlyph(block.id))}</span>}
        <span className="mission-cue-title">{block ? t(block.label) : frameTitle(cue) || cue.title}</span>
        {cue.library && <span className="badge">{t("Building block")}</span>}
        <span className="mission-headline">{!open && (steps.length ? summaryOf(steps) : t("Waits until: %1", sentence(cue.conditions.find((k) => k.values.length)?.words ?? [])))}</span>
        {!open && <span className="mission-kinds" aria-hidden="true">{kinds.map((k) => <span key={k} className="ui-glyph">{glyph(stepGlyph(k))}</span>)}</span>}
      </button>
      {cue.step && cue.can && <StepActions place={cue.name + ":"} can={cue.can} step edit={edit} />}
      </div>
      {open && (
        <div className="mission-cue-body">
          {block && !edit.technical ? null : cue.conditions.length > 0 ? (
            <div className="mission-trigger">
              <span className="mission-trigger-label">{t("Starts when")}</span>
              <Conditions conditions={cue.conditions} edit={edit} />
            </div>
          ) : (triggers.length > 0 || cue.library) && (
            <div className="mission-trigger">
              <span className="mission-trigger-label">{t("Starts when")}</span>
              <span>{triggers.length ? triggers.join(` ${t("or")} `) : t("another step calls it")}</span>
            </div>
          )}
          {steps.map((s, i) => <Step key={i} step={s} edit={edit} />)}
          {cue.can?.includes("insert") && !cue.step && !cue.library && (
            <Button variant="quiet" icon={Glyph.Add} className="mission-add" onClick={() => edit.insert(cue.name + ":", false)}>{t("Add an action")}</Button>
          )}
        </div>
      )}
    </div>
  );
}

// the frame of a mission made here, in words
const frameTitle = (cue: MissionCue) => (cue.frame ? t(cue.frame) : "");

const kIndent = 5;  // deeper steps stay at this indent: the text needs the room

export function MissionDocument({ id }: { id: string }) {
  return id === kRewards ? <RewardsDocument /> : <ScriptDocument id={id} />;
}

function ScriptDocument({ id }: { id: string }) {
  const doc = missionDoc(id);
  const draft = useDraft(doc);
  const ops = draft.changes[kOps]?.text ?? "";
  const { mission, error, missing } = useMission(id, ops);
  const blocks = useBlocks()?.blocks ?? [];
  const [inserting, setInserting] = useState<{ at: string; steps: boolean } | null>(null);
  const project = useGame().project;
  const difficulty = useLevels();
  const [patch, setPatch] = useState(false);
  const [technical, setTechnical] = useViewState("missionTechnical", false);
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
  const words = useMemo(() => query.toLowerCase().split(/\s+/).filter(Boolean), [query]);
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
  }, [loaded]);

  if (missing) return <ErrorState title={t("%1 is not in the game any more", id)} error={t("It may belong to an extension that is switched off.")} />;
  if (error && !mission) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!mission) return <Skeleton />;

  const { summary } = mission;
  const dirty = isDirty(doc);
  const operate = async (op: MissionOp) => {
    if (!gameState().project && !(await askForMod())) return;
    const next = withOperation(draft.changes, op);
    // the host tries it first: what it refuses never becomes part of the draft
    await request("mission.get", { id, lang: gameLanguage(), changes: next });
    pinDocument(doc);
    replaceChanges(doc, next);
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
  const removeOwn = () =>
    request("mission.remove", { id }).then(() => {
      discard(doc);
      toast(t("%1 was removed from your mod", summary.name), { severity: "success" });
      closeDocument(doc);
    }, fail);
  const revert = () =>
    request("mission.revert", { id, lang: gameLanguage() }).then(() => {
      discard(doc);
      toast(t("%1 is back to the game's own", summary.name), { severity: "success" });
    }, fail);
  const toggle = (name: string) => {
    const next = new Set(toggled.cues);
    if (!next.delete(name)) next.add(name);
    setToggled({ ...toggled, cues: next });
  };

  return (
    <div className="entity-page mission-page" onBlur={() => endStep(doc)}>
      <Toolbar label={summary.name} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty} title="Ctrl+S" onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty} onClick={() => discard(doc)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        <ToolbarSpacer />
        {summary.own ? <Button icon={Glyph.Delete} variant="quiet" disabled={dirty} onClick={removeOwn}>{t("Remove from mod")}</Button>
          : <Button icon={Glyph.Reset} variant="quiet" disabled={!project || dirty || !summary.modified} onClick={revert}>{t("Reset to game")}</Button>}
        <IconButton icon={Glyph.Code} label={t("What gets written")} disabled={!project} onClick={() => setPatch(true)} />
      </Toolbar>
      <div className="mission-bar" role="toolbar" aria-label={t("Course of the mission")}>
        <span className="mission-steps">{cues.length === 1 ? t("1 step") : t("%1 steps", cues.length.toLocaleString(document.documentElement.lang || undefined))}</span>
        <SearchField value={query} onChange={setQuery} placeholder={t("Search in the steps")} />
        <Switch label={t("Only changes")} checked={onlyChanged} onChange={setOnlyChanged} />
        <Switch label={t("Inner workings too")} checked={technical} onChange={setTechnical} />
        <ToolbarSpacer />
        <Button variant="quiet" icon={openByDefault ? Glyph.ChevronUp : Glyph.ChevronDown} onClick={() => setToggled({ all: !openByDefault, cues: new Set() })}>
          {openByDefault ? t("Close all") : t("Open all")}
        </Button>
      </div>
      <div className="entity-scroll" ref={scroll}>
          <div ref={top} className="mission-top">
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
            {entries.length > 0 && words.length === 0 && (!onlyChanged || mission.variants.length > 0) && <Entries entries={entries} variants={mission.variants.length > 0} edit={edit} />}
          </div>
          {cues.length > 0 && (
            <div className="mission-course" style={{ height: virtual.getTotalSize() }}>
              {virtual.getVirtualItems().map((item) => {
                const c = cues[item.index];
                return (
                  <div key={item.key} ref={virtual.measureElement} data-index={item.index} className="mission-row"
                    style={{ transform: `translateY(${item.start - margin}px)`, paddingLeft: `calc(var(--space-24) + ${Math.min(c.depth, kIndent)} * var(--mission-indent))` }}>
                    <CueCard shown={c} open={isOpen(c.cue.name)} changed={c.steps.some((s) => s.values.some(differs)) || c.cue.conditions.some((k) => k.values.some(differs))} onToggle={() => toggle(c.cue.name)} edit={edit} />
                  </div>
                );
              })}
            </div>
          )}
        {cues.length === 0 && <EmptyState title={onlyChanged ? t("Your mod changes nothing here yet") : t("Nothing found")} />}
      </div>
      {inserting && (
        <BlockDialog steps={inserting.steps} onClose={() => setInserting(null)}
          onInsert={(block, values) => operate({ kind: "insert", at: inserting.at, block, values })} />
      )}
      {patch && <PatchDialog method="mission.preview" id={id} changes={draft.changes} onClose={() => setPatch(false)} />}
    </div>
  );
}
