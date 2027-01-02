import { beforeEach, describe, expect, it, vi } from "vitest";

const host = vi.hoisted(() => ({
  asked: [] as { method: string; params: any }[],
  answer: (async () => undefined) as (method: string, params: any) => Promise<any>,
  project: { folder: "C:/mods/a" } as { folder: string } | null,
}));
vi.mock("../bridge", () => ({
  request: (method: string, params: any) => (host.asked.push({ method, params }), host.answer(method, params)),
  on: () => () => {}, post: () => {}, command: () => {}, inHost: true,
}));
vi.mock("../game", async (load) => ({ ...(await load<object>()), gameState: () => ({ state: "ready", project: host.project }) }));

import { canRedo, canUndo, dirtyDocs, discard, draftOf, draftsOf, endStep, entityDoc, isDirty, isSaving, justSaved, kMap, missionDoc, modDocs, operation, ownSteps, pageHolds, redo, registerSaver, replaceChanges, saveDrafts, scriptDoc, setField, setFields, setTableField, setUnfinished, undo, unfinishedDocs, whenOperated } from "./drafts";
import { kOps, withOperation } from "../missions/model";

const v = (text: string, was?: string) => (was === undefined ? { text } : { text, was });
let release: (() => void)[] = [];
const held = () => new Promise<void>((r) => release.push(r));
const until = async (test: () => boolean) => { while (!test()) await new Promise((r) => setTimeout(r, 1)); };

beforeEach(() => {
  dirtyDocs().forEach(discard);
  host.asked = [];
  host.answer = async () => undefined;
  host.project = { folder: "C:/mods/a" };
  release = [];
});

describe("typing on while a save runs", () => {
  const doc = entityDoc("ware", "water");
  it("keeps what changed since and drops what was sent", async () => {
    host.answer = held;
    setField(doc, "name", v("Wa"), v("Water"));
    setField(doc, "price", v("5"), v("1"));
    const saving = saveDrafts([doc]);
    await until(() => release.length === 1);
    setField(doc, "name", v("Was"), v("Water"));
    setField(doc, "volume", v("2"), v("1"));
    release[0]();
    expect((await saving).failed).toEqual([]);
    expect(draftOf(doc).changes).toEqual({ name: v("Was"), volume: v("2") });
    expect(justSaved(doc)).toMatchObject({ name: v("Wa"), price: v("5") });
    undo(doc);
    expect(draftOf(doc).changes).toEqual({ name: v("Was") });
    undo(doc);  // the step the save made: as it stands in the mod now
    expect(draftOf(doc).changes).toEqual({});
    redo(doc);
    expect(draftOf(doc).changes).toEqual({ name: v("Was") });
  });
  it("sees a field taken back to its old value meanwhile as a change", async () => {
    host.answer = held;
    setField(doc, "name", v("New"), v("Water"));
    const saving = saveDrafts([doc]);
    await until(() => release.length === 1);
    setField(doc, "name", v("Water"), v("Water"));
    release[0]();
    await saving;
    expect(draftOf(doc).changes).toEqual({ name: v("Water") });
  });
  it("does not go back behind what is being written", async () => {
    host.answer = held;
    setField(doc, "name", v("New"), v("Water"));
    const saving = saveDrafts([doc]);
    await until(() => release.length === 1);
    undo(doc);
    expect(draftOf(doc).changes).toEqual({ name: v("New") });
    release[0]();
    await saving;
    expect(isDirty(doc)).toBe(false);
  });
  it("leaves nothing behind when the edits were discarded meanwhile", async () => {
    host.answer = held;
    setField(doc, "name", v("New"), v("Water"));
    const saving = saveDrafts([doc]);
    await until(() => release.length === 1);
    discard(doc);
    release[0]();
    await saving;
    expect(isDirty(doc)).toBe(false);
  });
  it("holds for several entities in one request", async () => {
    const other = entityDoc("ware", "ice");
    host.answer = held;
    setField(doc, "name", v("A"), v(""));
    setField(other, "name", v("B"), v(""));
    const saving = saveDrafts([doc, other]);
    await until(() => release.length === 1);
    setField(other, "name", v("Bb"), v(""));
    release[0]();
    expect((await saving).saved).toEqual([doc, other]);
    expect(host.asked.map((a) => a.method)).toEqual(["entity.saveMany"]);
    expect(isDirty(doc)).toBe(false);
    expect(draftOf(other).changes).toEqual({ name: v("Bb") });
  });
  it("gives a mission's kept value the text that stands there now", async () => {
    const mission = missionDoc("md/x.xml");
    host.answer = held;
    setField(mission, "a", v("one", "zero"), v("zero"));
    const saving = saveDrafts([mission]);
    await until(() => release.length === 1);
    setField(mission, "a", v("one more", "zero"), v("zero"));
    release[0]();
    await saving;
    expect(draftOf(mission).changes).toEqual({ a: v("one more", "one") });
    discard(mission);
  });
  it("keeps only the steps of a mission that were not sent", async () => {
    const mission = missionDoc("md/y.xml");
    host.answer = held;
    replaceChanges(mission, withOperation({}, { kind: "remove", at: "1" }));
    setField(mission, "a", v("one", "zero"), v("zero"));
    const saving = saveDrafts([mission]);
    await until(() => release.length === 1);
    replaceChanges(mission, withOperation(draftOf(mission).changes, { kind: "remove", at: "2" }));
    release[0]();
    await saving;
    expect(JSON.parse(draftOf(mission).changes[kOps].text)).toEqual([{ kind: "remove", at: "2" }]);
    discard(mission);
  });
  it("leaves a script's version to its page", async () => {
    const script = scriptDoc("md/z.xml");
    host.answer = (method) => (method === "script.analyze" ? Promise.resolve({ readable: true, problems: [] }) : held());
    setField(script, "source", v("<a/>", "v1"), v("<x/>"));
    const saving = saveDrafts([script]);
    await until(() => release.length === 1);
    setField(script, "source", v("<b/>", "v1"), v("<x/>"));
    release[0]();
    await saving;
    expect(draftOf(script).changes.source).toEqual(v("<b/>", "v1"));
    discard(script);
  });
  it("holds for pages with a saver of their own", async () => {
    let done = () => {};
    registerSaver("testpage", () => new Promise<void>((r) => (done = r)));
    setField("testpage:1", "text", v("a"), v(""));
    const saving = saveDrafts(["testpage:1"]);
    await until(() => isSaving());
    await new Promise((r) => setTimeout(r, 5));
    setField("testpage:1", "text", v("ab"), v(""));
    done();
    await saving;
    expect(draftOf("testpage:1").changes).toEqual({ text: v("ab") });
    discard("testpage:1");
  });
});

