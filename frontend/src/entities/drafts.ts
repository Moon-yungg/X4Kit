// Unsaved edits of open entities: a map of changed fields per tab, with undo and redo. Nothing reaches the mod before
// Save; closing a tab with edits asks (shell/documents.tsx). Saves run one after the other; what is typed while one
// runs stays an unsaved edit.
import { lookOf } from "../characters/parts";
import { useSyncExternalStore } from "react";
import { request, type HostError } from "../bridge";
import { gameLanguage, gameState } from "../game";
import { t } from "../i18n";
import { kOps, type MissionOp } from "../missions/model";
import { sameValue, type Entity, type Value } from "./model";

type Changes = Record<string, Value>;
interface Draft {
  changes: Changes;
  past: Changes[];
  future: Changes[];
  lastKey: string;
  base: Changes;  // what stood in the mod under each key when it was first changed
  mod: string | null;  // the folder of the mod it was made in; null: before there was one
  sent?: Changes;  // being written right now: undo does not go back behind it
}

const drafts = new Map<string, Draft>();
const listeners = new Set<() => void>();
const none: Draft = { changes: {}, past: [], future: [], lastKey: "", base: {}, mod: null };
let version = 0;
const notify = () => {
  version++;
  listeners.forEach((l) => l());
};
const subscribe = (l: () => void) => {
  listeners.add(l);
  return () => {
    listeners.delete(l);
  };
};

const openMod = () => gameState().project?.folder ?? null;
// (an edit made without a mod belongs to the first one it is worked on in)
const put = (doc: string, d: Pick<Draft, "changes" | "past" | "future" | "lastKey">, base: Changes = {}) => {
  const before = drafts.get(doc);
  drafts.set(doc, { ...d, base: { ...base, ...before?.base }, mod: before?.mod ?? openMod(), sent: before?.sent });
  notify();
};

export const draftOf = (doc: string): Draft => drafts.get(doc) ?? none;
export const useDraft = (doc: string): Draft => useSyncExternalStore(subscribe, () => draftOf(doc));
export const useDraftVersion = () => useSyncExternalStore(subscribe, () => version);
const changed = (doc: string) => Object.keys(draftOf(doc).changes).length > 0;
export const dirtyDocs = () => [...drafts.keys()].filter(changed);
// what another mod must not get: edits made in the open one (a recording of a face fits any)
export const modDocs = () => dirtyDocs().filter((d) => draftOf(d).mod !== null && !d.startsWith("facerecorder:"));

// Forms that make something new (an import) and are filled in, but not made yet: nothing to save, yet something to lose
const unfinished = new Map<string, () => void>();
export function setUnfinished(doc: string, onDiscard: (() => void) | null) {
  const had = unfinished.has(doc);
  if (onDiscard) unfinished.set(doc, onDiscard);
  else unfinished.delete(doc);
  if (had !== !!onDiscard) notify();
}
export const unfinishedDocs = () => [...unfinished.keys()];

// Pages whose steps are their own (the face recorder): undo and redo go to them, their unsaved mark stays
interface Steps { undo: () => void; redo: () => void }
const stepsOf = new Map<string, Steps>();
export function ownSteps(doc: string, steps: Steps) {
  stepsOf.set(doc, steps);
  return () => void (stepsOf.get(doc) === steps && stepsOf.delete(doc));
}

// The table of a kind (CompareView.tsx) has no draft of its own: it is dirty with any entity of the kind, and saving or
// discarding it means all of them
export const tableDoc = (kind: string) => `table:${kind}`;
export const parseTableDoc = (doc: string) => (doc.startsWith("table:") ? doc.slice(6) : null);
// the interface's colours: one page over two kinds (interface/ColoursPage.tsx), with a table's undo
export const kUiColours = "uicolours";
export const kResearchTree = "researchtree";  // likewise one page over all research (research/ResearchTree.tsx)
export const kMap = "map";  // the clusters moved on the galaxy map (map/MapView.tsx)
const isTable = (doc: string) => parseTableDoc(doc) !== null || doc === kUiColours || doc === kResearchTree || doc === kMap;
// A page that edits other entities along with its own (a station module's page the finds at it): they are saved, left and undone with it
const held = new Map<string, Set<string>>();
export function pageHolds(page: string, doc: string): void {
  held.set(page, (held.get(page) ?? new Set()).add(doc));
}
const pageDrafts = (page: string) => [page, ...(held.get(page) ?? [])];
// when each step was made or taken back, by the state it left: which of a page's drafts goes next
let clock = 0;
const stepTimes = new WeakMap<Changes, number>();
const timed = (c: Changes): Changes => {
  const own = c === none.changes ? {} : c;  // (the empty one is everybody's)
  stepTimes.set(own, ++clock);
  return own;
};
const latest = (page: string, of: (d: Draft) => Changes | undefined): string => {
  const time = (doc: string) => stepTimes.get(of(draftOf(doc)) ?? {}) ?? (of(draftOf(doc)) ? 0 : -1);
  return pageDrafts(page).reduce((a, b) => (time(b) > time(a) ? b : a));
};
const undone = (d: Draft) => d.past.at(-1), ahead = (d: Draft) => d.future[0];
export const canUndo = (page: string) => pageDrafts(page).some((d) => draftOf(d).past.length > 0);
export const canRedo = (page: string) => pageDrafts(page).some((d) => draftOf(d).future.length > 0);

