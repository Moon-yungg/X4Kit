// Missions as the host describes them (core/include/x4/mission.h, host/missions.cpp): the list of scripts, one
// script's texts and course, and which edits of a text belong together
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { forgetSaved, missionDoc } from "../entities/drafts";
import type { Value } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { reading } from "../shell/reload";
import { Glyph } from "../icons";
import { folded } from "../folded";

export interface MissionSummary {
  id: string;  // the script's path
  name: string;
  nameKey?: boolean;  // the host's name is a catalog key (translated on arrival)
  script: string;
  group: string;  // catalog key
  missions: string[];
  source?: string;
  modified?: boolean;
  own?: boolean;
}
export type MissionValueType = "text" | "gametext" | "string" | "number" | "integer" | "bool" | "choice" | "ref" | "expression";
export interface MissionValue {
  key: string;
  label: string;  // catalog key or a name from the script
  type: MissionValueType;
  text: string;
  display?: string;
  unit?: string;
  via?: string;  // set in another step
  ref?: string;  // the entity kind of a "ref"
  standing?: boolean;  // a relation, shown in points
  percent?: boolean;  // 1 in the script is 100 %
  bar?: boolean;  // a slider beside it
  spoken?: boolean;  // a voice recording says it
  min?: number;
  max?: number;
  game?: { text: string; display?: string };
}
export type Word = string | { key: string };  // printed as it is, or translated
export interface MissionCondition {
  kind: "event" | "check" | "any" | "all";
  depth: number;
  words: Word[];
  values: MissionValue[];
}
export interface MissionStep {
  kind: string;
  label: string;  // catalog key
  caption?: string;
  condition?: string;  // as the script writes it; "else": the case the conditions before leave
  words?: Word[];  // the condition in words
  technical?: boolean;
  values: MissionValue[];
  place?: string;  // the element, for the operations in `can`
  can?: Ability[];
}
export type Ability = "remove" | "duplicate" | "up" | "down" | "after" | "insert";
export interface MissionCue {
  name: string;
  title: string;
  note?: string;
  calls?: string;
  depth: number;
  library?: boolean;
  technical?: boolean;
  frame?: string;  // catalog key: a part of the frame of a mission made here
  step?: string;  // a step of a mission made here: its building block
  can?: Ability[];
  triggers: { label: string; detail: string }[];
  conditions: MissionCondition[];
  steps: MissionStep[];
}
export interface Mission {
  summary: MissionSummary;
  variants: { name: string; values: MissionValue[] }[];
  cues: MissionCue[];
}

export const sentence = (words: Word[]) =>
  // (the core marks a name with the German pair, whichever language reads it)
  words.map((w) => (typeof w === "string" ? w.replace(/\u201E([^\u201C]*)\u201C/g, (_, name: string) => t("\u201C%1\u201D", name)) : t(w.key))).join(" ").replace(/\( /g, "(").replace(/ \)/g, ")").replace(/ :/g, ":");
const named = (s: MissionSummary): MissionSummary => (s.nameKey ? { ...s, name: t(s.name) } : s);

// the list's order: what a player meets first
export const groupOrder = ["Your own missions", "Mission offers", "Stories", "Wars and subscriptions", "Game starts", "Tutorials", "Timelines and scenarios", "Ventures", "From mods", "Other"];

const stepGlyphs: Record<string, number> = {
  offer: Glyph.Quest, "offer-update": Glyph.Quest, mission: Glyph.Play, "mission-update": Glyph.Edit, objective: Glyph.Target,
  briefing: Glyph.List, reward: Glyph.Money, money: Glyph.Money, relation: Glyph.Handshake, end: Glyph.Flag, wait: Glyph.Timer,
  message: Glyph.Letter, choice: Glyph.People, speech: Glyph.Chat, create: Glyph.Ship, amount: Glyph.Array, chance: Glyph.Sparkle,
  task: Glyph.Tasks, if: Glyph.Filter, find: Glyph.Search,
  order: Glyph.Location, value: Glyph.Options, settings: Glyph.Settings, call: Glyph.ArrowNext, check: Glyph.Refresh, text: Glyph.Notes,
};
const blockGlyphs: Record<string, number> = {
  wait: Glyph.Timer, pause: Glyph.Timer, notify: Glyph.Letter, hint: Glyph.Info, logbook: Glyph.Notes, objective: Glyph.Target, money: Glyph.Money,
  item: Glyph.Boxes, relation: Glyph.Handshake, ships: Glyph.Ship, visit: Glyph.Location, station: Glyph.Factory, deliver: Glyph.Boxes,
  destroy: Glyph.Target, escort: Glyph.Ship, talk: Glyph.Chat,
};
export const blockGlyph = (id: string) => blockGlyphs[id] ?? Glyph.Options;
export const stepGlyph = (kind: string) => stepGlyphs[kind] ?? Glyph.Options;

