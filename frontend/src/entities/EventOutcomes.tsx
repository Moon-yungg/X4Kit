// How a diplomatic event ends: its answers side by side, so that their weights can be read as chances (outcomes.ts)
import { useEffect, useRef, useState } from "react";
import { request } from "../bridge";
import { Border } from "../figures/Border";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, EntityLink, NumberField, plainText, SelectField } from "../ui";
import { shareText } from "../ui/numbers";
import { currentValue, entityDoc, useDraft } from "./drafts";
import { FieldControl, FieldRow, showNumber } from "./fields";
import { textValue, useEntities, type Entity, type Row } from "./model";
import { NewAnswerDialog } from "./NewEvent";
import { answerOf, bonusAt, chances, dragged, toneOf, type Answer } from "./outcomes";
import { type WidgetProps } from "./widgets";

interface Rank { name: string; factor: number }
// the agent's ranks, from the rules of diplomacy as they are saved
function useRanks(): Rank[] {
  const generation = useGeneration();
  const [ranks, setRanks] = useState<Rank[]>([{ name: "", factor: 1 }]);
  useEffect(() => {
    let live = true;
    request<Entity | null>("entity.get", { kind: "diplomacyrules", id: "diplomacy", lang: gameLanguage() }).then((e) => {
      const rows = (e?.values.ranks?.rows ?? []).map((r) => ({ name: plainText(r.name?.display || r.from.text), factor: r.bonus?.text ? Number(r.bonus.text) : 1 }));
      if (live && rows.length) setRanks(rows);
    }, (e: Error) => live && fail(e));
    return () => void (live = false);
  }, [generation]);
  return ranks;
}

interface Shown { id: string; name: string; answer: Answer }
const shownRows = (rows: Row[]): Shown[] => rows.map((r) => ({ id: r.id.text, name: plainText(r.name?.display || r.id.text), answer: answerOf(r.weight?.text ?? "", r.bonus?.text ?? "") }));

// the bar without the player: its borders set the weights
export function WeightBorders({ names, weights, onDrag, onDone }: { names: string[]; weights: number[]; onDrag: (weights: number[]) => void; onDone: () => void }) {
  const from = useRef(weights);
  const all = weights.reduce((s, w) => s + w, 0);
  if (!all) return null;
  return weights.slice(0, -1).map((_, i) => {
    const place = weights.slice(0, i + 1).reduce((s, w) => s + w, 0) / all;
    return <Border key={i} place={place} label={t("Border between %1 and %2", names[i], names[i + 1])} title={t("Drag to change the weights")} onStart={() => void (from.current = weights)}
      onMove={(to) => onDrag(dragged(from.current, i, to))} onKey={(by) => onDrag(dragged(weights, i, place + by * Math.max(0.01, 1 / all)))} onDone={onDone} />;
  });
}

// the bar in which the player supports `mine`: both of its borders set its extra weight
function BonusBorders({ name, answers, mine, rank, onDrag, onDone }: { name: string; answers: Answer[]; mine: number; rank: number; onDrag: (bonus: Answer["bonus"]) => void; onDone: () => void }) {
  const parts = chances(answers, mine, rank), before = parts.slice(0, mine).reduce((s, p) => s + p, 0);
  return (["left", "right"] as const).map((side) => {
    const place = side === "left" ? before : before + parts[mine], at = (to: number) => bonusAt(answers, mine, side, to, rank);
    if (at(place) === null) return null;
    return <Border key={side} place={place} label={`${name}: ${t("Extra weight when chosen")}`} title={t("Drag to change the extra weight. All the way out means certain.")}
      onMove={(to) => onDrag(at(to)!)} onDone={onDone} onKey={(by) => {
        // (between small weights a hundredth of the bar is less than one)
        const now = answers[mine].bonus, next = at(place + by * 0.01)!, more = (side === "right") === (by > 0);
        onDrag(next === now && typeof now === "number" ? Math.max(0, now + (more ? 1 : -1)) : next);
      }} />;
  });
}

