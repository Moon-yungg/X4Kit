// A script as its steps: on the left every step (cue) in its place, on the right what sets the chosen one going and what
// it does, each line with a small form. An AI script shows its sections there: the order, reactions, what it does. Every change goes through the host, which refuses what the game's schema does.
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { Button, cx, EmptyState, IconButton, SearchField, Skeleton, TextField, Tree, type TreeNode } from "../ui";
import { AddDialog } from "./AddElement";
import { AttributeForm, Pieces } from "./Attributes";
import { attributeWords } from "./words";
import { attributeOf, cuesOf, elementName, isAi, linesOf, namesTo, useDescribed, type CueRow, type ScriptNode, type ScriptOp } from "./model";
import { folded } from "../folded";

const canHold = (n: ScriptNode) => /^(do_(if|elseif|else|all|any|while|for_each)|check_any|check_all|conditions|actions|params|run_actions|include_actions|signal_cue|signal_cue_instantly|run_script|run_interrupt_script|run_order_script|create_order|param|requires|wait|move_\w+)$/.test(n.name ?? "");

interface Adding {
  title: string;
  op: Omit<ScriptOp, "name" | "values">;
  names: string[];
  only?: (name: string) => boolean;
  fixed?: string;
}

// what each section of an AI script is for
const L = (text: string) => text;  // marks a text for the catalogs (i18n.test.ts)
const purpose: Record<string, string> = {
  aiscript: L("X4Kit raises the version by itself when you add an action that takes time: saved games need that."),
  order: L("What the player sees of the order, and what it asks for."),
  params: L("What the script is given by whoever runs it."),
  interrupts: L("What the script reacts to while it runs."),
  handler: L("When this happens while the script runs, it does the actions below."),
  init: L("Done at once when the script starts, before anything else."),
  patch: L("Done once for ships that carry out an older version of the script in a saved game."),
  actions: L("What is done while the script runs, one thing after the other."),
  attention: L("What is done while the script runs, one thing after the other."),
  on_abort: L("Done when the script ends before it is through."),
};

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
  const ai = useMemo(() => isAi(nodes), [nodes]);
  // what a step is found by again: its name; a section of an AI script by its place ("." the script itself)
  const nameOf = (c: CueRow) => ai ? c.node.at || "." : attributeOf(c.node, "name") || attributeOf(c.node, "ref") || c.node.at!;
  const cue = cues.find((c) => nameOf(c) === chosen) ?? cues[0];
  const lines = useMemo(() => (cue ? linesOf(nodes, cue) : []), [nodes, cue]);
  const names = (at: string) => namesTo(byPlace, at);
  const eventOf = (c: CueRow) => nodes.slice(c.first, Math.min(c.last, c.first + 12)).find((n) => n.name?.startsWith("event_") && n.depth > c.node.depth && n.depth <= c.node.depth + 3);
  const titleOf = (c: CueRow) => {
    if (!ai) return nameOf(c);
    if (c.node.name === "aiscript") return t("The script");
    if (c.level) return attributeOf(c.node, "ref") || attributeOf(c.node, "name") || elementName(eventOf(c) ?? c.node);
    return elementName(c.node);
  };
  const hintOf = (c: CueRow) => {
    const trigger = eventOf(c), { name } = c.node;
    if (!ai) return name === "library" ? t("Building block") : trigger && elementName(trigger);
    if (c.level) return attributeOf(c.node, "ref") ? t("Shared reaction") : attributeOf(c.node, "name") ? t("Others use it too") : undefined;
    return attributeOf(c.node, "min").replace(/^unknown$/, "") || attributeOf(c.node, "sinceversion") || (name === "aiscript" && attributeOf(c.node, "version")) || undefined;
  };

  const roots = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const made = new Map<string, TreeNode>();
    const top: TreeNode[] = [];
    for (const c of cues) {
      // beside its name what sets it going
      const label = titleOf(c), hint = hintOf(c);
      const node: TreeNode = { id: c.node.at || ".", label, hint: hint || undefined };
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
  }, [cues, nodes, query]);  // eslint-disable-line react-hooks/exhaustive-deps
  const expanded = useMemo(() => new Set(cues.map((c) => c.node.at || ".").filter((at) => !closed.has(at))), [cues, closed]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => 30, overscan: 12, getItemKey: (i) => lines[i].at ?? `c${lines[i].line}` });
  const target = lines.findIndex((l) => l.at === line);
  useEffect(() => {
    if (target >= 0) virtual.scrollToIndex(target, { align: "auto" });
  }, [target, cue?.node.at]);  // eslint-disable-line react-hooks/exhaustive-deps
  // (a section without lines is its settings)
  const shown = settings || (ai && !lines.length);
  const cueHelp = useDescribed(cue && shown ? names(cue.node.at!) : null);

  const run = (op: ScriptOp) => onOp(op).then((at) => {
    // (after a removal the place is what held it)
    if (op.kind !== "remove" && op.at !== cue?.node.at) onChoose(cue ? nameOf(cue) : "", at);
    return at;
  });
  const quiet = (op: ScriptOp) => void run(op).catch(fail);
  const newReaction = (shared: boolean) => setAdding(shared
    ? { title: t("Add a shared reaction"), op: { kind: "insert", at: "", into: "interrupts" }, names: ["aiscript", "interrupts"], fixed: "handler" }
    : { title: t("What should the script react to?"), op: { kind: "insert", at: "", into: "interrupts" }, names: ["aiscript", "interrupts", "handler", "conditions"], only: (name) => name.startsWith("event_") });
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
  const at = cue.node.at!, title = titleOf(cue), key = nameOf(cue), kind = cue.node.name!, ref = ai && cue.node.attributes?.find((a) => a.name === "ref");
  const has = (part: string) => lines.some((l) => l.name === part);
  const addTo = (part: "conditions" | "actions") => setAdding({
    title: part === "conditions" ? t("Add a condition to %1", title) : t("Add an action to %1", title), op: { kind: "insert", at, into: part }, names: [...names(at), part],
  });
  const addHere = (what: "condition" | "action") => setAdding({ title: what === "condition" ? t("Add a condition to %1", title) : t("Add an action to %1", title), op: { kind: "insert", at }, names: names(at) });
  return (
    <div className="script-split">
      <div className="script-side">
        <div className="nav-search script-search">
          <SearchField value={query} onChange={setQuery} placeholder={!ai && cues.length > 1 ? t("Search %1 steps", cues.length) : t("Search")} list={tree} />
          {!readonly && <button type="button" className="nav-mine" title={ai ? t("New reaction") : t("New step")} aria-label={ai ? t("New reaction") : t("New step")} data-new-step onClick={() => (ai ? newReaction(false) : addCue(""))}><span className="ui-glyph">{glyph(Glyph.Add)}</span></button>}
        </div>
        <Tree className="script-tree" treeRef={tree} roots={roots} expanded={expanded} label={ai ? t("Parts of the script") : t("Steps of the script")} selected={at || "."} onSelect={(id) => {
          const c = cues.find((x) => (x.node.at || ".") === id);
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
          {!ai && own && !readonly && cue.node.attributes?.some((a) => a.name === "name")
            ? <TextField className="script-cue-name" value={title} ariaLabel={t("Name of the step")} onCommit={(name) => {
              if (!/^[A-Z][A-Za-z0-9_]*$/.test(name)) {
                fail(new Error(t("A step's name begins with a capital letter and holds letters, digits and _ only.")));
                return false;
              }
              void onOp({ kind: "rename", at, name }).then(() => onChoose(name), fail);
            }} />
            : <h2>{title}</h2>}
          <span className="script-cue-actions">
            {!(ai && !lines.length) && <Button variant={settings ? "default" : "quiet"} icon={Glyph.Options} aria-expanded={settings} data-cue-settings onClick={() => setSettings(!settings)}>{t("Settings")}</Button>}
            {!readonly && ai && (kind === "handler" || kind === "patch") && <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={() => void onOp({ kind: "duplicate", at }).then(setPending, fail)} />}
            {!readonly && ai && at && <IconButton icon={Glyph.Delete} label={t("Remove")} data-remove-step onClick={() => void onOp({ kind: "remove", at }).then(() => onChoose(cue.parent || "."), fail)} />}
            {!readonly && !ai && (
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
        {ai && purpose[kind] && !ref && <p className="form-note script-purpose">{t(purpose[kind])}</p>}
        {ref && <p className="form-note script-purpose">{t("A shared reaction, one for many scripts:")} <Pieces pieces={ref.pieces ?? [ref.value]} script={script} /></p>}
        {shown && (
          <div className="script-line-form script-cue-settings">
            {!cueHelp ? <Skeleton /> : <AttributeForm help={cueHelp} script={script} readonly={readonly} hide={ai && kind !== "aiscript" && !cue.level ? [] : ["name"]} values={Object.fromEntries((cue.node.attributes ?? []).map((a) => [a.name, a.value]))}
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
                    onToggle={() => onChoose(key, node.at === line ? "" : node.at)} run={quiet} onAdd={setAdding} />
                </div>
              );
            })}
          </div>
          {!readonly && ai && (
            <div className="script-add-bar">
              {(kind === "aiscript" || kind === "interrupts") && <Button icon={Glyph.Add} data-add-reaction onClick={() => newReaction(false)}>{t("Reaction")}</Button>}
              {(kind === "aiscript" || kind === "interrupts") && <Button icon={Glyph.Add} data-add-shared onClick={() => newReaction(true)}>{t("Shared reaction")}</Button>}
              {(kind === "order" || kind === "params") && <Button icon={Glyph.Add} data-add-param onClick={() => setAdding({
                title: t("Add a parameter"), op: kind === "order" ? { kind: "insert", at, into: "params" } : { kind: "insert", at }, names: kind === "order" ? [...names(at), "params"] : names(at), fixed: "param",
              })}>{t("Parameter")}</Button>}
              {(kind === "aiscript" || kind === "order") && <Button icon={Glyph.Add} data-add-part onClick={() => setAdding({ title: t("Add a part"), op: { kind: "insert", at }, names: names(at) })}>{t("Part")}</Button>}
              {(kind === "handler" ? !ref : kind === "conditions") && <Button icon={Glyph.Add} data-add-condition onClick={() => (kind === "handler" ? addTo("conditions") : addHere("condition"))}>{t("Condition")}</Button>}
              {(kind === "handler" ? !ref : kind === "attention") && <Button icon={Glyph.Add} data-add-action onClick={() => addTo("actions")}>{t("Action")}</Button>}
              {/^(init|patch|actions|on_abort)$/.test(kind) && <Button icon={Glyph.Add} data-add-action onClick={() => addHere("action")}>{t("Action")}</Button>}
            </div>
          )}
          {!readonly && !ai && (
            <div className="script-add-bar">
              <Button icon={Glyph.Add} data-add-condition onClick={() => addTo("conditions")}>{t("Condition")}</Button>
              <Button icon={Glyph.Add} data-add-action onClick={() => addTo("actions")}>{t("Action")}</Button>
            </div>
          )}
        </div>
      </div>
      {adding && <AddDialog title={adding.title} names={adding.names} only={adding.only} fixed={adding.fixed} script={script} onClose={() => setAdding(null)} onAdd={async (name, values) => {
        const made = await run({ ...adding.op, name, values });
        if (ai && adding.op.at === "") onChoose(made || ".");
      }} />}
    </div>
  );
}
