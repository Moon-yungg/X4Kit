// Scripts as the host describes them (core/include/x4/script.h, host/scripts.cpp): the list, one script's text with the
// names and problems in it, its elements, and what the game's schema offers at a place
import { useEffect, useRef, useState } from "react";
import { request } from "../bridge";
import { characterDoc, discard, draftOf, entityDoc, forgetSaved, justSaved, scriptDoc, setField } from "../entities/drafts";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { reading } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { elementWords } from "./words";

export interface ScriptSummary {
  id: string;  // the script's path
  name: string;
  nameKey?: boolean;  // the host's name is a catalog key (translated on arrival)
  file: string;
  group: string;  // catalog key, or an extension's name (groupName)
  groupName?: boolean;
  source?: string;
  missions?: string[];
  ai?: boolean;  // an AI script: how ships and people carry out orders
  mission?: boolean;
  modified?: boolean;
  own?: boolean;
}
export interface Problem {
  line: number;
  column: number;
  length: number;
  element: string;
  message: string;  // catalog key for `args`
  args: string[];
  known: boolean;  // the saved script has it, too
  warning?: boolean;  // the game allows it, but it upsets saved games
}
export interface Thing {
  kind: string;  // an entity kind, "text", "script", "cue", "character"; empty: no page
  id: string;
  name: string;
}
export type Mark = [line: number, column: number, length: number, key: string, cue: string];
export interface Analysis {
  readable: boolean;
  problems: Problem[];
  marks: Mark[];
  things: Record<string, Thing>;
}
export type Piece = string | { text: string; kind: string; id: string };
export interface ScriptNode {
  depth: number;
  line: number;
  at?: string;  // element numbers from the root; none: a comment
  name?: string;
  label?: string;  // catalog key
  text?: string;
  comment?: string;
  attributes?: { name: string; value: string; pieces?: Piece[] }[];
  words?: (string | { key: string })[];
}
export interface ElementHelp {
  name: string;
  help: string;
  attributes: { name: string; type: string; help?: string; required?: boolean; expression?: boolean; several?: boolean; choices?: { value: string; help: string }[] }[];
  children: { name: string; help: string; label: string }[];
}
export interface ScriptOp {
  kind: "set" | "insert" | "remove" | "move" | "duplicate" | "rename";
  at: string;
  into?: "conditions" | "actions" | "cues" | "interrupts" | "params";
  index?: number;
  name?: string;
  values?: Record<string, string | null>;
  by?: number;
}
export interface Use {
  script: ScriptSummary;
  cues: [string, number][];
  keys: string[];
  count: number;
}

export const problemText = (p: Problem) => (p.element ? p.element + ": " : "") + t(p.message, ...(p.args.length ? p.args : [""]));
// a script of one's own is called as its file, whose name keeps no capitals ("mein_test"); the one the menu editor writes
// (core/src/ui_menu.cpp) is not the user's to edit
const kMade = "Made by X4Kit";
const named = (s: ScriptSummary): ScriptSummary => (s.nameKey ? { ...s, name: t(s.name) }
  : s.own && /(^|\/)md\/x4kit_menus\.xml$/.test(s.id) ? { ...s, name: t("Your own menus"), group: kMade }
  : s.own && !s.mission ? { ...s, name: s.name.replace(/(^|\s)\p{Ll}/gu, (c) => c.toUpperCase()) } : s);

// the list's order: one's own, then other mods by name, then the game's by topic
export const topics = ["Your own scripts", "", "Mission offers", "Stories", "Wars and subscriptions", "Game starts", "Tutorials", "Timelines and scenarios", "Ventures",
  "People and conversations", "Factions, economy and space", "Building blocks of the scripts", "Other", "AI scripts: how ships and people act"];
export const kAiTopic = topics[topics.length - 1];
export const topicRank = (s: ScriptSummary) => (s.groupName ? 1 : s.group === kMade ? 0.5 : Math.max(0, topics.indexOf(s.group)));

