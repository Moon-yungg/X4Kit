// A thing of the interface that is edited as a whole (a menu, a panel, the HUD): one draft value, so undo, "*" and Save
// work as in every other document
import { useEffect } from "react";
import { draftOf, endStep, forgetSaved, isDirty, justSaved, setField, useDraft } from "../entities/drafts";
import { textValue } from "../entities/model";

let typing = { doc: "", step: "" };

// `stored`: what the mod has, null: nothing yet; `data`: the answer it came with
export function useNote<T>(doc: string, key: string, stored: T | null | undefined, data: unknown) {
  const draft = useDraft(doc);
  useEffect(() => void forgetSaved(doc), [data, doc]);
  const written = stored ? JSON.stringify(stored) : "";
  // what was just saved shows until the game is read again with it
  const text = draft.changes[key]?.text ?? justSaved(doc)?.[key]?.text ?? written;
  return {
    draft,
    note: text ? (JSON.parse(text) as T) : null,
    // `step`: what is being typed in; typing on in one field is one undo step
    set: (next: T, step = "") => {
      if (!step || typing.doc !== doc || typing.step !== step) endStep(doc);
      typing = { doc, step };
      setField(doc, key, textValue(JSON.stringify(next)), textValue(written));
    },
  };
}
export function startNote<T>(doc: string, key: string, note: T): void {
  forgetSaved(doc);
  if (!isDirty(doc)) setField(doc, key, textValue(JSON.stringify(note)), textValue(""));
}
export const draftNote = <T,>(doc: string, key: string): T | null => {
  const text = draftOf(doc).changes[key]?.text;
  return text ? (JSON.parse(text) as T) : null;
};