describe("saving", () => {
  const doc = entityDoc("ware", "water");
  it("runs one after the other and writes nothing twice", async () => {
    host.answer = held;
    setField(doc, "name", v("A"), v(""));
    const first = saveDrafts([doc]), second = saveDrafts([doc]);
    await until(() => release.length === 1);
    release[0]();
    await first;
    expect(await second).toMatchObject({ saved: [], failed: [] });
    expect(host.asked).toHaveLength(1);
    expect(isSaving()).toBe(false);
  });
  it("goes on after a failure and says what was not saved", async () => {
    const mission = missionDoc("md/a.xml");
    host.answer = async (method) => { if (method === "entity.save") throw new Error("no"); };
    setField(doc, "name", v("A"), v(""));
    setField(mission, "k", v("t", "s"), v("s"));
    const r = await saveDrafts([doc, mission]);
    expect(r.saved).toEqual([mission]);
    expect(r.failed.map((f) => [f.doc, f.error.message])).toEqual([[doc, "no"]]);
    expect(isDirty(doc)).toBe(true);
  });
  it("never passes over a page it does not know", async () => {
    setField("unheard:1", "x", v("1"), v(""));
    const r = await saveDrafts(["unheard:1"]);
    expect(r.failed).toHaveLength(1);
    expect(isDirty("unheard:1")).toBe(true);
    discard("unheard:1");
  });
  it("refuses what was changed in another mod", async () => {
    setField(doc, "name", v("A"), v(""));
    host.project = { folder: "C:/mods/b" };
    const r = await saveDrafts([doc]);
    expect(r.failed).toHaveLength(1);
    expect(host.asked).toEqual([]);
    expect(isDirty(doc)).toBe(true);
  });
  it("takes what was changed without a mod into the one made for it", async () => {
    host.project = null;
    setField(doc, "name", v("A"), v(""));
    expect(modDocs()).toEqual([]);
    host.project = { folder: "C:/mods/b" };
    expect((await saveDrafts([doc])).saved).toEqual([doc]);
  });
  it("waits for a change of the steps that is still being made", async () => {
    let done = () => {};
    void operation(doc, new Promise<void>((r) => (done = r)).then(() => setField(doc, "name", v("A"), v(""))));
    let waited = false;
    const wait = whenOperated().then(() => (waited = true));
    await new Promise((r) => setTimeout(r, 5));
    expect(waited).toBe(false);
    done();
    await wait;
    expect(isDirty(doc)).toBe(true);
  });
});

