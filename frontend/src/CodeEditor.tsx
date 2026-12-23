// Monaco for the file view: an editor (merged / base / patch) and a diff editor (the merged text against the edit).
// Monaco is imported on first use, so the shell, the tree and the tests never load it; Vite bundles its worker with the
// page, so the WebView never reaches a CDN. Only the editor worker is wired: XML is a Monarch mode and needs no other.
import { useEffect, useRef, useState } from "react";
import type * as Monaco from "monaco-editor";
import { request } from "./bridge";
import { gameLanguage, t } from "./i18n";
import { isDark, useTheme } from "./theme";

export type MonacoApi = typeof Monaco;
export type CodeInstance = Monaco.editor.IStandaloneCodeEditor;

// the editable editor that UI automation (scripts/ui/drive.mjs: ["fill", "monaco", text]) fills and reads
declare global {
  interface Window {
    __x4kitEditor?: {
      getValue(): string;
      setValue(text: string): void;
      type(text: string): void;
      hoverAt(text: string): boolean;
    };
  }
}

// Monaco's own strings (find widget, context menu): its NLS catalog has to run before the editor modules initialise,
// so it is picked once from the page language at first load; a later language switch keeps them as they were.
const nls: Record<string, () => Promise<unknown>> = {
  de: () => import("monaco-editor/nls/lang/de.js"),
  fr: () => import("monaco-editor/nls/lang/fr.js"),
  it: () => import("monaco-editor/nls/lang/it.js"),
  es: () => import("monaco-editor/nls/lang/es.js"),
  "pt-BR": () => import("monaco-editor/nls/lang/pt-br.js"),
  pl: () => import("monaco-editor/nls/lang/pl.js"),
  cs: () => import("monaco-editor/nls/lang/cs.js"),
  ru: () => import("monaco-editor/nls/lang/ru.js"),
  tr: () => import("monaco-editor/nls/lang/tr.js"),
  "zh-CN": () => import("monaco-editor/nls/lang/zh-cn.js"),
  "zh-TW": () => import("monaco-editor/nls/lang/zh-tw.js"),
  ja: () => import("monaco-editor/nls/lang/ja.js"),
  ko: () => import("monaco-editor/nls/lang/ko.js"),
};

interface HoverInfo {
  kind: "text" | "macro" | "component";
  ref?: string;
  text?: string;
  name?: string;
  path?: string;
  exists?: boolean;
  owner?: string;
  class?: string;
  component?: string;
  display?: string;
}

// the word under the mouse: a text reference {page,id} first, else a name (macros and components are identifiers)
export function wordAt(line: string, col: number): { text: string; start: number; end: number } | null {
  for (const re of [/\{\s*\d+\s*,\s*\d+\s*\}/g, /[A-Za-z0-9_]{3,}/g]) {
    for (const m of line.matchAll(re)) {
      const start = m.index ?? 0;
      if (col >= start && col <= start + m[0].length) return { text: m[0], start, end: start + m[0].length };
    }
  }
  return null;
}

