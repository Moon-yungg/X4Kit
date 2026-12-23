import { beforeEach, expect, it, vi } from "vitest";

const host = vi.hoisted(() => ({ asked: [] as string[], now: "<a/>" }));
vi.mock("./bridge", () => ({
  request: async (method: string, params: { was?: string }) => {
    host.asked.push(method);
    if (params.was !== host.now) throw new Error("changed since it was read");
    return { ops: 1, file: "x", written: true };
  },
  on: () => () => {}, post: () => {}, command: () => {}, inHost: true,
}));
import { discard, forgetSaved, isDirty, saveDrafts } from "./entities/drafts";
import { editFile, fileDoc, fileRead, fileText, rebaseFile } from "./fileDraft";

const doc = fileDoc("libraries/wares.xml");
beforeEach(() => {
  discard(doc);
  forgetSaved(doc);
  host.asked = [];
  host.now = "<a/>";
});

it("writes a file edited from what is there", async () => {
  editFile(doc, "<b/>", "<a/>");
  expect((await saveDrafts([doc])).saved).toEqual([doc]);
  expect(host.asked).toEqual(["project.author"]);
  expect(isDirty(doc)).toBe(false);
});
it("writes over nothing that came since, until told to", async () => {
  editFile(doc, "<b/>", "<a/>");
  host.now = "<c/>";
  expect((await saveDrafts([doc])).failed).toHaveLength(1);
  expect(fileText(doc).text).toBe("<b/>");
  expect(fileRead(doc, "<c/>", "<a/>")).toBe(true);
  editFile(doc, "<bb/>", "<c/>");  // typing on does not hide it
  expect(fileRead(doc, "<c/>", "<c/>")).toBe(true);
  rebaseFile(doc, "<c/>");
  expect(fileRead(doc, "<c/>", "<c/>")).toBe(false);
  expect((await saveDrafts([doc])).saved).toEqual([doc]);
});
it("takes what was typed on during its own save as made from what it wrote", async () => {
  editFile(doc, "<b/>", "<a/>");
  const saving = saveDrafts([doc]);
  await Promise.resolve();
  await Promise.resolve();
  editFile(doc, "<bb/>", "<a/>");
  await saving;
  expect(fileRead(doc, "<b />", "<a/>")).toBe(false);
  expect(fileText(doc)).toEqual({ text: "<bb/>", was: "<b />" });
});
it("is no edit any more when the file says the same by now", () => {
  editFile(doc, "<b/>", "<a/>");
  expect(fileRead(doc, "<b/>", "<a/>")).toBe(false);
  expect(isDirty(doc)).toBe(false);
});
