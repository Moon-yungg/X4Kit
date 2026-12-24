// A script as it is written: Monaco with the names in it marked and linked, the problems underlined, and what the game's
// schema allows suggested while typing
import type * as Monaco from "monaco-editor";
import { useEffect, useRef, useState } from "react";
import { CodeEditor, type CodeInstance, type MonacoApi } from "../CodeEditor";
import { kindById } from "../entities/model";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { Button, EntityLink } from "../ui";
import { ThingDialog } from "./Attributes";
import { describe, elementCounts, openThing, placeAt, problemText, type Analysis, type Mark, type Thing } from "./model";

const plain = (s: string) => s.replace(/[\\`*_{}[\]()#+\-.!|<>~]/g, (c) => "\\" + c);
export const kindName = (kind: string) =>
  kind === "text" ? t("Text") : kind === "script" ? t("Script") : kind === "cue" ? t("Step") : kind === "character" ? t("Person") : kind ? t(kindById(kind)?.label ?? kind) : "";

// one provider for every script page: Monaco asks by language, the pages' models say that they want it
const suggesting = new WeakSet<Monaco.editor.ITextModel>();
let registered = false;
function registerSuggestions(monaco: MonacoApi) {
  if (registered) return;
  registered = true;
  monaco.languages.registerCompletionItemProvider("xml", {
    triggerCharacters: ["<", " ", '"', "'", "."],
    provideCompletionItems: async (model, position) => {
      if (!suggesting.has(model)) return { suggestions: [] };
      const place = placeAt(model.getValueInRange(new monaco.Range(1, 1, position.lineNumber, position.column)));
      if (!place || !place.names.length) return { suggestions: [] };
      const word = model.getWordUntilPosition(position);
      const range = new monaco.Range(position.lineNumber, word.startColumn, position.lineNumber, word.endColumn);
      const Kind = monaco.languages.CompletionItemKind, Rule = monaco.languages.CompletionItemInsertTextRule.InsertAsSnippet;
      if (place.tag !== undefined && !place.start) {
        const help = await describe([...place.names, place.tag]).catch(() => null);
        if (!help) return { suggestions: [] };
        if (place.attribute) {
          const a = help.attributes.find((x) => x.name === place.attribute);
          // (a value such as killmethod.collided is one word here, the editor's end at the dot)
          const line = model.getLineContent(position.lineNumber).slice(0, position.column - 1);
          const from = position.column - (/[\w.]*$/.exec(line)?.[0].length ?? 0);
          return { suggestions: (a?.choices ?? []).map((c) => ({ label: c.value, kind: Kind.EnumMember, insertText: c.value, documentation: c.help, range: new monaco.Range(position.lineNumber, from, position.lineNumber, position.column) })) };
        }
        return {
          suggestions: help.attributes.filter((a) => !place.used.includes(a.name)).map((a, i) => ({
            label: a.name, kind: Kind.Property, insertText: `${a.name}="$1"`, insertTextRules: Rule, documentation: a.help, detail: a.required ? t("needed") : undefined,
            sortText: (a.required ? "0" : "1") + String(i).padStart(4, "0"), range,
            command: { id: "editor.action.triggerSuggest", title: "" },
          })),
        };
      }
      const [help, counts] = await Promise.all([describe(place.names).catch(() => null), elementCounts(place.names)]);
      // (the editor has closed a "<" by itself: that ">" goes with it)
      const closed = model.getLineContent(position.lineNumber)[word.endColumn - 1] === ">" ? 1 : 0;
      const whole = place.start ? range.setEndPosition(position.lineNumber, word.endColumn + closed) : range;
      const order = [...(help?.children ?? [])].sort((a, b) => (counts[b.name] ?? 0) - (counts[a.name] ?? 0));
      return {
        suggestions: order.map((c, i) => ({
          label: { label: c.name, description: c.label ? t(c.label) : "" }, kind: Kind.Field, documentation: c.help, filterText: c.name, sortText: String(i).padStart(5, "0"),
          insertText: (place.start ? "" : "<") + `${c.name}$1/>`, insertTextRules: Rule, range: whole,
        })),
      };
    },
  });
}

export function ScriptSource({ value, script, readonly, analysis, current, place, onChange }: {
  value: string;
  script: string;
  readonly: boolean;
  analysis: Analysis | null;
  current: boolean;  // the analysis is that of `value`
  place: { line: number; column: number; key: number } | null;  // where to go
  onChange: (text: string) => void;
}) {
  const editor = useRef<CodeInstance | null>(null), api = useRef<MonacoApi | null>(null);
  const decorations = useRef<Monaco.editor.IEditorDecorationsCollection | null>(null);
  const [ready, setReady] = useState(0);
  const [here, setHere] = useState<Thing | null>(null);
  const [cue, setCue] = useState("");
  const [choosing, setChoosing] = useState(false);
  const found = useRef(analysis);
  found.current = analysis;
  // the marks move with the text while the next answer is on its way: their own ranges are asked, not the old lines
  const marks = useRef<Mark[]>([]);
  const thingAt = (at: Monaco.IPosition | null): Thing | null => {
    const ranges = decorations.current?.getRanges() ?? [];
    const i = at ? ranges.findIndex((r) => r.containsPosition(at)) : -1;
    return i < 0 ? null : (found.current?.things[marks.current[i]?.[3]] ?? null);
  };
  const look = useRef(thingAt);
  look.current = thingAt;

  const onReady = (ed: CodeInstance, monaco: MonacoApi) => {
    editor.current = ed;
    api.current = monaco;
    decorations.current = ed.createDecorationsCollection();
    registerSuggestions(monaco);
    const model = ed.getModel()!;
    model.updateOptions({ tabSize: 2 });
    if (!readonly) {
      suggesting.add(model);
      ed.updateOptions({ quickSuggestions: { strings: true, other: true, comments: false }, suggest: { showWords: false } });
    }
    const subs = [
      ed.onDidChangeCursorPosition((e) => {
        setHere(look.current(e.position));
        const line = e.position.lineNumber;
        let last = "";
        for (const m of found.current?.marks ?? []) {
          if (m[0] > line) break;
          last = m[4];
        }
        setCue(last);
      }),
      ed.onMouseDown((e) => {
        if (!(e.event.ctrlKey || e.event.metaKey)) return;
        const thing = look.current(e.target.position);
        if (thing?.kind) openThing(thing, script);
      }),
    ];
    setReady((n) => n + 1);
    return () => {
      subs.forEach((s) => s.dispose());
      editor.current = null;
      decorations.current = null;
    };
  };

  useEffect(() => {
    const monaco = api.current, model = editor.current?.getModel();
    if (!monaco || !model || !analysis || !current) return;
    marks.current = analysis.marks;
    decorations.current?.set(analysis.marks.map(([line, column, length, key]) => {
      const thing = analysis.things[key];
      const hover = [plain(`${thing?.name ?? key}  (${kindName(thing?.kind ?? "")})`), ...(thing?.kind ? [plain(t("Ctrl+click opens it"))] : [])];
      return { range: new monaco.Range(line, column, line, column + length), options: { inlineClassName: thing?.kind ? "script-mark script-mark-link" : "script-mark", hoverMessage: hover.map((text) => ({ value: text })) } };
    }));
    monaco.editor.setModelMarkers(model, "x4kit", analysis.problems.map((p) => ({
      startLineNumber: p.line, startColumn: p.column, endLineNumber: p.line, endColumn: p.column + p.length, message: problemText(p),
      severity: p.known ? monaco.MarkerSeverity.Info : monaco.MarkerSeverity.Error,
    })));
  }, [analysis, current, ready]);

  useEffect(() => {
    if (!place || !editor.current) return;
    editor.current.setPosition({ lineNumber: place.line, column: place.column });
    editor.current.revealLineInCenter(place.line);
    editor.current.focus();
  }, [place, ready]);

  return (
    <div className="script-source">
      <div className="script-source-code"><CodeEditor value={value} onChange={onChange} readOnly={readonly} label={t("Source")} onReady={onReady} /></div>
      <div className="script-source-bar">
        {cue && <span title={t("The step the cursor is in")}>{cue}</span>}
        {here ? <span className="script-here">{here.kind ? <EntityLink data-here onClick={() => openThing(here, script)}>{here.name}</EntityLink> : here.name} <span className="nav-id">{kindName(here.kind)}</span></span>
          : <span className="script-hint">{t("Marked names: Ctrl+click opens them, or put the cursor on one.")}</span>}
        <span className="status-space" />
        {!readonly && <Button variant="quiet" icon={Glyph.Search} data-insert-name onClick={() => setChoosing(true)}>{t("Insert a name")}</Button>}
      </div>
      {choosing && <ThingDialog onClose={() => setChoosing(false)} onPick={(literal) => {
        setChoosing(false);
        const ed = editor.current;
        if (!ed) return;
        ed.executeEdits("x4kit", [{ range: ed.getSelection()!, text: literal, forceMoveMarkers: true }]);
        ed.focus();
      }} />}
    </div>
  );
}