export const draftsOf = (doc: string): string[] => {
  const kind = parseTableDoc(doc);
  if (doc === kUiColours) return dirtyDocs().filter((d) => d.startsWith("entity:uiplace:") || d.startsWith("entity:colour:"));
  if (doc === kResearchTree) return dirtyDocs().filter((d) => d.startsWith("entity:research:"));
  if (doc === kMap) return dirtyDocs().filter((d) => d.startsWith("entity:clusterposition:"));
  return kind === null ? pageDrafts(doc).filter(changed) : dirtyDocs().filter((d) => d.startsWith(`entity:${kind}:`));
};
export const isDirty = (doc: string) => draftsOf(doc).length > 0;
// the entities edited in a table, a step each, so that its undo finds the last one
const journals = new Map<string, { past: string[]; future: string[] }>();
export function setTableField(table: string, doc: string, fields: { key: string; value: Value; saved: Value | undefined }[], join = false) {
  if (!join) endStep(doc);
  const before = draftOf(doc);
  setFields(doc, fields, join);
  endStep(doc);
  if (!join && draftOf(doc) !== before) journals.set(table, { past: [...(journals.get(table)?.past ?? []), doc], future: [] });
}
export const tableSteps = (table: string) => {
  const j = journals.get(table);
  return { undo: !!j?.past.some((d) => draftOf(d).past.length), redo: !!j?.future.some((d) => draftOf(d).future.length) };
};
// one step of the table: the last entity that still has one (its form's own undo may have been quicker)
function tableStep(table: string, from: "past" | "future"): void {
  const j = journals.get(table);
  if (!j) return;
  const list = [...j[from]], to = from === "past" ? "future" : "past";
  while (list.length) {
    const doc = list.pop()!;
    if (!draftOf(doc)[from].length) continue;
    journals.set(table, from === "past" ? { past: list, future: [...j.future, doc] } : { past: [...j.past, doc], future: list });
    return from === "past" ? undo(doc) : redo(doc);
  }
  journals.set(table, { ...j, [from]: [], [to]: j[to] });
  notify();
}

