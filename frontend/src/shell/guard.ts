// Unsaved edits belong to the mod they were made in: before another one is opened, made or closed, it is asked what
// becomes of them
import { discard, modDocs, whenOperated } from "../entities/drafts";
import { t } from "../i18n";
import { commitTyping } from "./commands";
import { saveDocuments } from "./documents";
import { askQuestion } from "./questions";

// true: go on
export async function guardDrafts(): Promise<boolean> {
  commitTyping();
  await whenOperated();
  const docs = modDocs();
  if (!docs.length) return true;
  const answer = await askQuestion({
    title: t("Save your changes?"),
    text: docs.length === 1 ? t("One change in the open mod is not saved yet. Without saving it is lost.") : t("%1 changes in the open mod are not saved yet. Without saving they are lost.", docs.length),
    choices: [{ id: "discard", label: t("Discard"), variant: "danger" }, { id: "save", label: t("Save"), variant: "primary" }],
  });
  if (answer === "discard") docs.forEach(discard);
  return answer === "discard" || (answer === "save" && (await saveDocuments(docs)) && !modDocs().length);
}
