// "Does this reach my saved game?": one short line beside Save and a sign at each change of the mod, the reasons in the tooltip
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import type { InSave, Kind } from "./model";

const order = ["now", "later", "unsure", "newgame"];
const signs = { now: Glyph.CheckMark, later: Glyph.Timer, unsure: Glyph.Info, newgame: Glyph.Warning };
const line = (r: InSave["reach"]) =>
  r === "now" ? t("Works in a saved game") : r === "later" ? t("Saved game: only what is new") : r === "newgame" ? t("Only in a new game") : t("Saved game: not certain");

export const strictest = (all: readonly InSave[]): InSave | undefined => all.reduce<InSave | undefined>((a, b) => (a && order.indexOf(a.reach) >= order.indexOf(b.reach) ? a : b), undefined);

export interface Named extends InSave { labels: string[] }
// the fields a form has changed, those with the same answer together, the strictest first
export function reachOf(kind: Kind, changed: readonly string[], added: boolean): Named[] {
  const fields = kind.sections.flatMap((s) => s.fields);
  const all = new Map<string, Named>();
  for (const key of changed) {
    const field = fields.find((f) => f.key === key);
    const reach = field?.inSave ?? kind.inSave;
    const it = all.get(reach.reach + reach.why) ?? { ...reach, labels: [] };
    if (field) it.labels.push(t(field.label));
    all.set(reach.reach + reach.why, it);
  }
  // (a thing of the mod no savegame knows yet: nothing of it is held there)
  return [...all.values()].map((r) => (added && r.reach !== "newgame" && kind.inSave.reach === "now" ? { ...r, ...kind.inSave } : r)).sort((a, b) => order.indexOf(b.reach) - order.indexOf(a.reach));
}

const reasons = (all: readonly Named[]) =>
  [...all.map((r) => [all.length > 1 ? `${line(r.reach)}: ${r.labels.join(", ")}` : "", r.why && t(r.why)].filter(Boolean).join("\n")), t("The game reads a mod when it starts: restart X4 after building.")].join("\n\n");

export function SaveNote({ reach }: { reach: readonly Named[] }) {
  if (!reach.length) return null;
  return <span className="in-save" data-in-save={reach[0].reach} title={reasons(reach)}><span className="ui-glyph" aria-hidden="true">{glyph(signs[reach[0].reach])}</span>{line(reach[0].reach)}</span>;
}

export const SaveSign = ({ reach }: { reach: InSave }) => (
  <span className="in-save" data-in-save={reach.reach} role="img" aria-label={line(reach.reach)} title={[line(reach.reach), reach.why && t(reach.why)].filter(Boolean).join("\n")}>
    <span className="ui-glyph" aria-hidden="true">{glyph(signs[reach.reach])}</span>
  </span>
);