// `saved`: the field's value in the mod now; a change back to it is no change any more
export function setField(doc: string, key: string, value: Value, saved: Value | undefined) {
  const d = draftOf(doc);
  if (sameValue(value, d.changes[key] ?? saved)) return;
  const changes = { ...d.changes };
  if (sameValue(value, saved)) delete changes[key];
  else changes[key] = value;
  // typing on in one field is one undo step
  const joined = d.lastKey === key && value.rows === undefined && d.past.length > 0;
  put(doc, { changes, past: joined ? d.past : [...d.past, timed(d.changes)].slice(-100), future: [], lastKey: key }, saved && { [key]: saved });
}
// several places at once, one undo step (a mission's text stands where the script uses it)
// `join`: part of the last step (a job's ships follow its faction), so one undo takes both back
export function setFields(doc: string, fields: { key: string; value: Value; saved: Value | undefined }[], join = false) {
  if (fields.length === 1 && !join) return setField(doc, fields[0].key, fields[0].value, fields[0].saved);
  const d = draftOf(doc);
  if (fields.every((f) => sameValue(f.value, d.changes[f.key] ?? f.saved))) return;
  const changes = { ...d.changes };
  for (const f of fields) {
    if (sameValue(f.value, f.saved)) delete changes[f.key];
    else changes[f.key] = f.value;
  }
  put(doc, { changes, past: join && d.past.length ? d.past : [...d.past, timed(d.changes)].slice(-100), future: [], lastKey: "" },
    Object.fromEntries(fields.flatMap((f) => (f.saved ? [[f.key, f.saved]] : []))));
}
// the whole draft anew, one undo step (a mission's steps: the changes so far become part of the operations)
export function replaceChanges(doc: string, changes: Changes) {
  const d = draftOf(doc);
  put(doc, { changes, past: [...d.past, timed(d.changes)].slice(-100), future: [], lastKey: "" });
}
export function endStep(doc: string) {
  const d = drafts.get(doc);
  if (d) d.lastKey = "";
}
export function undo(doc: string) {
  if (stepsOf.has(doc)) return stepsOf.get(doc)!.undo();
  if (isTable(doc)) return tableStep(doc, "past");
  doc = latest(doc, undone);
  const d = drafts.get(doc);
  if (!d?.past.length) return;
  put(doc, { changes: d.past[d.past.length - 1], past: d.past.slice(0, -1), future: [timed(d.changes), ...d.future], lastKey: "" });
}
export function redo(doc: string) {
  if (stepsOf.has(doc)) return stepsOf.get(doc)!.redo();
  if (isTable(doc)) return tableStep(doc, "future");
  doc = latest(doc, ahead);
  const d = drafts.get(doc);
  if (!d?.future.length) return;
  put(doc, { changes: d.future[0], past: [...d.past, timed(d.changes)], future: d.future.slice(1), lastKey: "" });
}
export function discard(doc: string) {
  const drop = unfinished.get(doc);
  unfinished.delete(doc);
  drop?.();
  if (draftsOf(doc).concat(doc).map((d) => drafts.delete(d)).includes(true) || drop) notify();
}

export const entityDoc = (kind: string, id: string) => `entity:${kind}:${id}`;
export function parseEntityDoc(doc: string): { kind: string; id: string } | null {
  const m = /^entity:([^:]+):(.+)$/.exec(doc);
  return m && { kind: m[1], id: m[2] };
}

export const missionDoc = (id: string) => `mission:${id}`;
export const parseMissionDoc = (doc: string) => (doc.startsWith("mission:") ? doc.slice(8) : null);

export const scriptDoc = (id: string) => `script:${id}`;
const parseScriptDoc = (doc: string) => (doc.startsWith("script:") ? doc.slice(7) : null);
// a script whose text has new problems: its page asks whether to save it as it is
const asking = new Map<string, (problems: unknown[]) => Promise<boolean>>();
export function forceScript(doc: string, ask: (problems: unknown[]) => Promise<boolean>) {
  asking.set(doc, ask);
  return () => void (asking.get(doc) === ask && asking.delete(doc));
}
async function saveScript(doc: string, id: string, changes: Changes): Promise<void> {
  const { readable, problems } = await request<{ readable: boolean; problems: { known: boolean }[] }>("script.analyze", { id, text: changes.source?.text, lang: gameLanguage() });
  if (!readable) throw new Error(t("Not saved: the source is broken. The game could not read this script."));
  const fresh = problems.filter((p) => !p.known);
  if (fresh.length && !(await asking.get(doc)?.(fresh))) throw new Error(t("Not saved: the script has problems the game's rules for scripts do not allow."));
  await request("script.save", { id, changes, force: fresh.length > 0 });
}

export const characterDoc = (id: string) => `character:${id}`;      // of the game
export const myCharacterDoc = (id: string) => `mycharacter:${id}`;  // imported
// what the host is asked for a character's page: lists of ids, a name, a switch
async function saveCharacter(doc: string, changes: Changes): Promise<void> {
  const [kind, id] = [doc.slice(0, doc.indexOf(":")), doc.slice(doc.indexOf(":") + 1)];
  const ids = (key: string) => (changes[key]?.rows ?? []).map((r) => r.id.text);
  if (kind === "character") {
    if (changes.groups) await request("character.setGroups", { id, groups: ids("groups"), lang: gameLanguage() });
    if (changes.look) await request("character.setLook", { id, look: lookOf(changes.look), lang: gameLanguage() });
    return;
  }
  const next = Object.fromEntries(Object.entries(changes).map(([k, v]) => [k, k === "title" ? v.text : k === "look" ? lookOf(v) : k === "randomName" ? v.text !== "0" : ids(k)]));
  await request("character.update", { id, changes: next, lang: gameLanguage() });
}