let list: { generation: number; promise: Promise<MissionSummary[]>; rows?: MissionSummary[] } | null = null;
export function listMissions(generation: number): Promise<MissionSummary[]> {
  if (list?.generation === generation) return list.promise;
  const entry = { generation, promise: request<MissionSummary[]>("mission.list", { lang: gameLanguage() }).then((rows) => rows.map(named)), rows: list?.rows } as NonNullable<typeof list>;
  entry.promise.then((rows) => (entry.rows = rows), () => list === entry && (list = null));
  list = entry;
  return entry.promise;
}
export function useMissions(): { rows: MissionSummary[] | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ rows: MissionSummary[] | null; error: string }>({ rows: list?.rows ?? null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    listMissions(generation).then((rows) => live && setState({ rows, error: "" }), (e: Error) => live && setState({ rows: null, error: e.message }));
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return state;
}

// Changes of a script's steps stand in the draft as one value: a list of operations as text. The values changed before
// an operation go into the list, too, for their places count in the script as it was then.
export const kOps = "~ops";
export const kRewards = "md/lib_reward_balancing.xml";  // the page of what missions pay
export interface MissionOp {
  kind: "values" | "insert" | "remove" | "duplicate" | "move";
  at?: string;
  block?: string;
  values?: Record<string, string>;
  by?: number;
  changes?: Record<string, { text: string; was?: string }>;
}
export function withOperation(changes: Record<string, Value>, op: MissionOp): Record<string, Value> {
  const { [kOps]: before, ...values } = changes;
  const ops: MissionOp[] = before ? (JSON.parse(before.text) as MissionOp[]) : [];
  if (Object.keys(values).length)
    ops.push({ kind: "values", changes: Object.fromEntries(Object.entries(values).map(([k, v]) => [k, { text: v.text, ...(v.was === undefined ? {} : { was: v.was }) }])) });
  return { [kOps]: { text: JSON.stringify([...ops, op]) } };
}

// `ops`: operations not saved yet; the outline is the script's as they leave it
export function useMission(id: string, ops: string) {
  const generation = useGeneration();
  const [state, setState] = useState<{ mission: Mission | null; error: string; missing: boolean }>({ mission: null, error: "", missing: false });
  useEffect(() => {
    let live = true;
    reading(missionDoc(id), request<Mission | null>("mission.get", { id, lang: gameLanguage(), ...(ops ? { changes: { [kOps]: { text: ops } } } : {}) })).then(
      (mission) => {
        if (!live) return;
        forgetSaved(missionDoc(id));
        setState({ mission: mission && { ...mission, summary: named(mission.summary) }, error: "", missing: !mission });
      },
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [id, generation, ops]);
  return state;
}

export function valuesOf(m: Mission): Map<string, MissionValue> {
  const all = new Map<string, MissionValue>();
  for (const v of [...m.variants.flatMap((x) => x.values), ...m.cues.flatMap((c) => [...c.conditions.flatMap((k) => k.values), ...c.steps.flatMap((s) => s.values)])]) if (!all.has(v.key)) all.set(v.key, v);
  return all;
}

// The same game text stands at several places of a script (the offer, the accepted mission, an update): a new wording
// goes to all of them, or the old one would come back in the middle of the mission.
export function sameText(all: Map<string, MissionValue>): Map<string, string[]> {
  const byText = new Map<string, string[]>();
  for (const v of all.values()) if (v.type === "text") byText.set(textId(v.text), [...(byText.get(textId(v.text)) ?? []), v.key]);
  const out = new Map<string, string[]>();
  for (const keys of byText.values()) if (keys.length > 1) for (const k of keys) out.set(k, keys);
  return out;
}
// "{30254,1001}" and "readtext.{30254}.{1001}" are one text
const textId = (text: string) => (text.match(/\d+/g) ?? [text]).join(",");

export interface MissionEntry {
  key: string;
  name: MissionValue | null;  // null: the texts every variant uses
  values: MissionValue[];
}
// what stands on top of the page: a generic mission's text variants, else every mission the script offers or starts,
// once each (an accepted mission repeats its offer)
export function missionEntries(m: Mission): MissionEntry[] {
  if (m.variants.length) return m.variants.map((v, i) => ({ key: "v" + i, name: v.name ? v.values[0] : null, values: v.values }));
  const seen = new Set<string>();
  const out: MissionEntry[] = [];
  for (const cue of m.cues) {
    if (cue.technical) continue;
    for (const s of cue.steps) {
      if (s.kind !== "offer" && s.kind !== "mission") continue;
      const name = s.values.find((v) => v.label === "Name" && v.type !== "expression");
      if (!name || seen.has(textId(name.text))) continue;
      seen.add(textId(name.text));
      out.push({ key: cue.name + name.key, name, values: s.values.filter((v) => v.type !== "expression") });
    }
  }
  return out;
}

export interface ShownCue {
  cue: MissionCue;
  depth: number;  // among the cues shown: hidden parents take no room
  steps: MissionStep[];
}
export function shownCues(m: Mission, options: { technical: boolean; words: string[]; changed?: (v: MissionValue) => boolean }): ShownCue[] {
  const out: ShownCue[] = [];
  const parents: { depth: number; shown: boolean }[] = [];
  for (const cue of m.cues) {
    while (parents.length && parents[parents.length - 1].depth >= cue.depth) parents.pop();
    // (a changed value shows even where its step is an inner working)
    let steps = options.technical || options.changed ? cue.steps : cue.technical ? [] : cue.steps.filter((s) => !s.technical);
    const conditionChanged = !!options.changed && cue.conditions.some((k) => k.values.some(options.changed!));
    if (options.changed) steps = steps.filter((s) => s.values.some(options.changed!));
    if (options.words.length) {
      const has = (text: string) => options.words.every((w) => folded(text).includes(w));
      if (!has(`${cue.title} ${cue.name}`)) steps = steps.filter((s) => has([s.caption ?? "", ...s.values.flatMap((v) => [v.display ?? v.text, v.label])].join(" ")));
    }
    // (a step that only waits for something worth changing shows, too)
    const shown = steps.length > 0 || conditionChanged || (!options.changed && !options.words.length && !cue.technical && cue.conditions.some((k) => k.values.length > 0));
    if (shown) out.push({ cue, depth: parents.filter((p) => p.shown).length, steps });
    parents.push({ depth: cue.depth, shown });
  }
  return out;
}

// What the overview offers: every thing, number and choice of the script once, by the step (or condition) it stands in;
// what it pays apart from that. `computed`: the game works a payment out
export interface SettingGroup { cue: string; step?: MissionStep; words?: Word[]; values: MissionValue[] }
const setting = (v: MissionValue) => !["expression", "text", "gametext", "string"].includes(v.type);
const rewards = new Set(["reward", "money", "relation"]);
export function settingsOf(m: Mission): { groups: SettingGroup[]; reward: MissionValue[]; computed: boolean } {
  const seen = new Set<string>();
  const once = (values: MissionValue[]) => values.filter((v) => setting(v) && !seen.has(v.key) && seen.add(v.key));
  const groups: SettingGroup[] = [], reward: MissionValue[] = [];
  let computed = false;
  for (const cue of m.cues) {
    if (cue.technical) continue;
    for (const k of cue.conditions) {
      const values = once(k.values);
      if (values.length) groups.push({ cue: cue.name, words: k.words, values });
    }
    for (const step of cue.steps) {
      if (step.technical) continue;
      const values = once(step.values);
      if (rewards.has(step.kind)) {
        reward.push(...values);
        computed ||= step.values.some((v) => v.type === "expression");
      } else {
        computed ||= step.values.some((v) => v.type === "expression" && v.label === "Reward");
        reward.push(...values.filter((v) => v.label === "Reward"));
        const rest = values.filter((v) => v.label !== "Reward");
        if (rest.length) groups.push({ cue: cue.name, step, values: rest });
      }
    }
  }
  return { groups, reward, computed };
}
// the objectives a player reads, once each; a long story's stand in its course
export function objectivesOf(m: Mission, most = 12): MissionValue[] {
  const seen = new Set<string>();
  const out = m.cues.filter((c) => !c.technical).flatMap((c) => c.steps).filter((s) => !s.technical)
    .flatMap((s) => (s.kind === "objective" ? s.values : s.kind === "task" ? s.values.filter((v) => v.label === "Task") : []))
    .filter((v) => v.type === "text" && !seen.has(textId(v.text)) && seen.add(textId(v.text)));
  return out.length > most ? [] : out;
}

// the course's rows: steps with something to set, and between them how many have nothing (`opened`: those shown after all)
export type CourseRow = { key: string; shown: ShownCue; quiet: boolean } | { key: string; count: number };
export function courseRuns(cues: ShownCue[], all: boolean, opened: ReadonlySet<string>, chosen: string): CourseRow[] {
  const busy = (c: ShownCue) => !!c.cue.step || c.cue.conditions.some((k) => k.values.length > 0) || c.steps.some((s) => s.values.some((v) => v.type !== "expression"));
  const out: CourseRow[] = [];
  for (let i = 0; i < cues.length;) {
    if (busy(cues[i])) {
      out.push({ key: cues[i].cue.name, shown: cues[i], quiet: false });
      i++;
      continue;
    }
    let end = i;
    while (end < cues.length && !busy(cues[end])) end++;
    const run = cues.slice(i, end), key = "gap:" + run[0].cue.name;
    if (all || opened.has(key) || run.some((c) => c.cue.name === chosen)) out.push(...run.map((shown) => ({ key: shown.cue.name, shown, quiet: true })));
    else out.push({ key, count: run.length });
    i = end;
  }
  return out;
}

// what a closed step is about: the first thing a player would read there
export function headline(steps: MissionStep[]): string {
  for (const kinds of [["objective", "task"], ["offer", "mission", "message", "speech", "choice"], ["value", "text", "call", "briefing"]])
    for (const s of steps) {
      if (!kinds.includes(s.kind)) continue;
      const text = s.values.find((v) => v.type === "text" || v.type === "string" || v.type === "gametext");
      if (text) return text.display ?? text.text;
    }
  return "";
}
