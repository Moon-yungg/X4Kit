// A raw file being edited: its whole text is one draft value, with the text it was made from
import { discard, draftOf, forgetSaved, justSaved, registerSaver, setField } from "./entities/drafts";
import { t } from "./i18n";
import { authorPatch } from "./project";
import { toast } from "./ui/Toast";

export const fileDoc = (path: string) => `file:${path}`;
const kText = "text";
export const fileText = (doc: string) => draftOf(doc).changes[kText];

// `now`: the file as the game reads it with the mod
export function editFile(doc: string, text: string, now: string) {
  setField(doc, kText, { text, was: fileText(doc)?.was ?? now }, { text: now });
}
// the edits as they are, made from `now`: what changed underneath goes when they are saved
export function rebaseFile(doc: string, now: string) {
  const mine = fileText(doc);
  if (!mine) return;
  discard(doc);
  setField(doc, kText, { text: mine.text, was: now }, { text: now });
}
// The file was read again. What was typed on while our own save ran was made from what that save wrote; any other
// difference is somebody else's, and the page asks (true)
export function fileRead(doc: string, now: string, before: string | null): boolean {
  const mine = fileText(doc);
  if (mine && justSaved(doc) && mine.was === before) rebaseFile(doc, now);
  forgetSaved(doc);
  const left = fileText(doc);
  if (left && left.text === now) discard(doc);
  return !!left && left.text !== now && left.was !== now;
}

registerSaver("file", async (doc, changes) => {
  const path = doc.slice(5), { text, was } = changes[kText];
  // (the host writes the whole difference to the game: a text made from an older state would take out what came since, so
  // it refuses one whose `was` is not what stands there now, and the draft stays)
  const done = await authorPatch(path, text, was ?? "");
  if (done.removed) toast(t("Back to the game's own: the patch was removed from your mod."));
  else if (!done.written) toast(t("project.noChange"));
  return done.written || !!done.removed;
});