// documents that save in a way of their own, by the word before the ":" (an own menu: interface/menuState.ts); `false`:
// there was nothing to write, what was sent is not in the mod
const savers = new Map<string, (doc: string, changes: Changes) => Promise<unknown>>();
export const registerSaver = (kind: string, save: (doc: string, changes: Changes) => Promise<unknown>) => void savers.set(kind, save);

// The rows a changed list was made from: the host writes only what differs, so that another form that shares them (a ship's
// variants have one model) keeps what it saved since
export const basesOf = (doc: string, changes: Changes) => {
  const { base } = draftOf(doc), rows = Object.keys(changes).filter((k) => base[k]?.rows);
  return rows.length ? { base: Object.fromEntries(rows.map((k) => [k, base[k]])) } : {};
};

async function send(doc: string, changes: Changes): Promise<unknown> {
  const own = savers.get(doc.split(":")[0]);
  const at = parseEntityDoc(doc), mission = parseMissionDoc(doc), script = parseScriptDoc(doc);
  if (own) return own(doc, changes);
  else if (script !== null) await saveScript(doc, script, changes);
  else if (at || mission !== null) await request(at ? "entity.save" : "mission.save", { ...(at ? { ...at, ...basesOf(doc, changes) } : { id: mission }), changes, lang: gameLanguage() });
  else if (/^(my)?character:/.test(doc)) await saveCharacter(doc, changes);
  else throw new Error(t("Not saved: X4Kit cannot save \u201C%1\u201D.", doc));
}

// What is left of a state of the draft once `sent` stands in the mod: the fields that hold something else by now, one
// taken back to its old value included. A mission's edit names the text it replaces, which is the sent one now.
function leftValues(state: Changes, sent: Changes, base: Changes, mission: boolean): Changes {
  const out: Changes = {};
  for (const key of new Set([...Object.keys(state), ...Object.keys(sent)])) {
    const now = state[key] ?? base[key] ?? { text: "" };
    if (!(key in sent)) out[key] = now;
    else if (!sameValue(now, sent[key])) out[key] = mission ? { ...now, was: sent[key].text } : now;
  }
  return out;
}
const split = (changes: Changes): { ops: MissionOp[]; values: Changes } => {
  const { [kOps]: ops, ...values } = changes;
  return { ops: ops ? (JSON.parse(ops.text) as MissionOp[]) : [], values };
};
function leftOf(doc: string, state: Changes, sent: Changes, base: Changes): Changes {
  if (parseMissionDoc(doc) === null) {
    const left = leftValues(state, sent, base, false);
    // (what changes in a sector from above is told by its places before the save: said again it would be done twice)
    if (sent.places) delete left.places;
    return left;
  }
  // a mission's steps: the operations after the sent ones. Values sent beside them went into the list since (withOperation)
  const was = split(sent), now = split(state);
  if (JSON.stringify(now.ops.slice(0, was.ops.length)) !== JSON.stringify(was.ops)) return state;
  const rest = now.ops.slice(was.ops.length);
  if (!rest.length) return leftValues(now.values, was.values, base, true);
  const first = rest[0].kind === "values" ? rest.shift()!.changes ?? {} : {};
  const values = leftValues(first, was.values, base, true);
  if (Object.keys(values).length) rest.unshift({ kind: "values", changes: Object.fromEntries(Object.entries(values).map(([k, v]) => [k, { text: v.text, ...(v.was === undefined ? {} : { was: v.was }) }])) });
  return { ...(rest.length ? { [kOps]: { text: JSON.stringify(rest) } } : {}), ...now.values };
}

// One write: the drafts are marked as sent, so that edits made meanwhile are told apart, and settled with its answer
async function write(docs: string[], run: (sent: Map<string, Changes>) => Promise<unknown>): Promise<void> {
  const before = new Map(docs.map((doc) => [doc, draftOf(doc)]));
  for (const [doc, d] of before) drafts.set(doc, { ...d, past: [], future: [], lastKey: "", sent: d.changes });
  notify();
  // (a draft discarded meanwhile is gone, and one begun after that knows nothing of `sent`)
  const mine = (doc: string) => (drafts.get(doc)?.sent === before.get(doc)!.changes ? drafts.get(doc)! : null);
  let wrote: unknown;
  try {
    wrote = await run(new Map([...before].map(([doc, d]) => [doc, d.changes])));
  } catch (e) {
    for (const [doc, d] of before) {
      const now = mine(doc);
      if (now) drafts.set(doc, { ...now, past: [...d.past, ...now.past].slice(-100), future: now.past.length ? now.future : d.future, sent: undefined });
    }
    notify();
    throw e;
  }
  for (const [doc, d] of before) {
    // (a mission's places move with its steps: values saved before them no longer say where they stand)
    if (wrote === false) saved.delete(doc);
    else saved.set(doc, parseMissionDoc(doc) === null ? { ...saved.get(doc), ...d.changes } : d.changes);
    const now = mine(doc);
    if (!now) continue;
    const left = (state: Changes) => leftOf(doc, state, d.changes, now.base);
    const changes = left(now.changes), past = now.past.map(left);
    if (Object.keys(changes).length || past.length) drafts.set(doc, { changes, past, future: now.future.map(left), lastKey: "", base: { ...now.base, ...d.changes }, mod: d.mod ?? openMod() });
    else drafts.delete(doc);
  }
  notify();
}

