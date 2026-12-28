// Questions the page asks before something is lost: one at a time, each answered with a promise
import { useState, useSyncExternalStore } from "react";
import { t } from "../i18n";
import { UsesBefore } from "../entities/uses";
import { Glyph, glyph } from "../icons";
import { Button, Checkbox, Dialog } from "../ui";

interface Choice { id: string; label: string; variant?: "primary" | "danger" }
export interface Thing { kind: string; id: string; ofGame?: boolean }
// `thing`: it is about to go, so the question shows what names it, and has to be ticked off when that loses something
interface Question { title: string; text: string; note?: string; choices: Choice[]; thing?: Thing; done: (id: string) => void }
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
export const askRemoval = async (name: string, thing?: Thing, along = ""): Promise<boolean> =>
  !!(await askQuestion({
    title: t("Delete %1?", name),
    text: [t("It exists only in your mod. Deleted, it is gone for good."), along].filter(Boolean).join(" "),
    choices: [{ id: "delete", label: t("Delete"), variant: "danger" }],
    thing,
  }));
// Something of the game: the mod takes it out, and can put it back
export const askTakeOut = async (name: string, thing: Thing): Promise<boolean> =>
  !!(await askQuestion({
    title: t("Remove %1 from the game?", name),
    text: "",
    note: t("You can restore it at any time: in the list under \u201cRemoved by your mod\u201d or in \u201cMy mod\u201d."),
    choices: [{ id: "remove", label: t("Remove"), variant: "danger" }],
    thing: { ...thing, ofGame: true },
  }));

// the loud box over what a removal breaks (map/ClusterRemoval.tsx, too)
export const DangerBox = ({ text }: { text: string }) => (
  <div className="danger-box" role="alert">
    <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Warning)}</span>
    <div>
      <div className="danger-title">{t("This can break the game")}</div>
      <p>{text}</p>
    </div>
  </div>
);

function Removal({ q }: { q: Question & { thing: Thing } }) {
  const [breaks, setBreaks] = useState(-1);  // -1: not known yet
  const [sure, setSure] = useState(false);
  return (
    <Dialog title={q.title} role="alertdialog" onClose={() => q.done("")}
      footer={
        <>
          <Button autoFocus onClick={() => q.done("")}>{t("Cancel")}</Button>
          {q.choices.map((c) => <Button key={c.id} variant={c.variant} data-choice={c.id} disabled={breaks < 0 || (breaks > 0 && !sure)} onClick={() => q.done(c.id)}>{c.label}</Button>)}
        </>
      }>
      {breaks > 0 && <DangerBox text={t("Other things still name it. Without it, the game leaves something out there, and missions can get stuck. Try it with a new game, not with a saved game you want to keep.")} />}
      {q.text && <p>{q.text}</p>}
      <div className="use-scroll"><UsesBefore {...q.thing} onOpen={() => q.done("")} onKnown={setBreaks} /></div>
      {q.note && <p className="form-note">{q.note}</p>}
      {breaks > 0 && <Checkbox checked={sure} onChange={setSure} label={t("I understand that this can break missions, game starts and saved games")} />}
    </Dialog>
  );
}

export function Questions() {
  const all = useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), () => open);
  const q = all[0];
  if (!q) return null;
  if (q.thing) return <Removal key={q.title} q={{ ...q, thing: q.thing }} />;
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
