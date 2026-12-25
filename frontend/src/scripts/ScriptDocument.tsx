// A script as a page: its steps, or its source, two views of one unsaved text
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { discard, draftOf, endStep, forceScript, isDirty, justSaved, missionDoc, operation, redo, scriptDoc, setField, undo, useDraft, useSaving } from "../entities/drafts";
import { PatchDialog } from "../entities/EntityDocument";
import { gameState, useGame } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { shortcutText } from "../shell/commands";
import { fail, saveDocument } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { askRemoval } from "../shell/questions";
import { untilReloaded, useWorking } from "../shell/reload";
import { closeDocument, openDocument, pinDocument } from "../shell/workbench";
import { Banner, Button, cx, Dialog, EntityLink, ErrorState, IconButton, Skeleton, Spinner, Tabs, toast, Toolbar, ToolbarSpacer, ToolbarText } from "../ui";
import { isAi, kSource, onPlace, sectionAt, problemText, takePlace, useAnswer, useScript, type Analysis, type Problem, type ScriptNode, type ScriptOp } from "./model";
import { ScriptSource } from "./ScriptSource";
import { ScriptSteps } from "./ScriptSteps";
import "./scripts.css";

export function ScriptDocument({ id }: { id: string }) {
  const doc = scriptDoc(id);
  const draft = useDraft(doc);
  const saving = useSaving(), working = useWorking(doc);
  const { script, error, missing } = useScript(id);
  const project = useGame().project;
  const [view, setView] = useViewState("scriptView", "steps");
  const [patch, setPatch] = useState(false);
  const [chosen, setChosen] = useState({ cue: "", line: "" });
  const [place, setPlace] = useState<{ line: number; column: number; key: number } | null>(null);
  const [asking, setAsking] = useState<{ problems: Problem[]; done: (save: boolean) => void } | null>(null);
  const ai = !!script?.summary.ai;
  const savedText = justSaved(doc)?.[kSource]?.text ?? script?.text ?? null;
  const text = draft.changes[kSource]?.text ?? savedText;
  const analysis = useAnswer<Analysis>("script.analyze", id, text, 400);
  const outline = useAnswer<ScriptNode[]>("script.outline", id, view === "steps" ? text : null, 0);

  // saving a text with new problems asks here first (entities/drafts.ts, saveDraft)
  useEffect(() => forceScript(doc, (problems) => new Promise((done) => setAsking({ problems: problems as Problem[], done }))), [doc]);

  // a place asked for by another page: a step, or the first name in it
  const wanted = useRef<ReturnType<typeof takePlace>>(undefined);
  const [asked, setAsked] = useState(0);
  useEffect(() => {
    const look = () => {
      const next = takePlace(id);
      if (!next) return;
      wanted.current = next;
      setAsked((n) => n + 1);
    };
    look();
    return onPlace(look);
  }, [id]);
  useEffect(() => {
    const want = wanted.current;
    if (!want || !analysis.data || (view === "steps" && !outline.data)) return;
    wanted.current = undefined;
    const mark = analysis.data.marks.find((m) => (!want.cue || m[4] === want.cue) && (!want.keys || want.keys.some((k) => m[3] === k || m[3].startsWith(k + "."))));
    const nodes = outline.data ?? [];
    let line = "";
    if (mark && want.keys) for (const n of nodes) if (n.at !== undefined && n.line <= mark[0]) line = n.at;
    const cue = isAi(nodes) ? sectionAt(nodes, line) : want.cue || mark?.[4] || "";  // (AI scripts: by its place)
    setChosen({ cue, line });
    const at = mark && want.keys ? { line: mark[0], column: mark[1] } : { line: lineOfCue(text ?? "", cue), column: 1 };
    setPlace({ ...at, key: asked });
  }, [asked, analysis.data, outline.data, view]);  // eslint-disable-line react-hooks/exhaustive-deps

  // changes of the steps one after the other: each is made from the text the one before left
  const latest = useRef(text);
  latest.current = text;
  const queue = useRef<Promise<unknown>>(Promise.resolve());
  const change = useMemo(() => (next: string, step: boolean) => {
    if (!script) return;
    pinDocument(doc);
    if (step) endStep(doc);
    // (the version the edits began with: a script changed underneath since is refused, not written over)
    setField(doc, kSource, { text: next, was: draftOf(doc).changes[kSource]?.was ?? script.version }, { text: justSaved(doc)?.[kSource]?.text ?? script.text });
    latest.current = next;
  }, [doc, script]);
  const operate = (op: ScriptOp): Promise<string> => {
    const next = queue.current.then(async () => {
      if (!gameState().project && !(await askForMod())) throw new Error(t("Open a mod first: changes are saved into it."));
      const r = await request<{ text: string; at: string; refused?: Problem }>("script.apply", { id, text: latest.current, op });
      if (r.refused) throw new Error(t("The game's rules for scripts do not allow this: %1", problemText(r.refused)));
      change(r.text, true);
      return r.at;
    });
    queue.current = next.catch(() => {});
    return operation(doc, next);
  };

  if (missing) return <ErrorState title={t("%1 is not in the game any more", id)} error={t("It may belong to an extension that is switched off.")} />;
  if (error && !script) return <ErrorState title={t("This could not be opened")} error={error} />;
  if (!script || text === null) return <Skeleton />;

  const { summary } = script;
  const dirty = isDirty(doc);
  const clash = dirty && !saving && !justSaved(doc) && draft.changes[kSource]?.was !== script.version;
  const keepMine = () => {
    const mine = draft.changes[kSource].text;
    discard(doc);
    setField(doc, kSource, { text: mine, was: script.version }, { text: script.text });
  };
  const problems = analysis.data?.problems ?? [];
  const fresh = problems.filter((p) => !p.known && !p.warning), known = problems.filter((p) => p.known).length;
  const saves = problems.filter((p) => p.warning);
  const go = (p: { line: number; column: number }) => {
    setView("source");
    setPlace({ line: p.line, column: p.column, key: Date.now() });
  };
  const back = async () => {
    if (summary.own && !(await askRemoval(summary.name, { kind: "script", id }))) return;
    await untilReloaded(doc, () => request(summary.own ? "script.remove" : "script.revert", { id })).then(() => {
      discard(doc);
      if (summary.own) closeDocument(doc);
      toast(summary.own ? t("%1 was removed from your mod", summary.name) : t("%1 is back to the game's own", summary.name), { severity: "success" });
    }, fail);
  };
  // (from the steps to the same step in the source)
  const turn = (next: string) => {
    const at = chosen.line || (ai ? chosen.cue : "");
    if (next === "source" && view === "steps" && chosen.cue) setPlace({ line: outline.data?.find((n) => n.at === at && n.at)?.line ?? lineOfCue(text, chosen.cue), column: 1, key: Date.now() });
    setView(next);
  };
  return (
    <div className="entity-page script-page" onBlur={() => endStep(doc)}>
      <Toolbar label={summary.name} className="entity-toolbar">
            <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty || saving || working || clash} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
            <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty || saving} onClick={() => discard(doc)}>{t("Discard")}</Button>
            <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
            <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        {working && <ToolbarText><Spinner /> {t("X4Kit reads the game with the change")}</ToolbarText>}
        <ToolbarSpacer />
        {summary.mission && <Button icon={Glyph.Quest} variant="quiet" disabled={dirty} title={dirty ? t("Save first: the mission page reads the saved script") : undefined} onClick={() => openDocument(missionDoc(id))}>{t("As a mission")}</Button>}
        <Button icon={summary.own ? Glyph.Delete : Glyph.Reset} variant="quiet" disabled={!project || dirty || working || !(summary.own || summary.modified)} onClick={() => void back()}>{summary.own ? t("Remove from mod") : t("Reset to game")}</Button>
        <IconButton icon={Glyph.Code} label={t("What gets written")} disabled={!dirty} onClick={() => setPatch(true)} />
      </Toolbar>
      <header className="entity-head script-head">
        <span className="entity-icon entity-icon-large script-icon" aria-hidden="true"><span className="ui-glyph">{glyph(Glyph.Code)}</span></span>
        <div className="entity-title">
          <h1>{summary.name}</h1>
          <div className="entity-sub">
            <span>{summary.groupName ? summary.group : t(summary.group)}</span>
            {summary.own ? <span className="badge badge-added">{t("New in your mod")}</span> : summary.modified && <span className="badge badge-changed">{t("Changed by your mod")}</span>}
            <span className="entity-id">{id}</span>
          </div>
        </div>
      </header>
      {clash && (
        <div className="script-note"><Banner severity="warning">
          {t("This script has changed since you began to edit it. Your text is based on the older one.")}{" "}
          <Button onClick={keepMine}>{t("Keep my text")}</Button>{" "}
          <Button onClick={() => discard(doc)}>{t("Take the script as it is now")}</Button>
        </Banner></div>
      )}
      <Tabs className="script-tabs" label={t("Views of the script")} active={view} onChange={turn} tabs={[{ id: "steps", label: t("Steps") }, { id: "source", label: t("Source") }]}
        end={fresh.length ? <button type="button" className="script-problems script-problems-new" data-problems={fresh.length} onClick={() => go(fresh[0])}>{fresh.length === 1 ? t("1 problem") : t("%1 problems", fresh.length)}</button>
          : analysis.data && <span className="script-problems" data-problems={0}>{known ? t("No new problems (%1 that were there before)", known) : t("No problems")}</span>} />
      {fresh.length > 0 && (
        <div className="script-problem-list" role="alert">
          {fresh.slice(0, 4).map((p, i) => <EntityLink key={i} onClick={() => go(p)}>{t("Line %1", p.line)}: {problemText(p)}</EntityLink>)}
        </div>
      )}
      {saves.length > 0 && (
        <div className="script-note" data-saves={saves.length}><Banner severity="warning">
          {saves.slice(0, 3).map((p, i) => <div key={i}><EntityLink onClick={() => go(p)}>{t("Line %1", p.line)}</EntityLink>: {problemText(p)}</div>)}
        </Banner></div>
      )}
      <div className="script-body" inert={working}>
        {view === "source" ? (
          <ScriptSource value={text} script={id} readonly={false} analysis={analysis.data} current={analysis.of === text} place={place} onChange={(next) => change(next, false)} />
        ) : outline.error && outline.of === text ? (
          <ErrorState title={t("The steps cannot be shown while the source is broken")} error={fresh[0] ? `${t("Line %1", fresh[0].line)}: ${problemText(fresh[0])}` : outline.error} />
        ) : !outline.data ? <Skeleton /> : (
          <ScriptSteps nodes={outline.data} script={id} own={!!summary.own} readonly={false} chosen={chosen.cue} line={chosen.line} onChoose={(cue, line = "") => setChosen({ cue, line })} onOp={operate} />
        )}
      </div>
      {patch && <PatchDialog method="script.preview" id={id} changes={draft.changes} onClose={() => setPatch(false)} />}
      {asking && (
        <Dialog title={t("Save it with these problems?")} onClose={() => (asking.done(false), setAsking(null))}
          footer={<><Button onClick={() => (asking.done(false), setAsking(null))}>{t("Cancel")}</Button><Button variant="danger" data-save-anyway onClick={() => (asking.done(true), setAsking(null))}>{t("Save anyway")}</Button></>}>
          <p>{t("The game's own rules for scripts do not know this. The game may leave out these parts or the whole script.")}</p>
          <div className={cx("script-problem-list", "script-problem-all")}>{asking.problems.slice(0, 40).map((p, i) => <span key={i}>{t("Line %1", p.line)}: {problemText(p)}</span>)}</div>
        </Dialog>
      )}
    </div>
  );
}

// where a step begins in a text (the source view has no outline)
function lineOfCue(text: string, cue: string): number {
  const at = cue ? text.search(new RegExp(`<(cue|library)\\b[^>]*\\bname="${cue.replace(/\W/g, "")}"`)) : -1;
  return at < 0 ? 1 : text.slice(0, at).split("\n").length;
}
