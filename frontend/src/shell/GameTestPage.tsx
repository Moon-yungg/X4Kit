// "Test in the game": the mod into the game's folder, X4 started with a log, and afterwards what the game said about the
// mod, in plain words and one click away from the thing it is about (host/gametest.cpp)
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { dirtyDocs, scriptDoc, useDraftVersion, useSaving } from "../entities/drafts";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Banner, Button, EmptyState, EntityLink, ErrorState, Section, Skeleton, Spinner } from "../ui";
import { fail, saveAll } from "./documents";
import { documentOf, type Change } from "./ModView";
import { openDocument } from "./workbench";

export interface TestStatus {
  running: boolean;
  to: string;
  inPlace: boolean;
  installed: boolean;
  off: boolean;  // switched off in the game's list of extensions
  started: number | null;  // seconds since 1970
}
type FindingKind = "noPlace" | "manyPlaces" | "patch" | "model" | "script" | "interface" | "other";
export interface Finding {
  kind: FindingKind;
  mine: boolean;
  owner: string;
  text: string;
  count: number;
  path: string;
  selector: string;
  script: string;
  cue: string;
  scriptPath: string;
  line: number;
  model: string;
  modelThere: boolean;
  about: { kind: string; id: string; name: string }[];
}
export interface TestResult {
  since: number | null;
  running: boolean;
  source: "" | "log" | "list";
  written?: number;
  cut?: boolean;
  findings: Finding[];
}

// what it means for the one who makes the mod
export function meaning(f: Finding): { title: string; text: string } {
  switch (f.kind) {
    case "noPlace": return { title: t("A change does not find its place"), text: t("The game does not have what this change is about. It skipped the change; the rest of the mod works. Often another mod or a game update changed the place first.") };
    case "manyPlaces": return { title: t("A change fits several places"), text: t("The game does not know which one is meant and skipped the change. Often another mod has added a second one.") };
    case "patch": return { title: t("A change is written in a way the game does not take"), text: t("The game skipped it.") };
    case "model": return { title: t("A 3D model does not load"), text: f.modelThere ? t("The file is in your mod, but the game cannot read it. Import the model again.") : t("Your mod names this model, but it does not contain the file. Check the name, or import the model.") };
    case "script": return { title: f.script ? t("The script %1 has an error", f.script) : t("A script has an error"), text: f.line ? t("Line %1. What it was to do there did not happen.", f.line) : f.cue ? t("In the step %1. What it was to do there did not happen.", f.cue) : t("What it was to do there did not happen.") };
    case "interface": return { title: t("Something of the interface has an error"), text: t("A menu, a panel or the HUD may be missing or stand still.") };
    default: return { title: t("The game reports a problem"), text: t("X4Kit does not know this message. Its words are below.") };
  }
}

function FindingRow({ f }: { f: Finding }) {
  const [open, setOpen] = useState(false);
  const { title, text } = meaning(f);
  const file = f.scriptPath || f.path;
  return (
    <div className="check-group" data-finding={f.kind}>
      <div className="check-group-title">{title}{f.count > 1 && <span className="test-count">{t("%1 times", f.count)}</span>}</div>
      <div className="check-group-text">{text}</div>
      <div className="test-links">
        {f.about.map((a) => <EntityLink key={a.kind + a.id} title={a.id} onClick={() => openDocument(documentOf({ ...a, path: "" } as Change))}>{a.name || a.id}</EntityLink>)}
        {f.scriptPath ? <EntityLink title={f.scriptPath} onClick={() => openDocument(scriptDoc(f.scriptPath))}>{t("Open the script")}</EntityLink>
          : file && f.kind !== "model" && <EntityLink title={file} onClick={() => openDocument("file:" + file)}>{file}</EntityLink>}
        {f.model && <span className="test-path">{f.model}</span>}
        <Button variant="quiet" onClick={() => setOpen(!open)}>{open ? t("Hide the game's words") : t("The game's words")}</Button>
      </div>
      {open && <pre className="test-words">{f.text}</pre>}
    </div>
  );
}

const when = (seconds: number) => new Date(seconds * 1000).toLocaleString(document.documentElement.lang || undefined, { dateStyle: "medium", timeStyle: "short" });