// the chances as bars, for every way the player can go; `mine`: the answer the page is about
function OutcomeBars({ rows, ranks, at, onRank, mine = -1, onWeights, onBonus, onDone }: { rows: Shown[]; ranks: Rank[]; at: number; onRank: (at: number) => void; mine?: number; onWeights?: (weights: number[]) => void; onBonus?: (answer: number, bonus: string) => void; onDone: () => void }) {
  const answers = rows.map((r) => r.answer);
  const bar = (label: string, parts: number[], key: number) => (
    <div key={key} className="outcome-case">
      <span className={cx(key === mine && key >= 0 && "outcome-mine")} title={key < 0 ? t("Only the weights count here. The bars below begin with the same weights, so they change along.")
        : t("The same weights as above, and on top the extra weight of this answer, times the rank of the agent. Dragging changes only this extra weight.")}>{label}</span>
      <div className="outcome-bar">
        {parts.map((p, i) => p > 0 && (
          <span key={i} className={cx("outcome-part", `outcome-${toneOf(rows[i].id)}`, p < 0.05 && "outcome-thin", mine >= 0 && i !== mine && "outcome-other")} style={{ flex: `${p} 1 0` }} title={`${rows[i].name}: ${shareText(p, 1)}`}>
            {p >= 0.05 && <>{p >= 0.15 && <span>{rows[i].name}</span>}<span>{shareText(p, 1)}</span></>}
          </span>
        ))}
        {key < 0 && onWeights && <WeightBorders names={rows.map((r) => r.name)} weights={answers.map((a) => a.weight)} onDrag={onWeights} onDone={onDone} />}
        {key >= 0 && onBonus && (mine < 0 || key === mine) && <BonusBorders name={rows[key].name} answers={answers} mine={key} rank={ranks[at].factor} onDrag={(b) => onBonus(key, String(b))} onDone={onDone} />}
        {parts.every((p) => !p) && <span className="form-warning">{t("Without any weight the event ends without an outcome.")}</span>}
      </div>
    </div>
  );
  return (
    <>
      <div className="outcome-case">
        <span>{t("Rank of the agent")}</span>
        <SelectField value={String(at)} ariaLabel={t("Rank of the agent")} onChange={(v) => onRank(Number(v))} options={ranks.map((r, i) => ({ value: String(i), label: `${r.name} (\u00D7${showNumber(r.factor)})` }))} />
      </div>
      {bar(t("Nobody steps in"), chances(answers, -1), -1)}
      {rows.map((r, i) => bar(t("Player supports: %1", r.name), chances(answers, i, ranks[at].factor), i))}
    </>
  );
}

// what the player's support adds: a number, or the word that settles it
function BonusInput({ text, label, onChange }: { text: string; label: string; onChange: (to: string) => void }) {
  const bonus = answerOf("", text).bonus, sure = bonus === "guaranteed";
  return (
    <>
      {!sure && <NumberField value={text === "" ? null : bonus} min={0} digits={0} step={5} placeholder={t("not set: %1", "20")} ariaLabel={label} onClear={() => onChange("")} onCommit={(n) => onChange(String(n))} />}
      <Checkbox checked={sure} label={t("Certain")} title={t("Supported by the player, this always comes out.")} onChange={(on) => onChange(on ? "guaranteed" : "80")} />
    </>
  );
}

// what is being dragged: a column and its new values; undefined: stays as it is written (a weight left out counts 100)
interface Drag { key: "weight" | "bonus"; to: (string | undefined)[] }

export function Outcomes({ section, value, onChange, id = "", dirty }: WidgetProps) {
  const field = section.fields[0], column = (key: string) => field.columns!.find((c) => c.key === key)!;
  const saved = value(field.key).rows ?? [];
  const [pending, setPending] = useState<Drag | null>(null), [adding, setAdding] = useState(false);
  const last = useRef<Drag | null>(null);  // (letting go may come before the last move is drawn)
  const drag = (d: Drag | null) => (last.current = d, setPending(d));
  const apply = (d: Drag): Row[] => saved.map((r, i) => (d.to[i] === undefined ? r : { ...r, [d.key]: textValue(d.to[i]) }));
  const rows = pending?.to.length === saved.length ? apply(pending) : saved;
  const ranks = useRanks();
  const [at, setAt] = useState(0);
  const pages = useEntities("diplomacyoption").rows;
  if (!rows.length) return <p className="form-note">{t("The game has nothing set here.")}</p>;
  const text = (r: Row, key: string) => r[key]?.text ?? "";
  const shown = shownRows(rows), names = shown.map((r) => r.name), answers = shown.map((r) => r.answer);
  const chosen = Math.min(at, ranks.length - 1), rank = ranks[chosen];
  const was = shownRows(saved).map((r) => r.answer);
  const byItself = chances(answers, -1);
  const set = (i: number, key: string, to: string) => onChange(field.key, { text: "", rows: rows.map((r, k) => (k === i ? { ...r, [key]: textValue(to) } : r)) });
  // (three events of the game share their answers' ids: the page of one then has its event before it)
  const page = (answer: string) => pages?.find((p) => p.id === `${id}/${answer}`) ?? pages?.find((p) => p.id === answer);
  return (
    <div className="outcomes">
      <p className="form-note">{t("The game draws one answer: the higher its weight, the likelier. The weights do not have to add up to 100.")}</p>
      <OutcomeBars rows={shown} ranks={ranks} at={chosen} onRank={setAt} onDone={() => {
        const now = last.current;
        if (now?.to.some((v) => v !== undefined)) onChange(field.key, { text: "", rows: apply(now) });
        drag(null);
      }}
        onWeights={(w) => drag({ key: "weight", to: w.map((v, i) => (v === was[i].weight ? undefined : String(v))) })}
        onBonus={(answer, v) => drag({ key: "bonus", to: was.map((a, i) => (i !== answer || String(a.bonus) === v ? undefined : v)) })} />
      <table className="rows-grid">
        <thead>
          <tr>
            <th>{t("Answer")}</th><th title={t(column("weight").help!)}>{t("Weight")}</th><th>{t("Chance")}</th>
            <th title={t(column("bonus").help!)}>{t("Extra weight when chosen")}</th><th>{t("Chance then")}</th>
            <th title={t(column("relation").help!)}>{t("Relation afterwards")}</th><th>{t("Costs")}</th>
          </tr>
        </thead>
        <tbody>
          {rows.map((r, i) => {
            const to = page(r.id.text);
            return (
              <tr key={r.id.text}>
                <td><div className="rows-cell"><span className={cx("outcome-dot", `outcome-${toneOf(r.id.text)}`)} />
                  {to ? <EntityLink title={r.id.text} onClick={() => openDocument(entityDoc("diplomacyoption", to.id))}>{names[i]}</EntityLink> : <span title={r.id.text}>{names[i]}</span>}</div></td>
                <td><FieldControl field={{ ...column("weight"), label: `${names[i]}: ${t("Weight")}` }} value={r.weight ?? { text: "" }} onChange={(v) => set(i, "weight", v.text)} /></td>
                <td>{shareText(byItself[i], 1)}</td>
                <td><div className="rows-cell">
                  <BonusInput text={text(r, "bonus")} label={`${names[i]}: ${t("Extra weight when chosen")}`} onChange={(v) => set(i, "bonus", v)} /></div></td>
                <td>{shareText(chances(answers, i, rank.factor)[i], 1)}</td>
                <td><FieldControl field={{ ...column("relation"), label: `${names[i]}: ${t("Relation afterwards")}` }} value={r.relation ?? { text: "" }} onChange={(v) => set(i, "relation", v.text)} /></td>
                <td className="rows-dim">{[text(r, "money") && t("%1 Cr", showNumber(Number(text(r, "money")))), text(r, "influence") && t("%1 influence", showNumber(Number(text(r, "influence"))))].filter(Boolean).join(", ")}</td>
              </tr>
            );
          })}
        </tbody>
      </table>
      <div><Button icon={Glyph.Add} variant="quiet" data-new-answer disabled={rows.length >= 3 || dirty(field.key)} onClick={() => setAdding(true)}
        title={rows.length >= 3 ? t("An event has at most three answers: the game's menu has no place for more.") : dirty(field.key) ? t("Save your changes first.") : undefined}>{t("New answer")}</Button></div>
      {adding && <NewAnswerDialog event={id} onClose={() => setAdding(false)} />}
    </div>
  );
}

