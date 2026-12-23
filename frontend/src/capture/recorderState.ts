// What the recorder opens with, set from elsewhere (an NPC's page, "My mod"): kept outside React like importState
import { registerSaver } from "../entities/drafts";
import { openDocument } from "../shell/workbench";

export interface RecorderStart {
  npc?: string;   // a character macro
  line?: string;  // a spoken line, "l049/10201/1000001"
}
const starts = new Map<string, RecorderStart>();
export const recorderDoc = (line?: string) => `facerecorder:${line || "new"}`;
export function openRecorder(s: RecorderStart) {
  const doc = recorderDoc(s.line);
  starts.set(doc, { ...starts.get(doc), ...s });
  openDocument(doc);
}
export const recorderStart = (doc: string): RecorderStart => starts.get(doc) ?? {};

// Saving from outside the page (the tab's close question, Ctrl+S, "Save all"; entities/drafts.ts): each open recorder
// puts its own saving here; true when it saved, or there was nothing to save
const savers = new Map<string, () => Promise<boolean>>();
export const setRecorderSave = (doc: string, save: (() => Promise<boolean>) | null) => (save ? savers.set(doc, save) : savers.delete(doc));
export const saveRecorder = (doc: string): Promise<boolean> => savers.get(doc)?.() ?? Promise.resolve(true);
// (the recorder says itself what went wrong: no second message)
registerSaver("facerecorder", async (doc) => {
  if (!(await saveRecorder(doc))) throw new Error("");
});
