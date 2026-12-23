// A script as its steps: on the left every step (cue) in its place, on the right what sets the chosen one going and what
// it does, each line with a small form. Every change goes through the host, which refuses what the game's schema does.
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { Button, cx, EmptyState, IconButton, SearchField, Skeleton, TextField, Tree, type TreeNode } from "../ui";
import { AddDialog } from "./AddElement";
import { AttributeForm, Pieces } from "./Attributes";
import { attributeWords } from "./words";
import { attributeOf, cuesOf, elementName, linesOf, namesTo, useDescribed, type CueRow, type ScriptNode, type ScriptOp } from "./model";
import { folded } from "../folded";

const canHold = (n: ScriptNode) => /^(do_(if|elseif|else|all|any|while|for_each)|check_any|check_all|conditions|actions|params|run_actions|include_actions|signal_cue|signal_cue_instantly)$/.test(n.name ?? "");

interface Adding {
  title: string;
  op: Omit<ScriptOp, "name" | "values">;
  names: string[];
}

function Line({ node, level, open, names, script, readonly, onToggle, run, onAdd }: {
  node: ScriptNode;
  level: number;
  open: boolean;
  names: () => string[];
  script: string;
  readonly: boolean;
  onToggle: () => void;
  run: (op: ScriptOp) => void;
  onAdd: (adding: Adding) => void;
}) {
  const help = useDescribed(open ? names() : null);
  if (node.comment !== undefined) return <div className="script-line script-comment" style={{ paddingLeft: `calc(${level} * var(--script-indent) + var(--space-8))` }} title={node.comment}>{node.comment}</div>;
  const at = node.at!;
  const part = node.name === "conditions" || node.name === "actions";
  const attributes = node.attributes ?? [];
  const add = (inside: boolean) => {
    const cut = at.lastIndexOf("/");
    onAdd(inside
      ? { title: t("Add inside: %1", elementName(node)), op: { kind: "insert", at }, names: names() }
      : { title: t("Add after: %1", elementName(node)), op: { kind: "insert", at: at.slice(0, Math.max(0, cut)), index: Number(at.slice(cut + 1)) + 1 }, names: names().slice(0, -1) });
  };
  return (
    <div className={cx("script-line", open && "script-line-open", part && "script-line-part")} data-line={at} data-name={node.name} style={{ marginLeft: `calc(${level} * var(--script-indent))` }}>
      <div className="script-line-head" onClick={onToggle}>
        <span className="script-line-name" title={node.name}>{elementName(node)}</span>
        <span className="script-line-values">
          {node.words?.length ? <span>{node.words.map((w) => (typeof w === "string" ? w : t(w.key))).join(" ").replace(/\( /g, "(").replace(/ \)/g, ")")}</span>
            : attributes.filter((a) => a.name !== "comment").map((a) => (
              <span key={a.name} className="script-line-value"><span className="script-line-key" title={a.name}>{attributeWords.has(a.name) ? t(attributeWords.get(a.name)!) : a.name}</span> {a.pieces ? <Pieces pieces={a.pieces} script={script} /> : a.value}</span>
            ))}
          {node.text && <span>{node.text}</span>}
          {attributeOf(node, "comment") && <span className="script-line-note">{attributeOf(node, "comment")}</span>}
        </span>
        {!readonly && (
          <span className="script-line-actions" onClick={(e) => e.stopPropagation()}>
            {canHold(node) && <IconButton icon={Glyph.Add} label={t("Add inside")} data-add-inside={at} onClick={() => add(true)} />}
            {!part && <IconButton icon={Glyph.ArrowNext} label={t("Add after this")} data-add-after={at} onClick={() => add(false)} />}
            {!part && <IconButton icon={Glyph.Up} label={t("Move up")} onClick={() => run({ kind: "move", at, by: -1 })} />}
            {!part && <IconButton icon={Glyph.ChevronDown} label={t("Move down")} onClick={() => run({ kind: "move", at, by: 1 })} />}
            {!part && <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={() => run({ kind: "duplicate", at })} />}
            <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => run({ kind: "remove", at })} />
          </span>
        )}
      </div>
      {open && (
        <div className="script-line-form">
          {!help ? <Skeleton /> : (
            <>
              {help.help && <p className="script-add-help">{help.help}</p>}
              <AttributeForm help={help} script={script} readonly={readonly} values={Object.fromEntries(attributes.map((a) => [a.name, a.value]))} pieces={Object.fromEntries(attributes.map((a) => [a.name, a.pieces]))}
                onChange={(name, value) => run({ kind: "set", at, values: { [name]: value } })} />
            </>
          )}
        </div>
      )}
    </div>
  );
}