// The page of one answer: its weight says little by itself, so what it makes of the chances stands below it. The others are
// taken as the event's page has them, unsaved edits included
export function OutcomeFields(props: WidgetProps) {
  const { section, value, game, dirty, onChange, id = "" } = props;
  const of = value("event").text, doc = entityDoc("diplomacyevent", of);
  const generation = useGeneration(), draft = useDraft(doc), ranks = useRanks();
  const [event, setEvent] = useState<Entity | null>(null);
  const [at, setAt] = useState(0);
  const [pending, setPending] = useState<string | null>(null), last = useRef<string | null>(null);  // the extra weight being dragged
  const drag = (v: string | null) => (last.current = v, setPending(v));
  useEffect(() => {
    if (!of) return setEvent(null);
    let live = true;
    request<Entity | null>("entity.get", { kind: "diplomacyevent", id: of, lang: gameLanguage() }).then((e) => live && setEvent(e), (e: Error) => live && fail(e));
    return () => void (live = false);
  }, [of, generation]);
  const rows = event?.summary.id === of ? currentValue(event, draft, "answers").rows ?? [] : [];
  const mine = rows.findIndex((r) => id === r.id.text || id === `${of}/${r.id.text}`);
  const shown = shownRows(rows.map((r, i) => (i === mine ? { ...r, name: value("name"), weight: value("weight"), bonus: pending === null ? value("bonus") : textValue(pending) } : r)));
  return (
    <>
      {section.fields.map((f) => (
        <FieldRow key={f.key} own field={f} value={value(f.key)} game={game(f.key)} dirty={dirty(f.key)} onChange={(v) => onChange(f.key, v)}
          control={f.key === "bonus" ? <BonusInput text={value(f.key).text} label={t(f.label)} onChange={(v) => onChange(f.key, textValue(v))} /> : undefined} />
      ))}
      {mine >= 0 && (
        <div className="outcomes outcomes-below" data-outcomes>
          <p className="form-note">{t("The game draws one answer: the higher its weight, the likelier. The weights do not have to add up to 100.")}</p>
          <OutcomeBars rows={shown} ranks={ranks} at={Math.min(at, ranks.length - 1)} onRank={setAt} mine={mine} onBonus={(_, v) => drag(v)} onDone={() => {
            if (last.current !== null && last.current !== String(answerOf("", value("bonus").text).bonus)) onChange("bonus", textValue(last.current));
            drag(null);
          }} />
          <div><Button variant="quiet" onClick={() => openDocument(doc)}>{t("See all answers")}</Button></div>
        </div>
      )}
    </>
  );
}
