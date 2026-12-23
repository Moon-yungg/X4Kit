// One virtual file: the merged XML the game sees (editable), the base file, what each extension did, overlaps, and
// the patch that turns the merged file into the edited text; the text views are Monaco (CodeEditor.tsx)
import { lazy, Suspense, useEffect, useRef, useState } from "react";
import { request } from "./bridge";
import { CodeEditor, DiffView } from "./CodeEditor";
import { discard, isDirty, justSaved, useDraft, useSaving } from "./entities/drafts";
import { editFile, fileDoc, fileRead, rebaseFile } from "./fileDraft";
import type { FileEntry } from "./FileTree";
import { t } from "./i18n";
import type { ProjectInfo } from "./project";
import { shortcutText } from "./shell/commands";
import { saveDocument } from "./shell/documents";
import { pinDocument } from "./shell/workbench";
import { Banner, Button } from "./ui";

const ModelView = lazy(() => import("./ModelView"));  // brings three.js

interface Step {
  owner: string;
  origin: string;
  kind: "patch" | "replaced" | "appended" | "ignored";
  applied: number;
  skipped: number;
  errors: number;
  messages: { op: number; kind: string; sel: string; status: string; message: string }[];
}

interface Overlap {
  kind: string;
  target: string;
  earlier: string;
  later: string;
  earlierSel: string;
  laterSel: string;
}

interface Merged {
  text: string;
  steps: Step[];
  overlaps: Overlap[];
}

type Tab = "merged" | "base" | "patch" | "changes" | "model";