export function GameTestPage() {
  const project = useGame().project;
  const generation = useGeneration();
  const saving = useSaving();
  useDraftVersion();
  const unsaved = dirtyDocs().filter((d) => !d.startsWith("facerecorder:")).length;
  const [status, setStatus] = useState<TestStatus | null>(null);
  const [result, setResult] = useState<TestResult | null>(null);
  const [error, setError] = useState("");
  const [starting, setStarting] = useState(false);
  const [waiting, setWaiting] = useState(0);  // when X4 was started from here and has not shown up yet
  const [others, setOthers] = useState(false);
  const [turn, setTurn] = useState(0);

  // the page looks every few seconds while it is seen: X4 comes and goes on its own
  useEffect(() => {
    if (!project || !generation) return;
    let live = true;
    let timer = 0;
    const look = () => {
      const next = () => live && (timer = window.setTimeout(look, 3000));
      if (document.hidden) return next();
      request<TestStatus>("test.status").then((s) => {
        if (!live) return;
        setStatus((was) => (JSON.stringify(was) === JSON.stringify(s) ? was : s));
        setWaiting((w) => (s.running || Date.now() - w > 120000 ? 0 : w));
        next();
      }, (e: Error) => live && setError(e.message));
    };
    look();
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [generation, project?.folder, turn]);
  const running = !!status?.running, started = status?.started ?? null;
  useEffect(() => {
    if (!project || !generation || !status) return;
    let live = true;
    request<TestResult>("test.result", { lang: gameLanguage() }).then((r) => live && setResult(r), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [generation, project?.folder, running, started, turn, !status]);

  if (!project) return <EmptyState icon={Glyph.Project} title={t("No mod is open")} />;
  if (error) return <ErrorState title={t("The test could not be read")} error={error} />;
  if (!status) return <Skeleton />;
  const start = async () => {
    setStarting(true);
    try {
      if (unsaved && !(await saveAll())) return;
      await request("test.start");
      setResult(null);
      setWaiting(Date.now());
      setTurn((n) => n + 1);
    } catch (e) {
      fail(e as Error);
    } finally {
      setStarting(false);
    }
  };
  const mine = result?.findings.filter((f) => f.mine) ?? [], rest = result?.findings.filter((f) => !f.mine) ?? [];
  return (
    <div className="start check">
      <div className="start-inner">
        <h1>{t("Test in the game: %1", project.name || project.id)}</h1>
        <p className="check-summary">{status.inPlace ? t("The mod already lies where the game loads it. X4Kit starts X4 and reads afterwards what the game says about it.")
          : t("X4Kit copies the mod to %1, starts X4 and reads afterwards what the game says about it.", status.to)}</p>
        <div className="test-start">
          <Button variant="primary" icon={Glyph.Play} disabled={running || starting || saving || waiting > 0} onClick={() => void start()} data-start-test>{unsaved ? t("Save and start X4") : t("Start X4")}</Button>
          {(starting || waiting > 0) && <span className="test-state"><Spinner /> {starting ? t("The mod is being built\u2026") : t("X4 is starting\u2026")}</span>}
          {running && <span className="test-state">{t("X4 is running. Quit it to change the mod and to see everything it said.")}</span>}
        </div>
        {status.off && <Banner severity="warning">{t("This mod is switched off in the game: turn it on there under Extensions, and start X4 again.")}</Banner>}
        {result && result.since !== null && (
          <Section title={t("Last run")} hint={started ? t("Started %1", when(started)) : t("Since the mod was installed, %1", when(result.since))} actions={<Button icon={Glyph.Refresh} onClick={() => setTurn((n) => n + 1)}>{t("Read again")}</Button>}>
            {result.source === "" ? <p className="form-note">{running || waiting > 0 ? t("The game has not written anything yet.") : t("The game has left no messages since then. It writes them once it has been started and quit.")}</p> : (
              <>
                <Banner severity={mine.length ? "warning" : "success"}>{mine.length ? t("The game reported %1 problems with your mod.", mine.length) : running ? t("No problem with your mod so far.") : t("The game reported no problem with your mod.")}</Banner>
                {!mine.length && <p className="form-note">{t("No error about your mod, that is all this says. Whether it plays as you meant it, you only see in the game.")}</p>}
                {result.cut && <p className="form-note">{t("The log is very large; only its beginning was read.")}</p>}
                {mine.map((f, i) => <FindingRow key={i} f={f} />)}
              </>
            )}
          </Section>
        )}
        {rest.length > 0 && (
          <Section title={t("Other messages of the game: %1", rest.length)} hint={t("From the game itself or from other mods. X4Kit sees no link to your mod.")} actions={<Button onClick={() => setOthers(!others)}>{others ? t("Hide") : t("Show")}</Button>}>
            {others && rest.map((f, i) => (
              <div key={i} className="check-row">
                <div className="check-text test-other">{f.owner && <span className="test-owner">{f.owner}</span>}{f.text}{f.count > 1 && ` (${t("%1 times", f.count)})`}</div>
              </div>
            ))}
          </Section>
        )}
      </div>
    </div>
  );
}