let list: { generation: number; promise: Promise<ScriptSummary[]>; rows?: ScriptSummary[] } | null = null;
export function listScripts(generation: number): Promise<ScriptSummary[]> {
  if (list?.generation === generation) return list.promise;
  const entry = { generation, promise: request<ScriptSummary[]>("script.list", { lang: gameLanguage() }).then((rows) => rows.map(named)), rows: list?.rows } as NonNullable<typeof list>;
  entry.promise.then((rows) => (entry.rows = rows), () => list === entry && (list = null));
  list = entry;
  return entry.promise;
}
export function useScripts(): { rows: ScriptSummary[] | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ rows: ScriptSummary[] | null; error: string }>({ rows: list?.rows ?? null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    listScripts(generation).then((rows) => live && setState({ rows, error: "" }), (e: Error) => live && setState({ rows: null, error: e.message }));
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return state;
}

export interface Script {
  summary: ScriptSummary;
  text: string;
  version: string;
}
// the draft of a script is its whole text under one name, with the version it was made from
export const kSource = "source";
export function useScript(id: string) {
  const generation = useGeneration();
  const [state, setState] = useState<{ script: Script | null; error: string; missing: boolean }>({ script: null, error: "", missing: false });
  const last = useRef("");
  useEffect(() => {
    let live = true;
    reading(scriptDoc(id), request<Script | null>("script.get", { id, lang: gameLanguage() })).then(
      (script) => {
        if (!live) return;
        const doc = scriptDoc(id), edited = draftOf(doc).changes[kSource];
        // typed on while the game was read again after our own save: that text was made from what was saved
        if (script && edited && justSaved(doc) && edited.was === last.current) {
          discard(doc);
          setField(doc, kSource, { text: edited.text, was: script.version }, { text: script.text });
        }
        last.current = script?.version ?? "";
        forgetSaved(doc);
        setState({ script: script && { ...script, summary: named(script.summary) }, error: "", missing: !script });
      },
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [id, generation]);
  return state;
}

// The host's answer about a text, asked for once the typing pauses; the last one stays until the next is there
export function useAnswer<T>(method: string, id: string, text: string | null, wait: number): { data: T | null; error: string; of: string | null } {
  const generation = useGeneration();
  const [state, setState] = useState<{ data: T | null; error: string; of: string | null }>({ data: null, error: "", of: null });
  const first = useRef(true);
  useEffect(() => {
    if (text === null) return;
    let live = true;
    const timer = setTimeout(() => {
      request<T>(method, { id, text, lang: gameLanguage() }).then(
        (data) => live && setState({ data, error: "", of: text }),
        (e: Error) => live && setState((s) => ({ ...s, error: e.message, of: text })),
      );
    }, first.current ? 0 : wait);
    first.current = false;
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [method, id, text, wait, generation]);
  return state;
}

// what the schema has at a place. Steps in steps offer what a step offers: their path is that of the innermost one
const described = new Map<string, Promise<ElementHelp | null>>();
export function schemaPath(names: string[]): string[] {
  if (names[0] === "aiscript") return names;  // (its <library> is no step)
  const cue = Math.max(names.lastIndexOf("cue"), names.lastIndexOf("library"));
  return cue < 0 ? names : ["mdscript", "cues", ...names.slice(cue)];
}
export function describe(names: string[]): Promise<ElementHelp | null> {
  const path = schemaPath(names), key = path.join("/");
  let answer = described.get(key);
  if (!answer) {
    described.set(key, (answer = request<ElementHelp | null>("script.describe", { path, ai: path[0] === "aiscript" })));
    answer.catch(() => described.delete(key));
  }
  return answer;
}
export function useDescribed(names: string[] | null): ElementHelp | null {
  const key = names?.join("/") ?? "";
  const [state, setState] = useState<{ key: string; help: ElementHelp | null }>({ key: "", help: null });
  useEffect(() => {
    if (!key) return;
    let live = true;
    describe(key.split("/")).then((help) => live && setState({ key, help }), () => {});
    return () => {
      live = false;
    };
  }, [key]);
  return state.key === key ? state.help : null;
}
const counts: Record<string, Promise<Record<string, number>>> = {};
// how often the game's scripts use each element: what is common stands first
export const elementCounts = (names: string[]): Promise<Record<string, number>> => {
  const ai = names[0] === "aiscript";
  return (counts[String(ai)] ??= request<Record<string, number>>("script.counts", { ai }).catch(() => {
    delete counts[String(ai)];
    return {} as Record<string, number>;
  }));
};

export const elementName = (n: { name?: string; label?: string }) => {
  const label = n.label || elementWords.get(n.name ?? "");
  return label ? t(label) : (n.name ?? "").replace(/_/g, " ");
};

// --- places and links

// where a script page is to go once it is open: a step by its name, or the first place that names a thing
export interface Place {
  cue?: string;
  keys?: string[];
}
const places = new Map<string, Place>();
const waiting = new Set<() => void>();
export function showInScript(id: string, place: Place) {
  places.set(id, place);
  openDocument(scriptDoc(id));
  waiting.forEach((w) => w());
}
export function takePlace(id: string): Place | undefined {
  const place = places.get(id);
  places.delete(id);
  return place;
}
export const onPlace = (listener: () => void) => {
  waiting.add(listener);
  return () => void waiting.delete(listener);
};

let asked = "";
const askers = new Set<() => void>();
// the page of the game's texts, or of the mod's own, at a text
export function openText(key: string, own: boolean) {
  asked = key;
  openDocument(own ? "scripttexts" : "texts");
  askers.forEach((a) => a());
}
export function useAskedText(take: (key: string) => void) {
  const latest = useRef(take);
  latest.current = take;
  useEffect(() => {
    const look = () => {
      if (asked) latest.current(asked);
      asked = "";
    };
    look();
    askers.add(look);
    return () => void askers.delete(look);
  }, []);
}
// (the texts X4Kit writes for a mod stand on pages from here on; core/src/project_text.cpp)
const ownText = (key: string) => Number(/\d+/.exec(key)?.[0] ?? 0) >= 900000;

// `script`: the script the thing stands in, for its own steps
export function openThing(thing: { kind: string; id: string }, script: string) {
  if (thing.kind === "text") openText(thing.id, ownText(thing.id));
  else if (thing.kind === "cue") showInScript(script, { cue: thing.id });
  else if (thing.kind === "script") {
    const [id, cue] = thing.id.split(":");
    showInScript(id, cue ? { cue } : {});
  } else if (thing.kind === "character") openDocument(characterDoc(thing.id));
  else if (thing.kind) openDocument(entityDoc(thing.kind, thing.id));
}

// --- the structured view (pure, tested)

export interface CueRow {
  node: ScriptNode;
  level: number;  // depth among the steps
  parent: string;  // `at` of the step around it, "" at the top
  first: number;  // its own elements: nodes[first, last), steps below it left out by `linesOf`
  last: number;
}
export const isAi = (nodes: ScriptNode[]) => nodes.find((n) => n.at === "")?.name === "aiscript";
// An AI script has no steps but sections: the script itself, its order, each of its reactions, what it does while it runs ...
function sectionsOf(nodes: ScriptNode[]): CueRow[] {
  const out: CueRow[] = [];
  const end = (i: number) => {
    let last = i + 1;
    while (last < nodes.length && nodes[last].depth > nodes[i].depth) last++;
    return last;
  };
  let group = "", library = -1;
  nodes.forEach((node, i) => {
    if (node.at === undefined) return;
    if (node.depth === 1) group = node.name === "interrupts" ? node.at : "";
    if (node.depth <= 2) library = node.depth === 2 && group && node.name === "library" ? i : -1;
    const top = node.depth === 0 || (node.depth === 1 && !/^(documentation|signature)$/.test(node.name!));
    const inner = (node.depth === 2 && group && node.name === "handler") || (node.depth === 3 && library >= 0);
    if (top || inner) out.push({ node, level: inner ? 1 : 0, parent: inner ? group : "", first: i + 1, last: end(i) });
  });
  return out;
}
// the section a place lies in
export function sectionAt(nodes: ScriptNode[], at: string): string {
  let found = "";
  for (const s of sectionsOf(nodes)) if (at === s.node.at || at.startsWith(s.node.at + "/")) found = s.node.at!;
  return found;
}
export function cuesOf(nodes: ScriptNode[]): CueRow[] {
  if (isAi(nodes)) return sectionsOf(nodes);
  const out: CueRow[] = [];
  const open: CueRow[] = [];
  nodes.forEach((node, i) => {
    while (open.length && node.depth <= open[open.length - 1].node.depth) open.pop()!.last = i;
    if (node.name !== "cue" && node.name !== "library") return;
    const row = { node, level: open.length, parent: open[open.length - 1]?.node.at ?? "", first: i + 1, last: nodes.length };
    out.push(row);
    open.push(row);
  });
  return out;
}
// a step's own lines: without its steps below, and without the comments that stand among those
export function linesOf(nodes: ScriptNode[], cue: CueRow): ScriptNode[] {
  const out: ScriptNode[] = [];
  if (cue.node.name === "aiscript" || (cue.node.name === "interrupts" && cue.node.depth === 1)) return out;  // (its parts are sections of their own)
  let skip = Infinity;
  for (let i = cue.first; i < cue.last; i++) {
    const n = nodes[i];
    if (n.depth <= skip) skip = Infinity;
    if (skip !== Infinity) continue;
    if (n.name === "cues") skip = n.depth;
    else out.push(n);
  }
  return out;
}
// the element names from the root to a place
export function namesTo(byPlace: Map<string, ScriptNode>, at: string): string[] {
  const names = [byPlace.get("")?.name ?? "mdscript"];
  const parts = at ? at.split("/") : [];
  for (let i = 1; i <= parts.length; i++) names.push(byPlace.get(parts.slice(0, i).join("/"))?.name ?? "");
  return names;
}
export const attributeOf = (n: ScriptNode, name: string) => n.attributes?.find((a) => a.name === name)?.value ?? "";

// how a thing chosen in a list is written in a script
export function literalOf(kind: string, id: string, macro?: string): string {
  if (kind === "text") return id;
  if (kind === "faction" || kind === "race") return `${kind}.${id}`;
  if (kind === "sector" || kind === "cluster") return "macro." + id.toLowerCase();
  if (["job", "gamestart", "stationplan", "startstation", "music", "loadout", "droplist"].includes(kind)) return `'${id}'`;
  // a ship or module by its macro: that is what the game's scripts create; other wares by their id
  return macro && (kind === "ship" || kind === "module") ? "macro." + macro.toLowerCase() : "ware." + id;
}

// where in a text the cursor stands, for the suggestions: the open elements around it, and in a tag what is being typed
export interface CursorPlace {
  names: string[];
  tag?: string;  // inside <tag ...
  attribute?: string;  // inside its value
  used: string[];  // attributes it has already
  start: boolean;  // right behind '<' or in the element's name
}
export function placeAt(before: string): CursorPlace | null {
  const names: string[] = [];
  const tags = /<!--[\s\S]*?(?:-->|$)|<\?[\s\S]*?(?:\?>|$)|<(\/?)([\w:.-]*)((?:[^<>"']|"[^"<]*"|'[^'<]*')*)(>?)/g;
  for (let m = tags.exec(before); m; m = tags.exec(before)) {
    if (m[2] === undefined) {
      if (tags.lastIndex >= before.length && !/(-->|\?>)$/.test(m[0])) return null;  // in a comment
      continue;
    }
    if (m[4]) {
      if (m[1]) names.pop();
      else if (!m[3].endsWith("/")) names.push(m[2]);
      continue;
    }
    const rest = before.slice(m.index + 1 + m[1].length + m[2].length);
    if (/[<>]/.test(rest)) continue;  // broken there, and the cursor is elsewhere
    if (m[1]) return null;
    const used = [...rest.matchAll(/([\w:.-]+)\s*=/g)].map((a) => a[1]);
    if (!rest) return { names, tag: m[2], used, start: true };
    const value = /([\w:.-]+)\s*=\s*(?:"[^"]*|'[^']*)$/.exec(rest);
    // (an odd number of quotes: inside one)
    const inside = value && (rest.match(/"/g)?.length ?? 0) % 2 === 1;
    return { names, tag: m[2], attribute: inside ? value[1] : undefined, used, start: false };
  }
  return { names, used: [], start: false };
}

// "object" of an event is needed unless "group" is given: the schema says so in its words only, and would let an event
// about nothing pass, which never happens
export const neededUnless = (help: string | undefined) => /(?:required if (\w+) attribute|must be present if (\w+)) not supplied/i.exec(help ?? "")?.slice(1).find(Boolean) ?? "";
export function lacking(help: ElementHelp, values: Record<string, string>): string | null {
  const missing = help.attributes.find((a) => !values[a.name] && (a.required || (neededUnless(a.help) && !values[neededUnless(a.help)])));
  return missing ? t("lacks the attribute \"%1\"", missing.name) : null;
}