describe("steps", () => {
  it("of the map go over all its clusters, a move is one", () => {
    const a = entityDoc("clusterposition", "a"), b = entityDoc("clusterposition", "b");
    const to = (x: string, z: string) => [{ key: "x", value: v(x), saved: v("0") }, { key: "z", value: v(z), saved: v("0") }];
    setTableField(kMap, a, to("1", "1"));
    setTableField(kMap, b, to("2", "2"));
    expect(draftsOf(kMap)).toEqual([a, b]);
    undo(kMap);
    expect(draftsOf(kMap)).toEqual([a]);
    undo(kMap);
    expect(isDirty(kMap)).toBe(false);
    redo(kMap);
    expect(draftOf(a).changes).toEqual({ x: v("1"), z: v("1") });
    discard(kMap);
  });
  it("of one gesture are one", () => {
    const doc = entityDoc("faction", "argon");
    const rows = (n: string) => ({ text: "", rows: [{ relation: v(n) }] });
    const saved = rows("0");
    setFields(doc, [{ key: "r", value: rows("1"), saved }]);
    setFields(doc, [{ key: "r", value: rows("2"), saved }], true);
    setFields(doc, [{ key: "r", value: rows("3"), saved }], true);
    undo(doc);
    expect(isDirty(doc)).toBe(false);
    endStep(doc);
  });
  it("of a page with its own never touch its unsaved mark", () => {
    const doc = "facerecorder:new";
    setField(doc, "recording", v("1"), v(""));
    const step = vi.fn();
    const off = ownSteps(doc, { undo: step, redo: step });
    undo(doc);
    redo(doc);
    expect(step).toHaveBeenCalledTimes(2);
    expect(isDirty(doc)).toBe(true);
    off();
    discard(doc);
  });
});

it("knows forms that are not finished, and what the open mod holds", () => {
  const gone = vi.fn();
  setUnfinished("newship:new", gone);
  setField("facerecorder:new", "recording", v("1"), v(""));
  setField(entityDoc("ware", "water"), "name", v("A"), v(""));
  expect(unfinishedDocs()).toEqual(["newship:new"]);
  expect(modDocs()).toEqual([entityDoc("ware", "water")]);  // a recording fits any mod
  discard("newship:new");
  expect(gone).toHaveBeenCalledOnce();
  expect(unfinishedDocs()).toEqual([]);
});

it("says of a changed list what it was made from", async () => {
  const doc = entityDoc("ship", "ship_a"), other = entityDoc("ship", "ship_b");
  const rows = (...names: string[]) => ({ text: "", rows: names.map((name) => ({ name: v(name) })) });
  for (const d of [doc, other]) setField(d, "mounts", rows("a", "b"), rows("a")), setField(d, "hull", v("2"), v("1"));
  await saveDrafts([doc, other]);
  setField(doc, "mounts", rows("a", "c"), rows("a", "b"));
  await saveDrafts([doc]);
  const [many, one] = host.asked as unknown as { params: { items: { base: unknown }[]; base: unknown } }[];
  expect(many.params.items.map((i) => i.base)).toEqual([{ mounts: rows("a") }, { mounts: rows("a") }]);
  expect(one.params.base).toEqual({ mounts: rows("a", "b") });
});

it("saves, undoes and leaves what a page edits along with its own", async () => {
  const page = entityDoc("module", "pier"), finds = entityDoc("findplace", "pier_macro");
  pageHolds(page, finds);
  setField(page, "name", v("Pier"), v("Dock"));
  setField(finds, "places", v("one"), v(""));
  setField(page, "name", v("Long pier"), v("Dock"));
  expect(draftsOf(page)).toEqual([page, finds]);
  expect(draftsOf(finds)).toEqual([finds]);
  endStep(page);
  setField(finds, "other", v("two"), v(""));
  undo(page);  // the last step made, whichever draft it is in
  expect(Object.keys(draftOf(finds).changes)).toEqual(["places"]);
  undo(page), undo(page);
  expect(canUndo(page)).toBe(false);
  expect(isDirty(page)).toBe(false);
  redo(page), redo(page), redo(page);
  expect(canRedo(page)).toBe(false);
  expect(Object.keys(draftOf(finds).changes).sort()).toEqual(["other", "places"]);
  await saveDrafts(draftsOf(page));
  expect(isDirty(page)).toBe(false);
  setField(finds, "places", v("three"), v("one"));
  discard(page);
  expect(isDirty(finds)).toBe(false);
});