// Monaco renders hover text as Markdown: game text must show as written
const plain = (s: string) => s.replace(/[\\`*_{}[\]()#+\-.!|<>~]/g, (c) => "\\" + c);

// readable names on hover: texts in the page's language, macros with their class, file and source (host hover.info)
function registerHover(monaco: MonacoApi) {
  const lang = gameLanguage();
  monaco.languages.registerHoverProvider("xml", {
    provideHover: async (model, position) => {
      const w = wordAt(model.getLineContent(position.lineNumber), position.column - 1);
      if (!w) return null;
      const info = await request<HoverInfo | null>("hover.info", { word: w.text, lang }).catch(() => null);
      if (!info) return null;
      const lines: string[] = [];
      if (info.kind === "text") {
        lines.push(plain(info.text ?? ""));
      } else {
        const kind = info.kind === "macro" ? t("hover.macro") : t("hover.component");
        lines.push(plain(info.display ? `${info.display}  (${kind})` : kind));
        if (info.class) lines.push(plain(t("hover.class", { cls: info.class })));
        lines.push(plain(info.exists ? info.path ?? "" : t("hover.missing", { path: info.path ?? "" })));
        lines.push(plain(t("hover.source", { source: info.owner || t("hover.baseGame") })));
      }
      return {
        range: new monaco.Range(position.lineNumber, w.start + 1, position.lineNumber, w.end + 1),
        contents: lines.map((value) => ({ value })),
      };
    },
  });
}

let loading: Promise<MonacoApi> | null = null;
function loadMonaco(): Promise<MonacoApi> {
  loading ??= (async () => {
    try {
      await nls[document.documentElement.lang]?.();
    } catch (e) {
      console.error("Monaco language pack:", e);
    }
    const { default: EditorWorker } = await import("monaco-editor/editor/editor.worker.js?worker");
    self.MonacoEnvironment = { getWorker: () => new EditorWorker() };
    const monaco = await import("monaco-editor");
    defineTheme(monaco);
    registerHover(monaco);
    return monaco;
  })();
  return loading;
}

// (one theme for all editors: whichever hears of a change first gives it the page's new colours)
let themed = "";
function useMonaco(): MonacoApi | null {
  const [api, setApi] = useState<MonacoApi | null>(null);
  const { dark, accent } = useTheme();
  useEffect(() => {
    if (!api || themed === `${dark}${accent}`) return;
    themed = `${dark}${accent}`;
    defineTheme(api);
  }, [api, dark, accent]);
  useEffect(() => {
    let live = true;
    loadMonaco().then((m) => live && setApi(m), (e: Error) => console.error("Monaco:", e));
    return () => {
      live = false;
    };
  }, []);
  return api;
}

// styles.css tokens as Monaco colours (hex without "#", alpha optional)
function token(name: string, fallback: string): string {
  const v = getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  if (/^#[\da-f]{6}([\da-f]{2})?$/i.test(v)) return v.slice(1);
  if (/^#[\da-f]{3}$/i.test(v)) return [...v.slice(1)].map((c) => c + c).join("");
  const m = v.match(/^rgba?\(\s*([\d.]+)[,\s]+([\d.]+)[,\s]+([\d.]+)(?:\s*[,/]\s*([\d.]+))?\s*\)$/i);
  if (!m) return fallback;
  const hex = (n: number) => Math.max(0, Math.min(255, Math.round(n))).toString(16).padStart(2, "0");
  return hex(+m[1]) + hex(+m[2]) + hex(+m[3]) + (m[4] === undefined ? "" : hex(+m[4] * 255));
}

const THEME = "x4kit";
function defineTheme(monaco: MonacoApi): void {
  const c = (name: string, fallback: string) => "#" + token(name, fallback);
  monaco.editor.defineTheme(THEME, {
    base: isDark() ? "vs-dark" : "vs",
    inherit: true,
    rules: [
      { token: "tag", foreground: token("--accent", "5ea0ef") },
      { token: "comment", foreground: token("--text-dim", "9a9ca3"), fontStyle: "italic" },
    ],
    colors: {
      "editor.background": c("--bg", "1e1f22"),
      "editor.foreground": c("--text", "dcdde0"),
      "editorGutter.background": c("--bg", "1e1f22"),
      "editorLineNumber.foreground": c("--text-dim", "9a9ca3"),
      "editorLineNumber.activeForeground": c("--text", "dcdde0"),
      "editorCursor.foreground": c("--accent", "5ea0ef"),
      "editor.lineHighlightBackground": c("--bg-panel", "26272b"),
      "editor.selectionBackground": c("--bg-selected", "2d4a6b"),
      "editor.inactiveSelectionBackground": c("--bg-hover", "2f3136"),
      "editorWidget.background": c("--bg-panel", "26272b"),
      "editorWidget.foreground": c("--text", "dcdde0"),
      "editorWidget.border": c("--border", "3a3c42"),
      "editorHoverWidget.background": c("--bg-panel", "26272b"),
      "editorHoverWidget.border": c("--border", "3a3c42"),
      "input.background": c("--bg", "1e1f22"),
      "input.foreground": c("--text", "dcdde0"),
      "input.border": c("--border", "3a3c42"),
      focusBorder: c("--accent", "5ea0ef"),
      "menu.background": c("--bg-panel", "26272b"),
      "menu.foreground": c("--text", "dcdde0"),
      "menu.selectionBackground": c("--bg-selected", "2d4a6b"),
      "menu.border": c("--border", "3a3c42"),
      "diffEditor.insertedTextBackground": c("--code-inserted", "7cc47f33"),
      "diffEditor.removedTextBackground": c("--code-removed", "ef6b6b33"),
      "diffEditor.insertedLineBackground": c("--code-inserted-line", "7cc47f1a"),
      "diffEditor.removedLineBackground": c("--code-removed-line", "ef6b6b1a"),
    },
  });
}

// shared options: large files (wares.xml is several MB) stay responsive with no minimap, no word-based suggestions,
// no occurrence highlighting and Monaco's large-file mode (tokenisation and folding capped for huge models)
function baseOptions(): Monaco.editor.IEditorOptions {
  const css = getComputedStyle(document.documentElement);
  return {
    automaticLayout: true,
    theme: THEME,
    minimap: { enabled: false },
    scrollBeyondLastLine: false,
    largeFileOptimizations: true,
    occurrencesHighlight: "off",
    selectionHighlight: false,
    renderWhitespace: "none",
    stickyScroll: { enabled: false },
    fontFamily: css.getPropertyValue("--mono").trim(),
    fontSize: Number.parseFloat(css.getPropertyValue("--code-size")) || 12,
    fontWeight: "normal",
    fixedOverflowWidgets: true,
  } as Monaco.editor.IEditorOptions;
}

// `onReady`: the editor for a page that adds to it (marks, suggestions); what it returns runs when the editor goes
export function CodeEditor({ value, onChange, readOnly = false, language = "xml", label, onReady }: {
  value: string;
  onChange?: (text: string) => void;
  readOnly?: boolean;
  language?: string;
  label: string;
  onReady?: (editor: CodeInstance, monaco: MonacoApi) => () => void;
}) {
  const monaco = useMonaco();
  const host = useRef<HTMLDivElement>(null);
  const editor = useRef<Monaco.editor.IStandaloneCodeEditor | null>(null);
  const change = useRef(onChange);
  change.current = onChange;
  // the last text this editor reported: the parent echoing it back as value needs no (multi-MB) compare or reset
  const reported = useRef<string | null>(null);

  useEffect(() => {
    if (!monaco || !host.current) return;
    const model = monaco.editor.createModel(value, language);
    model.updateOptions({ tabSize: 4, insertSpaces: true });
    const ed = monaco.editor.create(host.current, {
      ...baseOptions(),
      model,
      readOnly,
      wordBasedSuggestions: "off",
      quickSuggestions: false,
      ariaLabel: label,
    } as Monaco.editor.IStandaloneEditorConstructionOptions);
    editor.current = ed;
    const sub = ed.onDidChangeModelContent(() => {
      if (!change.current) return;
      const text = ed.getValue();
      reported.current = text;
      change.current(text);
    });
    const hook = {
      getValue: () => ed.getValue(),
      setValue: (text: string) => model.setValue(text),
      // types at the cursor as a key press would (one undoable edit)
      type: (text: string) => ed.trigger("automation", "type", { text }),
      // puts the cursor inside the first occurrence of `text` and shows the hover there (background UI checks)
      hoverAt: (text: string) => {
        const match = model.findMatches(text, false, false, true, null, false)[0];
        if (!match) return false;
        ed.setPosition({ lineNumber: match.range.startLineNumber, column: match.range.startColumn + 1 });
        ed.revealPositionInCenter(ed.getPosition()!);
        ed.trigger("automation", "editor.action.showHover", {});
        return true;
      },
    };
    if (!readOnly) window.__x4kitEditor = hook;
    const gone = onReady?.(ed, monaco);
    return () => {
      gone?.();
      if (window.__x4kitEditor === hook) delete window.__x4kitEditor;
      sub.dispose();
      ed.dispose();
      model.dispose();
      editor.current = null;
    };
    // the editor lives as long as the component; value, readOnly and label follow in the effects below
  }, [monaco, language]);

  useEffect(() => {
    const model = editor.current?.getModel();
    if (!model || value === reported.current) return;
    if (model.getValue() !== value) model.setValue(value);
  }, [value, monaco]);

  useEffect(() => {
    editor.current?.updateOptions({ readOnly, ariaLabel: label });
  }, [readOnly, label, monaco]);

  if (!monaco) return <p className="note">{t("code.loading")}</p>;
  return <div ref={host} className="code-editor" aria-label={label} />;
}

// read-only side-by-side diff: original left, modified right; computed in the editor worker, off the page thread
export function DiffView({ original, modified, label }: { original: string; modified: string; label: string }) {
  const monaco = useMonaco();
  const host = useRef<HTMLDivElement>(null);
  const models = useRef<{ original: Monaco.editor.ITextModel; modified: Monaco.editor.ITextModel } | null>(null);

  useEffect(() => {
    if (!monaco || !host.current) return;
    const m = { original: monaco.editor.createModel(original, "xml"), modified: monaco.editor.createModel(modified, "xml") };
    models.current = m;
    const ed = monaco.editor.createDiffEditor(host.current, {
      ...baseOptions(),
      readOnly: true,
      originalEditable: false,
      renderSideBySide: true,
      ignoreTrimWhitespace: false,
      hideUnchangedRegions: { enabled: true },
      maxComputationTime: 10000,
      ariaLabel: label,
    } as Monaco.editor.IStandaloneDiffEditorConstructionOptions);
    ed.setModel(m);
    return () => {
      ed.dispose();
      m.original.dispose();
      m.modified.dispose();
      models.current = null;
    };
  }, [monaco]);

  useEffect(() => {
    const m = models.current;
    if (!m) return;
    if (m.original.getValue() !== original) m.original.setValue(original);
    if (m.modified.getValue() !== modified) m.modified.setValue(modified);
  }, [original, modified, monaco]);

  if (!monaco) return <p className="note">{t("code.loading")}</p>;
  return <div ref={host} className="code-editor" aria-label={label} />;
}