// (one per file: the panel gives it the path as its key)
export function FileView({ file, project, generation }: {
  file: FileEntry;
  project: ProjectInfo | null;
  generation: number;
}) {
  const doc = fileDoc(file.path);
  const draft = useDraft(doc);
  const saving = useSaving();
  const isXml = file.name.toLowerCase().endsWith(".xml");
  const [tab, setTab] = useState<Tab>("merged");
  const [merged, setMerged] = useState<Merged | null>(null);
  const [clash, setClash] = useState(false);  // the file changed underneath the edits
  const before = useRef<string | null>(null);
  const [base, setBase] = useState<string | null>(null);
  const [patch, setPatch] = useState<{ ops: number; diff: string } | null>(null);
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);

  // read again after every load: the edits stand in the drafts, the text before stays on screen meanwhile
  useEffect(() => {
    setBase(null);
    setPatch(null);
    setError("");
    if (!isXml) return;
    let live = true;
    request<Merged>("files.merged", { path: file.path }).then(
      (m) => {
        if (!live) return;
        setClash(fileRead(doc, m.text, before.current));
        before.current = m.text;
        setMerged(m);
      },
      (e: Error) => live && setError(e.message),
    );
    return () => {
      live = false;
    };
  }, [doc, file.path, isXml, generation]);
  const edited = draft.changes.text?.text ?? justSaved(doc)?.text?.text ?? merged?.text ?? "";
  const edit = (text: string) => {
    if (!merged || text === edited) return;
    pinDocument(doc);
    editFile(doc, text, merged.text);
  };

  useEffect(() => {
    if (tab !== "base" || base !== null || !isXml) return;
    let live = true;
    request<{ text: string }>("files.raw", { path: file.path }).then(
      (r) => live && setBase(r.text),
      (e: Error) => live && setBase(e.message),
    );
    return () => {
      live = false;
    };
  }, [tab, base, file.path, isXml]);

  const preview = () => {
    setBusy(true);
    setTab("patch");
    request<{ ops: number; diff: string }>("patch.preview", { path: file.path, text: edited })
      .then(setPatch, (e: Error) => setPatch({ ops: -1, diff: e.message }))
      .finally(() => setBusy(false));
  };

  const header = (
    <header className="file-header">
      <div className="file-path">{file.path}</div>
      <div className="file-meta">
        {[file.source && t("file.source", { source: file.source }), file.patches.length > 0 && t("file.patches", { list: file.patches.join(", ") })].filter(Boolean).join(" \u00B7 ")}
      </div>
    </header>
  );

  if (!isXml)
    return (
      <section className="file-view">
        {header}
        {/\.(xmf|xac)$/i.test(file.name) ? (
          <Suspense fallback={<p className="note">{t("model.loading")}</p>}>
            <ModelView path={file.path} generation={generation} />
          </Suspense>
        ) : (
          <p className="note">{t("file.notXml", { size: file.size })}</p>
        )}
      </section>
    );

  const changed = merged !== null && isDirty(doc);
  // macro and component files have a 3D view of what the game loads (not of unwritten edits)
  const hasModel = merged !== null && /<(macros?|components?)[\s>]/.test(merged.text.slice(0, 4000));
  const tabs: Tab[] = ["merged", "base", "patch", "changes", ...(hasModel ? ["model" as const] : [])];
  return (
    <section className="file-view">
      {header}
      <div className="tabs" role="tablist">
        {tabs.map((k) => (
          <button key={k} role="tab" aria-selected={tab === k} className={tab === k ? "tab active" : "tab"} onClick={() => setTab(k)}>
            {k === "changes" ? t("code.changes") : k === "model" ? t("model.tab") : t(`tab.${k}`)}
          </button>
        ))}
        <span className="spacer" />
        <button className="action" disabled={!changed || busy} onClick={preview}>
          {t("action.previewPatch")}
        </button>
        <button className="action primary" disabled={!changed || busy || saving || clash} onClick={() => void saveDocument(doc)}
          title={project ? t("action.authorHint", { name: project.name || project.id }) + "\n" + shortcutText("Ctrl+S") : shortcutText("Ctrl+S")}>
          {t("action.author")}
        </button>
        <button className="action" disabled={!changed || saving} onClick={() => (discard(doc), setClash(false))}>
          {t("action.revert")}
        </button>
      </div>
      {error && <p className="error">{error}</p>}
      {clash && changed && (
        <Banner severity="warning">
          {t("This file has changed since you began to edit it. The tab \u201C%1\u201D shows the difference between the file now and your text.", t("code.changes"))}{" "}
          <Button onClick={() => merged && (rebaseFile(doc, merged.text), setClash(false))}>{t("Keep my text")}</Button>{" "}
          <Button onClick={() => (discard(doc), setClash(false))}>{t("Take the file as it is now")}</Button>
        </Banner>
      )}
      <div className="editor-area">
        {/* the edit stays mounted while other tabs show: no multi-MB model rebuild, and undo and scroll survive */}
        {merged ? (
          <div className="code-pane" hidden={tab !== "merged"}>
            <CodeEditor value={edited} onChange={edit} label={t("tab.merged")} />
          </div>
        ) : (
          tab === "merged" && !error && <p className="note">{t("file.merging")}</p>
        )}
        {tab === "base" &&
          (base !== null ? <CodeEditor value={base} readOnly label={t("tab.base")} /> : <p className="note">{t("file.loading")}</p>)}
        {tab === "patch" &&
          (patch ? (
            <>
              <p className={patch.ops < 0 ? "error" : "note"}>
                {patch.ops < 0 ? t("patch.failed") : t("patch.ops", { n: patch.ops })}
              </p>
              <CodeEditor value={patch.diff} readOnly label={t("tab.patch")} />
            </>
          ) : (
            <p className="note">{busy ? t("patch.working") : t("patch.hint")}</p>
          ))}
        {tab === "changes" &&
          merged &&
          (changed ? (
            <DiffView original={merged.text} modified={edited} label={t("code.changes")} />
          ) : (
            <p className="note">{t("code.noChanges")}</p>
          ))}
        {tab === "model" && (
          <Suspense fallback={<p className="note">{t("model.loading")}</p>}>
            <ModelView path={file.path} generation={generation} />
          </Suspense>
        )}
      </div>
      {merged && tab !== "model" && (
        <div className="details">
          <h2>{t("steps.title")}</h2>
          {merged.steps.length === 0 && <p className="note">{t("steps.none")}</p>}
          <ul className="steps">
            {merged.steps.map((s, i) => (
              <li key={i} className={s.errors ? "step has-errors" : "step"}>
                <span className="step-origin">{s.origin}</span>{" "}
                <span className="step-summary">
                  {s.kind === "patch"
                    ? t("steps.patch", { applied: s.applied, skipped: s.skipped, errors: s.errors })
                    : t(`steps.${s.kind}`)}
                </span>
                {s.messages.map((m) => (
                  <div key={m.op} className="step-message">
                    {m.kind} <code>{m.sel}</code>: {m.status}
                    {m.message && ` (${m.message})`}
                  </div>
                ))}
              </li>
            ))}
          </ul>
          <h2>{t("overlaps.title", { n: merged.overlaps.length })}</h2>
          <ul className="overlaps">
            {merged.overlaps.map((o, i) => (
              <li key={i}>
                {t("overlaps.line", { later: o.later, kind: t(`overlap.${o.kind.replace(" ", "_")}`), earlier: o.earlier })}{" "}
                <code>{o.target}</code>
              </li>
            ))}
          </ul>
        </div>
      )}
    </section>
  );
}