// the field the host refused, for the form to show it there: only while its value is still the refused one
const refusals = new Map<string, { key: string; message: string; value: Value }>();
function noteRefusal(docs: string[], e: unknown) {
  const about = (e as Partial<HostError>).about ?? "", key = about.slice(about.lastIndexOf(": ") + 1).trim();
  // (of several saved at once, the answer names the thing and not its page)
  const those = key ? docs.filter((d) => draftOf(d).changes[key]) : [];
  if (those.length === 1) refusals.set(those[0], { key, message: (e as Error).message, value: draftOf(those[0]).changes[key] });
}
export function refusalOf(doc: string): { key: string; message: string } | null {
  const r = refusals.get(doc);
  return r && draftOf(doc).changes[r.key] === r.value ? r : null;
}

export interface SaveResult {
  saved: string[];
  failed: { doc: string; error: Error }[];
}
async function saveNow(docs: string[]): Promise<SaveResult> {
  const result: SaveResult = { saved: [], failed: [] };
  const refuse = (doc: string, error: unknown) => void result.failed.push({ doc, error: error as Error });
  const attempt = (part: string[], run: (sent: Map<string, Changes>) => Promise<unknown>) =>
    write(part, run).then(() => void result.saved.push(...part), (e) => {
      part.forEach((doc) => refuse(doc, e));
      noteRefusal(part, e);
      notify();
    });
  const due = [...new Set(docs)].filter(changed).filter((doc) => {
    const { mod } = draftOf(doc);
    if (mod === null || mod === openMod() || doc.startsWith("facerecorder:")) return true;
    refuse(doc, new Error(t("Not saved: these edits were made in the mod in %1. Open it again to save them.", mod)));
    return false;
  });
  // several entities go in one request: each file is written once and the game read again once
  const entities = due.filter((d) => parseEntityDoc(d));
  if (entities.length > 1)
    await attempt(entities, (sent) => request("entity.saveMany", { items: [...sent].map(([doc, changes]) => ({ ...parseEntityDoc(doc)!, changes, ...basesOf(doc, changes) })), lang: gameLanguage() }));
  for (const doc of due) if (entities.length < 2 || !entities.includes(doc)) await attempt([doc], (sent) => send(doc, sent.get(doc)!));
  return result;
}

// one queue for all saves: the second one finds only what the first left
let queue: Promise<unknown> = Promise.resolve();
let running = 0;
export const isSaving = () => running > 0;
export const useSaving = () => useSyncExternalStore(subscribe, isSaving);
export function saveDrafts(docs: string[]): Promise<SaveResult> {
  running++;
  notify();
  const next = queue.then(() => saveNow(docs)).finally(() => {
    running--;
    notify();
  });
  queue = next.catch(() => {});
  return next;
}

// changes the host is still working out (a mission's steps, a script's elements): Save and Close wait for them
const operations = new Map<Promise<unknown>, string>();
export function operation<T>(doc: string, work: Promise<T>): Promise<T> {
  operations.set(work, doc);
  const over = () => void operations.delete(work);
  work.then(over, over);
  return work;
}
export async function whenOperated(): Promise<void> {
  while (operations.size) await Promise.allSettled([...operations.keys()]);
}

// what was just saved, shown until the reloaded game answers with it (the reload takes about a second)
const saved = new Map<string, Changes>();
export const justSaved = (doc: string): Changes | undefined => saved.get(doc);
export const forgetSaved = (doc: string) => saved.delete(doc);

export const currentValue = (entity: Entity, draft: Draft, key: string): Value =>
  draft.changes[key] ?? entity.values[key] ?? { text: "" };