export function ScriptSteps({ nodes, script, own, readonly, chosen, line, onChoose, onOp }: {
  nodes: ScriptNode[];
  script: string;
  own: boolean;  // a script of the mod: its steps may be renamed
  readonly: boolean;
  chosen: string;  // the step, by its name
  line: string;  // the open line, by its place
  onChoose: (cue: string, line?: string) => void;
  onOp: (op: ScriptOp) => Promise<string>;  // resolves with the place the change is at now
}) {
  const [query, setQuery] = useState("");
  const [closed, setClosed] = useState<ReadonlySet<string>>(new Set());
  const [settings, setSettings] = useState(false);
  const [adding, setAdding] = useState<Adding | null>(null);
  const box = useRef<HTMLDivElement>(null), tree = useRef<HTMLDivElement>(null);
  const cues = useMemo(() => cuesOf(nodes), [nodes]);
  const byPlace = useMemo(() => new Map(nodes.filter((n) => n.at !== undefined).map((n) => [n.at!, n])), [nodes]);
  const nameOf = (c: CueRow) => attributeOf(c.node, "name") || attributeOf(c.node, "ref") || c.node.at!;
  const cue = cues.find((c) => nameOf(c) === chosen) ?? cues[0];
  const lines = useMemo(() => (cue ? linesOf(nodes, cue) : []), [nodes, cue]);
  const names = (at: string) => namesTo(byPlace, at);

  const roots = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const made = new Map<string, TreeNode>();
    const top: TreeNode[] = [];
    for (const c of cues) {
      // beside its name what sets it going
      const trigger = nodes.slice(c.first, Math.min(c.last, c.first + 12)).find((n) => n.name?.startsWith("event_") && n.depth > c.node.depth && n.depth <= c.node.depth + 3);
      const label = nameOf(c), hint = c.node.name === "library" ? t("Building block") : trigger && elementName(trigger);
      const node: TreeNode = { id: c.node.at!, label, hint: hint || undefined };
      made.set(node.id, node);
      if (words.length) {
        if (words.every((w) => folded(`${label} ${hint ?? ""}`).includes(w))) top.push(node);
        continue;
      }
      const parent = made.get(c.parent);
      if (parent) (parent.children ??= []).push(node);
      else top.push(node);
    }
    return top;
  }, [cues, nodes, query]);
  const expanded = useMemo(() => new Set(cues.map((c) => c.node.at!).filter((at) => !closed.has(at))), [cues, closed]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => 30, overscan: 12, getItemKey: (i) => lines[i].at ?? `c${lines[i].line}` });
  const target = lines.findIndex((l) => l.at === line);
  useEffect(() => {
    if (target >= 0) virtual.scrollToIndex(target, { align: "auto" });
  }, [target, cue?.node.at]);  // eslint-disable-line react-hooks/exhaustive-deps
  const cueHelp = useDescribed(cue && settings ? names(cue.node.at!) : null);

  const run = (op: ScriptOp) => onOp(op).then((at) => {
    // (after a removal the place is what held it)
    if (op.kind !== "remove" && op.at !== cue?.node.at) onChoose(cue ? nameOf(cue) : "", at);
    return at;
  });
  const quiet = (op: ScriptOp) => void run(op).catch(fail);
  const addCue = (under: string) => void onOp({ kind: "insert", at: under, into: "cues", name: "cue" }).then((at) => setPending(at), fail);
  // a new step is chosen once the outline with it is there
  const [pending, setPending] = useState("");
  useEffect(() => {
    const made = pending && cues.find((c) => c.node.at === pending);
    if (!made) return;
    setPending("");
    onChoose(nameOf(made));
  }, [pending, cues]);  // eslint-disable-line react-hooks/exhaustive-deps

  if (!cue)
    return <EmptyState title={t("This script has no steps yet")} action={readonly ? undefined : { icon: Glyph.Add, label: t("New step"), onClick: () => addCue("") }} />;
  const at = cue.node.at!, title = nameOf(cue);
  const has = (part: string) => lines.some((l) => l.name === part);
  const addTo = (part: "conditions" | "actions") => setAdding({
    title: part === "conditions" ? t("Add a condition to %1", title) : t("Add an action to %1", title), op: { kind: "insert", at, into: part }, names: [...names(at), part],
  });
  return (
    <div className="script-split">
      <div className="script-side">
        <div className="nav-search script-search">
          <SearchField value={query} onChange={setQuery} placeholder={cues.length > 1 ? t("Search %1 steps", cues.length) : t("Search")} list={tree} />
          {!readonly && <button type="button" className="nav-mine" title={t("New step")} aria-label={t("New step")} data-new-step onClick={() => addCue("")}><span className="ui-glyph">{glyph(Glyph.Add)}</span></button>}
        </div>
        <Tree className="script-tree" treeRef={tree} roots={roots} expanded={expanded} label={t("Steps of the script")} selected={at} onSelect={(id) => {
          const c = cues.find((x) => x.node.at === id);
          if (c) onChoose(nameOf(c));
        }} onToggle={(id, open) => {
          const next = new Set(closed);
          if (open) next.delete(id);
          else next.add(id);
          setClosed(next);
        }} />
      </div>
      <div className="script-lines">
        <div className="script-cue-head">
          {own && !readonly && cue.node.attributes?.some((a) => a.name === "name")
            ? <TextField className="script-cue-name" value={title} ariaLabel={t("Name of the step")} onCommit={(name) => {
              if (!/^[A-Z][A-Za-z0-9_]*$/.test(name)) {
                fail(new Error(t("A step's name begins with a capital letter and holds letters, digits and _ only.")));
                return false;
              }
              void onOp({ kind: "rename", at, name }).then(() => onChoose(name), fail);
            }} />
            : <h2>{title}</h2>}
          <span className="script-cue-actions">
            <Button variant={settings ? "default" : "quiet"} icon={Glyph.Options} aria-expanded={settings} data-cue-settings onClick={() => setSettings(!settings)}>{t("Settings")}</Button>
            {!readonly && (
              <>
                <Button variant="quiet" icon={Glyph.Add} data-step-below onClick={() => addCue(at)}>{t("Step below")}</Button>
                <IconButton icon={Glyph.Up} label={t("Move up")} onClick={() => void onOp({ kind: "move", at, by: -1 }).catch(fail)} />
                <IconButton icon={Glyph.ChevronDown} label={t("Move down")} onClick={() => void onOp({ kind: "move", at, by: 1 }).catch(fail)} />
                <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={() => void onOp({ kind: "duplicate", at }).then(setPending, fail)} />
                <IconButton icon={Glyph.Delete} label={t("Remove")} data-remove-step onClick={() => void onOp({ kind: "remove", at }).catch(fail)} />
              </>
            )}
          </span>
        </div>
        {settings && (
          <div className="script-line-form script-cue-settings">
            {!cueHelp ? <Skeleton /> : <AttributeForm help={cueHelp} script={script} readonly={readonly} hide={["name"]} values={Object.fromEntries((cue.node.attributes ?? []).map((a) => [a.name, a.value]))}
              pieces={Object.fromEntries((cue.node.attributes ?? []).map((a) => [a.name, a.pieces]))} onChange={(name, value) => void onOp({ kind: "set", at, values: { [name]: value } }).catch(fail)} />}
          </div>
        )}
        <div ref={box} className="script-line-list" data-lines>
          {!has("conditions") && cue.node.name === "cue" && !attributeOf(cue.node, "ref") && <p className="form-note">{t("Starts right away: nothing has to happen first.")}</p>}
          <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
            {virtual.getVirtualItems().map((v) => {
              const node = lines[v.index];
              return (
                <div key={v.key} data-index={v.index} ref={virtual.measureElement} className="script-line-box" style={{ transform: `translateY(${v.start}px)` }}>
                  <Line node={node} level={Math.max(0, node.depth - cue.node.depth - 1)} open={node.at !== undefined && node.at === line} names={() => names(node.at!)} script={script} readonly={readonly}
                    onToggle={() => onChoose(title, node.at === line ? "" : node.at)} run={quiet} onAdd={setAdding} />
                </div>
              );
            })}
          </div>
          {!readonly && (
            <div className="script-add-bar">
              <Button icon={Glyph.Add} data-add-condition onClick={() => addTo("conditions")}>{t("Condition")}</Button>
              <Button icon={Glyph.Add} data-add-action onClick={() => addTo("actions")}>{t("Action")}</Button>
            </div>
          )}
        </div>
      </div>
      {adding && <AddDialog title={adding.title} names={adding.names} script={script} onClose={() => setAdding(null)} onAdd={async (name, values) => {
        await run({ ...adding.op, name, values });
      }} />}
    </div>
  );
}
