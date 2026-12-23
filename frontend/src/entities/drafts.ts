// Unsaved edits of open entities: a map of changed fields per tab, with undo and redo. Nothing reaches the mod before
// Save; closing a tab with edits asks (shell/documents.tsx).
import { lookOf } from "../characters/parts";
import { useSyncExternalStore } from "react";
import { request } from "../bridge";
import { gameLanguage } from "../game";
import { t } from "../i18n";
import { sameValue, type Entity, type Value } from "./model";

type Changes = Record<string, Value>;
interface Draft {
  changes: Changes;
  past: Changes[];
  future: Changes[];
  lastKey: string;
}

const drafts = new Map<string, Draft>();
const listeners = new Set<() => void>();
const none: Draft = { changes: {}, past: [], future: [], lastKey: "" };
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

export const draftOf = (doc: string): Draft => drafts.get(doc) ?? none;
export const useDraft = (doc: string): Draft => useSyncExternalStore(subscribe, () => draftOf(doc));
export const useDraftVersion = () => useSyncExternalStore(subscribe, () => version);
const changed = (doc: string) => Object.keys(draftOf(doc).changes).length > 0;
export const dirtyDocs = () => [...drafts.keys()].filter(changed);

// The table of a kind (CompareView.tsx) has no draft of its own: it is dirty with any entity of the kind, and saving or
// discarding it means all of them
export const tableDoc = (kind: string) => `table:${kind}`;
export const parseTableDoc = (doc: string) => (doc.startsWith("table:") ? doc.slice(6) : null);
// the interface's colours: one page over two kinds (interface/ColoursPage.tsx), with a table's undo
export const kUiColours = "uicolours";
export const kResearchTree = "researchtree";  // likewise one page over all research (research/ResearchTree.tsx)
const isTable = (doc: string) => parseTableDoc(doc) !== null || doc === kUiColours || doc === kResearchTree;
export const draftsOf = (doc: string): string[] => {
  const kind = parseTableDoc(doc);
  if (doc === kUiColours) return dirtyDocs().filter((d) => d.startsWith("entity:uiplace:") || d.startsWith("entity:colour:"));
  if (doc === kResearchTree) return dirtyDocs().filter((d) => d.startsWith("entity:research:"));
  return kind === null ? [doc].filter(changed) : dirtyDocs().filter((d) => d.startsWith(`entity:${kind}:`));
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
  drafts.set(doc, { changes, past: joined ? d.past : [...d.past, d.changes].slice(-100), future: [], lastKey: key });
  notify();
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
  drafts.set(doc, { changes, past: join && d.past.length ? d.past : [...d.past, d.changes].slice(-100), future: [], lastKey: "" });
  notify();
}
// the whole draft anew, one undo step (a mission's steps: the changes so far become part of the operations)
export function replaceChanges(doc: string, changes: Changes) {
  const d = draftOf(doc);
  drafts.set(doc, { changes, past: [...d.past, d.changes].slice(-100), future: [], lastKey: "" });
  notify();
}
export function endStep(doc: string) {
  const d = drafts.get(doc);
  if (d) d.lastKey = "";
}
export function undo(doc: string) {
  if (isTable(doc)) return tableStep(doc, "past");
  const d = drafts.get(doc);
  if (!d?.past.length) return;
  drafts.set(doc, { changes: d.past[d.past.length - 1], past: d.past.slice(0, -1), future: [d.changes, ...d.future], lastKey: "" });
  notify();
}
export function redo(doc: string) {
  if (isTable(doc)) return tableStep(doc, "future");
  const d = drafts.get(doc);
  if (!d?.future.length) return;
  drafts.set(doc, { changes: d.future[0], past: [...d.past, d.changes], future: d.future.slice(1), lastKey: "" });
  notify();
}
export function discard(doc: string) {
  if (draftsOf(doc).concat(doc).map((d) => drafts.delete(d)).includes(true)) notify();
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
async function saveScript(doc: string, id: string): Promise<void> {
  const changes = draftOf(doc).changes;
  const { readable, problems } = await request<{ readable: boolean; problems: { known: boolean }[] }>("script.analyze", { id, text: changes.source?.text, lang: gameLanguage() });
  if (!readable) throw new Error(t("Not saved: the source is broken. The game could not read this script."));
  const fresh = problems.filter((p) => !p.known);
  if (fresh.length && !(await asking.get(doc)?.(fresh))) throw new Error(t("Not saved: the script has problems the game's rules for scripts do not allow."));
  await request("script.save", { id, changes, force: fresh.length > 0 });
}

export const characterDoc = (id: string) => `character:${id}`;      // of the game
export const myCharacterDoc = (id: string) => `mycharacter:${id}`;  // imported
// what the host is asked for a character's page: lists of ids, a name, a switch
function saveCharacter(doc: string): Promise<unknown> | null {
  const [kind, id] = [doc.slice(0, doc.indexOf(":")), doc.slice(doc.indexOf(":") + 1)];
  const changes = draftOf(doc).changes;
  const ids = (key: string) => (changes[key]?.rows ?? []).map((r) => r.id.text);
  if (kind === "character")
    return (async () => {
      if (changes.groups) await request("character.setGroups", { id, groups: ids("groups"), lang: gameLanguage() });
      if (changes.look) await request("character.setLook", { id, look: lookOf(changes.look), lang: gameLanguage() });
    })();
  if (kind !== "mycharacter") return null;
  const next = Object.fromEntries(Object.entries(changes).map(([k, v]) => [k, k === "title" ? v.text : k === "look" ? lookOf(v) : k === "randomName" ? v.text !== "0" : ids(k)]));
  return request("character.update", { id, changes: next, lang: gameLanguage() });
}

// documents that save in a way of their own, by the word before the ":" (an own menu: interface/menuState.ts)
const savers = new Map<string, (doc: string, changes: Changes) => Promise<unknown>>();
export const registerSaver = (kind: string, save: (doc: string, changes: Changes) => Promise<unknown>) => void savers.set(kind, save);

export async function saveDraft(doc: string): Promise<void> {
  if (!isDirty(doc)) return;
  const character = savers.get(doc.slice(0, doc.indexOf(":")))?.(doc, draftOf(doc).changes) ?? saveCharacter(doc);
  if (character) {
    await character;
    saved.set(doc, draftOf(doc).changes);
    drafts.delete(doc);
    notify();
    return;
  }
  const at = parseEntityDoc(doc), mission = parseMissionDoc(doc), script = parseScriptDoc(doc);
  if ((!at && !mission && !script) || !isDirty(doc)) return;
  if (script) await saveScript(doc, script);
  else await request(at ? "entity.save" : "mission.save", { ...(at ?? { id: mission }), changes: draftOf(doc).changes, lang: gameLanguage() });
  saved.set(doc, draftOf(doc).changes);
  drafts.delete(doc);
  notify();
}
// Several at once: the entities in one request, so that each file is written once and the game read again once
export async function saveDrafts(docs: string[]): Promise<void> {
  const entities = docs.filter((d) => parseEntityDoc(d) && isDirty(d));
  if (entities.length > 1) {
    const sent = entities.map((doc) => ({ doc, changes: draftOf(doc).changes }));
    await request("entity.saveMany", { items: sent.map(({ doc, changes }) => ({ ...parseEntityDoc(doc)!, changes })), lang: gameLanguage() });
    for (const { doc, changes } of sent) {
      saved.set(doc, changes);
      drafts.delete(doc);
    }
    notify();
  }
  for (const doc of docs) await saveDraft(doc);
}
// what was just saved, shown until the reloaded game answers with it (the reload takes about a second)
const saved = new Map<string, Changes>();
export const justSaved = (doc: string): Changes | undefined => saved.get(doc);
export const forgetSaved = (doc: string) => saved.delete(doc);

export const currentValue = (entity: Entity, draft: Draft, key: string): Value =>
  draft.changes[key] ?? entity.values[key] ?? { text: "" };
