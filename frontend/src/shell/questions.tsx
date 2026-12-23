// Questions the page asks before something is lost: one at a time, each answered with a promise
import { useSyncExternalStore } from "react";
import { t } from "../i18n";
import { Button, Dialog } from "../ui";

interface Choice { id: string; label: string; variant?: "primary" | "danger" }
interface Question { title: string; text: string; note?: string; choices: Choice[]; done: (id: string) => void }
let open: Question[] = [];
const listeners = new Set<() => void>();
const set = (next: Question[]) => {
  open = next;
  listeners.forEach((l) => l());
};
// resolves with the chosen id, "" for cancel
export const askQuestion = (q: Omit<Question, "done">) =>
  new Promise<string>((done) => {
    const own: Question = { ...q, done: (id) => (set(open.filter((o) => o !== own)), done(id)) };
    set([...open, own]);
  });

// Something of one's own goes for good: the game has nothing to put in its place
export const askRemoval = async (name: string): Promise<boolean> =>
  !!(await askQuestion({
    title: t("Delete %1?", name),
    text: t("It exists only in your mod. Deleted, it is gone for good."),
    choices: [{ id: "delete", label: t("Delete"), variant: "danger" }],
  }));

export function Questions() {
  const all = useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), () => open);
  const q = all[0];
  if (!q) return null;
  return (
    <Dialog key={q.title} title={q.title} role="alertdialog" size="narrow" onClose={() => q.done("")}
      footer={
        <>
          <Button autoFocus onClick={() => q.done("")}>{t("Cancel")}</Button>
          {q.choices.map((c) => <Button key={c.id} variant={c.variant} data-choice={c.id} onClick={() => q.done(c.id)}>{c.label}</Button>)}
        </>
      }>
      <p>{q.text}</p>
      {q.note && <p className="form-note">{q.note}</p>}
    </Dialog>
  );
}
