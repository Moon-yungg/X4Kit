// The special editors of a section: prices, recipes, who sells it, how factions stand to each other. Each gets the
// section's fields with their values and hands back whole new values; EntityDocument keeps drafts and undo.
import { Fragment, lazy, Suspense, useId, useRef, useState, type ComponentType } from "react";
import { request } from "../bridge";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, cx, EntityLink, IconButton, NumberField, Picker, Skeleton, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { FieldControl, FieldLabel, FieldRow, numberText, showNumber, unitOf } from "./fields";
import { shareText } from "../ui/numbers";
import { Planets } from "./Planets";
import { OutcomeFields, Outcomes } from "./EventOutcomes";
import { fromPoints, toPoints } from "./loadout";
import { ColourInput } from "./ColourInput";
import { OwnColour } from "./OwnThings";
import { channels, freeColour, namedColour, ownColour } from "./colour";
import { pageOf, sameValue, textValue, twinsLeft, useSummary, type Entity, type Field, type Row, type Section, type Value } from "./model";
import { PaintPattern } from "./paint";
import { RangeWidget } from "./RangeWidget";
import { ShotWidget } from "./ShotWidget";
import { TaskSettings } from "./tasks";
import { sectorOf } from "./sectorOf";

export interface WidgetProps {
  section: Section;
  value: (key: string) => Value;
  game: (key: string) => Value | undefined;  // undefined: the mod adds this entity
  dirty: (key: string) => boolean;
  onChange: (key: string, value: Value) => void;
  onChanges: (fields: Record<string, Value>, join?: boolean) => void;  // several fields, one undo step; join: the last one
  saved?: (key: string) => Value;  // as the mod has it, without the unsaved edits
  labelOf?: (key: string) => string;  // of any field of the entity
  sameShot?: Entity["sameShot"];
  id?: string;  // of the entity
  group?: string;  // the entity's group: some choices are for one only
}

const num = (v: Value | undefined) => Number(v?.text) || 0;
// as the game counts it: what is not there has a value of its own for some fields
const effective = (f: Field, v: Value | undefined) => (v?.text ? num(v) : Number(f.fallback) || 0);

function RowsField({ field, titled, value, group, onChange }: WidgetProps & { field: Field; titled: boolean }) {
  return (
    <>
      {titled && <h4 className="rows-title">{t(field.label)}</h4>}
      {field.help && <p className="form-note rows-note">{t(field.help)}</p>}
      <RowsGrid field={field} group={group} rows={value(field.key).rows ?? []} onChange={(rows) => onChange(field.key, { text: "", rows })} />
    </>
  );
}

export function PlainFields(props: WidgetProps) {
  const { section, value, game, dirty, onChange } = props;
  return (
    <>
      {section.fields.map((f) => (
        <Fragment key={f.key}>
          {f.type === "rows" ? <RowsField {...props} field={f} titled={section.fields.length > 1} /> : <FieldRow own field={f} value={value(f.key)} game={game(f.key)} dirty={dirty(f.key)} onChange={(v) => onChange(f.key, v)} />}
          {f.twins && <Twins field={f} {...props} />}
        </Fragment>
      ))}
    </>
  );
}

// a colour of the game's list: red, green and blue as one
function ColourFields(p: WidgetProps) {
  const keys = ["r", "g", "b"];
  const hex = (value: (k: string) => Value | undefined) => ownColour((k) => value(k.slice(-1)));
  const now = hex(p.value) ?? "#000000", was = hex(p.game);
  const changed = was !== null && was !== now;
  return (
    <>
      <div className={cx("form-row", changed && "form-row-changed", keys.some(p.dirty) && "form-row-dirty")} data-field="rgb">
        <FieldLabel field={p.section.fields[0]} label={t("Colour")} />
        <div className="form-control form-control-field">
          <div className="form-box">
            <ColourInput value={now} label={t("Choose any colour")} onCommit={(to) => {
              const free = freeColour(to);
              if (to !== now) p.onChanges(Object.fromEntries(keys.map((k) => [k, free[`color_${k}`]])));
            }} />
            <span>{now}</span>
          </div>
          <div className="form-slot" />
          {changed && (
            <div className="form-changed">
              <span className="form-was">{t("Original: %1", was)}</span>
              <span className="entity-swatch" style={{ width: 14, height: 14, background: was }} />
              <IconButton icon={Glyph.Reset} label={t("Back to the original: %1", was)} onClick={() => p.onChanges(Object.fromEntries(keys.map((k) => [k, p.game(k)!])))} />
            </div>
          )}
        </div>
      </div>
      <PlainFields {...{ ...p, section: { ...p.section, fields: p.section.fields.filter((f) => !keys.includes(f.key)) } }} />
      <p className="form-note">{t("Everything that uses this colour changes with it. To give one faction another colour, change it at the faction or duplicate this one.")}</p>
    </>
  );
}

// the colour as a name of the game's list, or any colour of one's own
function FactionLook(p: WidgetProps) {
  const [picking, setPicking] = useState(false);
  const field = p.section.fields.find((f) => f.key === "color")!;
  const now = p.value("color"), before = p.game("color"), own = ownColour(p.value), named = useSummary("factioncolor", now.text)?.icon, was = useSummary("factioncolor", before?.text)?.icon;
  const shown = own ?? named ?? "#000000";
  const changed = before !== undefined && ["color", ...channels].some((k) => p.value(k).text !== (p.game(k)?.text ?? ""));
  const rest = { ...p, section: { ...p.section, fields: p.section.fields.filter((f) => f.key !== "color" && !(channels as readonly string[]).includes(f.key)) } };
  const gameName = ownColour(p.game) ?? (before?.display || before?.text || "");
  return (
    <>
      <PlainFields {...rest} />
      <div className={cx("form-row", changed && "form-row-changed", ["color", ...channels].some(p.dirty) && "form-row-dirty")} data-field="color">
        <FieldLabel field={field} />
        <div className="form-control form-control-field">
          <div className="form-box">
            <ColourInput value={shown} label={t("Choose any colour")} onCommit={(hex) => hex !== shown && p.onChanges(freeColour(hex))} />
            <ValueButton className="ref-value" onClick={() => setPicking(true)}><span>{own ? t("Own colour %1", own) : now.display || now.text || t("none")}</span></ValueButton>
          </div>
          <div className="form-slot" />
          {changed && (
            <div className="form-changed">
              <span className="form-was">{t("Original: %1", gameName)}</span>
              <span className="entity-swatch" style={{ width: 14, height: 14, background: ownColour(p.game) ?? was }} />
              <IconButton icon={Glyph.Reset} label={t("Back to the original: %1", gameName)} onClick={() => p.onChanges(Object.fromEntries(["color", ...channels].map((k) => [k, p.game(k) ?? textValue("")])))} />
            </div>
          )}
        </div>
      </div>
      {picking && <EntityPicker kind="factioncolor" current={now.text} size={220} own={{ label: t("Own colour\u2026"), form: <OwnColour now={shown} onTake={(hex) => (setPicking(false), p.onChanges(freeColour(hex)))} /> }} onCancel={() => setPicking(false)} onPick={(id, name) => (setPicking(false), p.onChanges(namedColour(id, name)))} />}
    </>
  );
}
// a job's faction is usually also whose ships fly and who owns them: what still holds the old value may follow
function Twins({ field, value, saved, dirty, labelOf, onChanges }: WidgetProps & { field: Field }) {
  const now = value(field.key), old = saved?.(field.key);
  if (!old?.text || !dirty(field.key) || !now.text) return null;
  const left = twinsLeft(field.twins ?? [], old.text, now.text, (k) => value(k).text);
  if (!left.length) return null;
  return (
    <p className="form-note twins">
      {t("Still %1: %2.", old.display || old.text, left.map((k) => t(labelOf?.(k) ?? k)).join(", "))}{" "}
      <Button variant="quiet" onClick={() => onChanges(Object.fromEntries(left.map((k) => [k, now])), true)}>{t("Change along")}</Button>
    </p>
  );
}

function PriceWidget(props: WidgetProps) {
  const { section, value, game, onChanges } = props;
  const [min, avg, max] = section.fields.map((f) => effective(f, value(f.key)));
  const at = max > min ? Math.min(100, Math.max(0, ((avg - min) / (max - min)) * 100)) : 50;
  const valid = min <= avg && avg <= max;
  const scale = (factor: number) => onChanges(Object.fromEntries(section.fields.map((f) => [f.key, textValue(numberText(Math.round(effective(f, value(f.key)) * factor)))])));
  const gameAvg = num(game(section.fields[1].key));
  return (
    <>
      <div className={cx("price", !valid && "price-invalid")}>
        <div className="price-ends">
          <span>{showNumber(min)}</span>
          <span className="price-average">{t("%1 Cr", showNumber(avg))}</span>
          <span>{showNumber(max)}</span>
        </div>
        <div className="price-track">
          <span className="price-mark" style={{ left: `${at}%` }} />
          {gameAvg > 0 && gameAvg !== avg && max > min && gameAvg >= min && gameAvg <= max && (
            <span className="price-mark price-mark-game" style={{ left: `${((gameAvg - min) / (max - min)) * 100}%` }} title={t("Original: %1", showNumber(gameAvg))} />
          )}
        </div>
        {!valid && <div className="form-warning">{t("The average price has to lie between the minimum and the maximum.")}</div>}
        <div className="price-actions">
          <span>{t("All three prices")}</span>
          {[-25, -10, 10, 25].map((p) => (
            <Button key={p} variant="quiet" onClick={() => scale(1 + p / 100)}>{`${p > 0 ? "+" : "\u2212"}${Math.abs(p)} %`}</Button>
          ))}
        </div>
      </div>
      <PlainFields {...props} />
    </>
  );
}

function RecipesWidget({ section, value, onChange }: WidgetProps) {
  const field = section.fields[0];
  const columns = Object.fromEntries((field.columns ?? []).map((c) => [c.key, c]));
  const amount = columns.ingredients?.columns?.[1];
  const [adding, setAdding] = useState<number | null>(null);
  const [choosing, setChoosing] = useState(false);
  const goods = columns.ingredients?.columns?.[0]?.ref ?? "ware";  // inventory items are made from items
  const methods = columns.method?.choices ?? [];
  const recipes = value(field.key).rows ?? [];
  const update = (index: number, cells: Partial<Row>) =>
    onChange(field.key, { text: "", rows: recipes.map((r, i) => (i === index ? ({ ...r, ...cells } as Row) : r)) });
  const left = methods.filter((m) => !recipes.some((r) => r.method.text === m.value));
  const add = (method: string) => onChange(field.key, { text: "", rows: [...recipes, { method: textValue(method), time: textValue("60"), amount: textValue("1"),
    ingredients: { text: "", rows: goods === "ware" ? [{ ware: textValue("energycells"), amount: textValue("10") }] : [] } }] });
  if (!recipes.length)
    return (
      <div className="empty-part">
        {t("This cannot be produced.")}{" "}
        <Button icon={Glyph.Add} onClick={() => add("default")}>{t("Add a recipe")}</Button>
      </div>
    );
  return (
    <div className="recipes">
      {recipes.map((r, i) => {
        const parts = r.ingredients?.rows ?? [];
        const setParts = (rows: Row[]) => update(i, { ingredients: { text: "", rows } });
        const time = columns.time ? effective(columns.time, r.time) : 0, out = columns.amount ? effective(columns.amount, r.amount) : 0;
        return (
          <div key={r.method.text + i} className="recipe">
            <div className="recipe-head">
              <span className="recipe-title">{r.name?.display || t(methods.find((m) => m.value === r.method.text)?.label ?? r.method.text)}</span>
              {time > 0 && <span className="recipe-rate">{t("%1 per hour", showNumber(Math.round((out * 3600) / time)))}</span>}
              <IconButton icon={Glyph.Delete} label={t("Remove this recipe")} onClick={() => onChange(field.key, { text: "", rows: recipes.filter((_, x) => x !== i) })} />
            </div>
            {/* what goes in, what comes out: two halves on the edges of the cards above, with the page's own field rows */}
            <div className="recipe-flow">
              <div role="list" aria-label={t("Ingredients")}>
                {parts.map((p, n) => {
                  const name = p.ware.display || p.ware.text;
                  return (
                    <div key={p.ware.text} className="form-row" role="listitem">
                      <span className="form-label recipe-ware">
                        <EntityIcon kind={goods} id={p.ware.text} />
                        <EntityLink onClick={() => openDocument(entityDoc(goods, p.ware.text))}>{name}</EntityLink>
                      </span>
                      <div className="form-control form-control-field">
                        <div className="form-box">
                          <NumberField value={num(p.amount)} min={amount?.min} digits={0} step={1} ariaLabel={t("Amount of %1", name)}
                            onCommit={(v) => setParts(parts.map((x, k) => (k === n ? { ...x, amount: textValue(numberText(v)) } : x)))} />
                        </div>
                        <div className="form-slot">
                          <IconButton icon={Glyph.Cancel} label={t("Remove %1", name)} onClick={() => setParts(parts.filter((_, k) => k !== n))} />
                        </div>
                      </div>
                    </div>
                  );
                })}
                <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(i)}>{t("Add ingredient")}</Button>
              </div>
              <div>
                {columns.amount && <FieldRow field={columns.amount} value={r.amount ?? { text: "" }} dirty={false} onChange={(v) => update(i, { amount: v })} />}
                {columns.time && <FieldRow field={columns.time} value={r.time ?? { text: "" }} dirty={false} onChange={(v) => update(i, { time: v })} />}
                {columns.workforce && <FieldRow field={columns.workforce} value={r.workforce ?? { text: "" }} dirty={false} onChange={(v) => update(i, { workforce: v })} />}
                {columns.tags && <FieldRow field={columns.tags} value={r.tags ?? { text: "" }} dirty={false} onChange={(v) => update(i, { tags: v })} />}
              </div>
            </div>
            {adding === i && (
              <EntityPicker kind={goods} exclude={parts.map((p) => p.ware.text)} forField={t(field.label)} onCancel={() => setAdding(null)}
                onPick={(id, name) => {
                  setAdding(null);
                  setParts([...parts, { ware: textValue(id, name), amount: textValue("10") }]);
                }} />
            )}
          </div>
        );
      })}
      {left.length > 0 && <Button variant="quiet" icon={Glyph.Add} onClick={() => setChoosing(true)}>{t("Add a recipe")}</Button>}
      {choosing && (
        <Picker title={t("Choose: %1", t(columns.method.label))} placeholder={t("Search by name")} entries={left.map((m) => ({ key: m.value, label: t(m.label), hint: m.value }))}
          onCancel={() => setChoosing(false)}
          onPick={(method) => {
            setChoosing(false);
            add(method);
          }} />
      )}
    </div>
  );
}

function OwnersWidget({ section, value, onChange }: WidgetProps) {
  const field = section.fields[0];
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  return (
    <div className="chips chips-large">
      {rows.map((r) => (
        <span key={r.faction.text} className="chip chip-entity">
          <EntityIcon kind="faction" id={r.faction.text} />
          <EntityLink onClick={() => openDocument(entityDoc("faction", r.faction.text))}>{r.faction.display || r.faction.text}</EntityLink>
          <button type="button" aria-label={t("Remove %1", r.faction.display || r.faction.text)} onClick={() => set(rows.filter((x) => x !== r))}>
            <span className="ui-glyph">{glyph(Glyph.Cancel)}</span>
          </button>
        </span>
      ))}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add faction")}</Button>
      {adding && (
        <EntityPicker kind="faction" exclude={rows.map((r) => r.faction.text)} forField={t(section.fields[0].label)} onCancel={() => setAdding(false)}
          onPick={(id, name) => {
            setAdding(false);
            set([...rows, { faction: textValue(id, name) }]);
          }} />
      )}
    </div>
  );
}

export const standing = (r: number) => (r <= -0.1 ? "At war" : r < -0.01 ? "Hostile" : r < 0.01 ? "Neutral" : r < 0.1 ? "Friendly" : "Allied");

function RelationsWidget({ section, value, game, onChange, onChanges }: WidgetProps) {
  const field = section.fields[0];
  const drag = useRef<"" | "begun" | "on">("");  // one pull of a slider is one undo step, however many values it passes
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const before = new Map((game(field.key)?.rows ?? []).map((r) => [r.faction.text, r]));
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const names = rows.map((r) => r.faction.display || r.faction.text);
  const sorted = [...rows].sort((a, b) => (a.faction.display ?? a.faction.text).localeCompare(b.faction.display ?? b.faction.text));
  return (
    <div className="relations">
      {sorted.map((r) => {
        const v = num(r.relation), n = toPoints(v), plain = r.faction.display || r.faction.text;
        const name = names.indexOf(plain) === names.lastIndexOf(plain) ? plain : `${plain} (${r.faction.text})`;  // two are called "Criminals"
        const change = (to: number) => {
          onChanges({ [field.key]: { text: "", rows: rows.map((x) => (x === r ? { ...x, relation: textValue(fromPoints(to)) } : x)) } }, drag.current === "on");
          if (drag.current) drag.current = "on";
        };
        const old = before.get(r.faction.text);
        return (
          <div key={r.faction.text} className={cx("relation", (!old || !sameValue(old.relation, r.relation)) && "relation-changed")}>
            <EntityIcon kind="faction" id={r.faction.text} />
            <EntityLink title={r.faction.text} onClick={() => openDocument(entityDoc("faction", r.faction.text))}>{name}</EntityLink>
            <input type="range" min={-30} max={30} step={1} value={n} aria-label={t("Relation to %1", name)} className={n < 0 ? "relation-bad" : n > 0 ? "relation-good" : undefined}
              onPointerDown={() => (drag.current = "begun")} onPointerUp={() => (drag.current = "")} onPointerCancel={() => (drag.current = "")} onChange={(e) => change(Number(e.target.value))} />
            <NumberField value={n} min={-30} max={30} digits={0} step={1} ariaLabel={t("Relation to %1", name)} onCommit={change} />
            <span className="relation-word" title={t(standing(v))}>{t(standing(v))}</span>
            <IconButton icon={Glyph.Cancel} label={t("Remove %1", name)} onClick={() => set(rows.filter((x) => x !== r))} />
          </div>
        );
      })}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add relation")}</Button>
      {adding && (
        <EntityPicker kind="faction" exclude={rows.map((r) => r.faction.text)} forField={t(section.fields[0].label)} onCancel={() => setAdding(false)}
          onPick={(id, name) => {
            setAdding(false);
            set([...rows, { faction: textValue(id, name), relation: textValue("0") }]);
          }} />
      )}
    </div>
  );
}

// repeated values without a special editor: a small grid. The first column says what a row is about: an entity is
// added by picking it, a plain word by typing it. A first column that is a list itself (tags) is edited like the others;
// adding such a row picks its first entity, and one whose lists are emptied is gone after saving (set_rows in entity.cpp).
export function RowsWidget({ section, value, onChange, group }: WidgetProps) {
  return (
    <>
      {section.fields.map((field) => (
        <Fragment key={field.key}>
          {field.help && <p className="form-note rows-note">{t(field.help)}</p>}
          <RowsGrid field={field} group={group} rows={value(field.key).rows ?? []} onChange={(rows) => onChange(field.key, { text: "", rows })} />
        </Fragment>
      ))}
    </>
  );
}

// what a row is about, with the way to its page where it has one (a box floating in space has none)
function RowEntity({ kind, value }: { kind: string; value: Value }) {
  const row = useSummary(kind, value.text), page = pageOf(kind, row, value.text), name = value.display || value.text;
  return (
    <>
      <EntityIcon kind={kind} id={value.text} />
      {page ? <EntityLink title={value.text} onClick={() => openDocument(entityDoc(page.kind, page.id))}>{name}</EntityLink> : <span title={value.text}>{name}</span>}
    </>
  );
}

function RowsGrid({ field, group, rows, onChange }: { field: Field; group?: string; rows: Row[]; onChange: (rows: Row[]) => void }) {
  const [picking, setPicking] = useState(false);
  const all = field.columns ?? [];
  // rows within a row stand below it; one with more values than a line holds is a form of its own
  const columns = all.filter((c) => c.type !== "rows"), inner = all.filter((c) => c.type === "rows");
  const cards = columns.length > 7;
  const first = columns[0];
  const lists = first?.type === "tags";
  const put = (i: number, key: string, v: Value) => onChange(rows.map((y, k) => (k === i ? { ...y, [key]: v } : y)));
  const within = (r: Row, i: number) => inner.map((c) => (
    <div key={c.key} className="rows-inner">
      <span className="rows-title" title={c.help && t(c.help)}>{t(c.label)}</span>
      <RowsGrid field={c} group={group} rows={r[c.key]?.rows ?? []} onChange={(next) => put(i, c.key, { text: "", rows: next })} />
    </div>
  ));
  const taken = new Set(field.repeats ? [] : rows.map((r) => r[first?.key]?.text ?? ""));
  const left = first?.type === "choice" ? (first.choices ?? []).filter((c) => (!c.group || c.group === group) && !taken.has(c.value)) : [];
  const weight = (r: Row, key: string) => Number(r[key]?.text || 1);  // (a row without one counts once)
  // (a key that may repeat gets its row filled in: rows of one ware differ in the rest)
  const usual = field.repeats ? Object.fromEntries(columns.filter((c) => c.fallback).map((c) => [c.key, textValue(c.fallback!)])) : {};
  const add = (v: Value) => onChange([...rows, { ...usual, [first.key]: v }]);
  return (
    <div className="rows">
      {cards && rows.map((r, i) => (
        <div key={i} className="rows-card">
          <div className="rows-card-fields">
            {columns.map((c) => <FieldRow key={c.key} field={c} value={r[c.key] ?? { text: "" }} dirty={false} onChange={(v) => put(i, c.key, v)} />)}
          </div>
          {within(r, i)}
          {!field.fixedRows && <Button variant="quiet" icon={Glyph.Delete} onClick={() => onChange(rows.filter((_, k) => k !== i))}>{t("Remove")}</Button>}
        </div>
      ))}
      {!cards && rows.length > 0 && (
        <table className={cx("rows-grid", lists && (first.ref || columns.length < 4) && "rows-grid-lists")}>
          <thead>
            <tr>{columns.map((c) => <th key={c.key} title={c.help && t(c.help)}>{t(c.label)}</th>)}<th className="rows-remove" /></tr>
          </thead>
          <tbody>
            {rows.map((r, i) => (
              <Fragment key={i}><tr>
                {columns.map((c, n) => {
                  const v = r[c.key] ?? { text: "" };
                  return (
                    <td key={c.key}>
                      <div className="rows-cell">
                        {(n === 0 && !lists && !(field.fixedRows && !c.readonly && c.type === "number")) || c.type === "name"
                          ? c.type === "ref" && c.ref && v.text
                            ? <RowEntity kind={c.ref} value={v} />
                            : <span className="rows-text" title={c.choices ? v.text : v.display}>{t(c.choices?.find((x) => x.value === v.text)?.label ?? "") || v.display || v.text || "\u2013"}</span>
                          : <FieldControl field={c} value={v} onChange={(x) => onChange(rows.map((y, k) => (k === i ? { ...y, [c.key]: x } : y)))} />}
                        {(n > 0 || v.text) && unitOf(c) && <span className="form-unit">{unitOf(c)}</span>}
                        {c.share && <span className="rows-share" title={t("Its share of all entries of this list")}>{shareText(weight(r, c.key), rows.reduce((sum, x) => sum + weight(x, c.key), 0))}</span>}
                      </div>
                    </td>
                  );
                })}
                <td className="rows-remove">{!field.fixedRows && <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => onChange(rows.filter((_, k) => k !== i))} />}</td>
              </tr>{inner.length > 0 && <tr className="rows-below"><td colSpan={columns.length + 1}>{within(r, i)}</td></tr>}</Fragment>
            ))}
          </tbody>
        </table>
      )}
      {field.fixedRows ? null : (first?.type === "ref" || lists) && first.ref
        ? <Button variant="quiet" icon={Glyph.Add} onClick={() => setPicking(true)}>{lists ? t("Add row") : t("Add")}</Button>
        : lists ? <Button variant="quiet" icon={Glyph.Add} onClick={() => onChange([...rows, { ...usual }])}>{t("Add row")}</Button>
        : left.length ? <Button variant="quiet" icon={Glyph.Add} onClick={() => setPicking(true)}>{t("Add")}</Button>
        : first?.type === "integer" || first?.type === "number" ? <div className="rows-add"><AddWord label={t(first.label)} onAdd={(word) => add(textValue(word))}
          fits={(word) => (first.type === "integer" ? /^\d+$/ : /^\d+(\.\d+)?$/).test(word) && Number(word) >= (first.min ?? 0) && Number(word) <= (first.max ?? Infinity) && !taken.has(String(Number(word)))} /></div>
        : first?.type === "text" ? <div className="rows-add"><AddWord label={t(first.label)} offered={first.choices?.filter((c) => c.value)} onAdd={(word) => add(textValue(word))} /></div>
        : !rows.length && <p className="form-note rows-note">{t("The game has nothing set here.")}</p>}
      {picking && left.length > 0 && (
        <Picker title={t("Choose: %1", t(first.label))} placeholder={t("Search by name")} entries={left.map((c) => ({ key: c.value, label: t(c.label), hint: c.value }))}
          onCancel={() => setPicking(false)}
          onPick={(id) => {
            setPicking(false);
            add(textValue(id));
          }} />
      )}
      {picking && first.ref && (
        <EntityPicker kind={first.ref} exclude={lists || field.repeats ? [] : rows.map((r) => r[first.key]?.text ?? "")} forField={t(field.label)} onCancel={() => setPicking(false)}
          onPick={(id, name) => {
            setPicking(false);
            add(lists ? textValue(id) : textValue(id, name));
          }} />
      )}
    </div>
  );
}

function AddWord({ label, onAdd, fits = Boolean, offered }: { label: string; onAdd: (word: string) => void; fits?: (word: string) => boolean; offered?: Field["choices"] }) {
  const [text, setText] = useState("");
  const list = useId();
  const word = text.trim();
  const add = () => {
    if (!fits(word)) return;
    onAdd(word);
    setText("");
  };
  return (
    <>
      <input className="chip-input" value={text} placeholder={label} aria-label={label} list={offered?.length ? list : undefined} onChange={(e) => setText(e.target.value)} onKeyDown={(e) => e.key === "Enter" && add()} />
      {!!offered?.length && <datalist id={list}>{offered.map((c) => <option key={c.value} value={c.value}>{t(c.label)}</option>)}</datalist>}
      <Button variant="quiet" icon={Glyph.Add} disabled={!fits(word)} onClick={add}>{t("Add")}</Button>
    </>
  );
}

// where a job or a station belongs: the place is picked by the sector's name, its class goes with it
function PlaceWidget(props: WidgetProps) {
  const { section, value, onChanges } = props;
  const [picking, setPicking] = useState(false);
  const place = value("location_macro"), area = value("location_class");
  const areas = section.fields.find((f) => f.key === "location_class")?.choices ?? [];
  const name = areas.find((c) => c.value === area.text)?.label;
  const everywhere = areas.some((c) => c.value === "galaxy");
  const set = (cls: string, macro: Value) => onChanges({ location_class: textValue(cls), location_macro: macro });
  // the galaxy most game starts use: a mod may bring its own instead of the game's
  const setGalaxy = () => request<{ galaxy: string }>("map.members", { galaxy: "" }).then((m) => m.galaxy, () => "xu_ep2_universe_macro").then((macro) => set("galaxy", textValue(macro)));
  return (
    <>
      <div className="form-row" data-field="location_macro">
        <FieldLabel field={section.fields.find((f) => f.key === "location_macro")} label={t("Place")} />
        <div className="form-control place">
          <ValueButton aria-label={t("Place")} onClick={() => setPicking(true)}>
            {area.text === "galaxy" ? t("Whole galaxy") : place.display || place.text || t("not set")}
          </ValueButton>
          {name && area.text !== "galaxy" && <span className="form-unit" title={place.text}>{t(name)}</span>}
          {place.display && <IconButton icon={Glyph.Open} label={t("Open %1", place.display)} onClick={() => openDocument(entityDoc("sector", sectorOf(place.text)))} />}
          {everywhere && area.text !== "galaxy" && <Button variant="quiet" onClick={() => void setGalaxy()}>{t("Whole galaxy")}</Button>}
        </div>
      </div>
      {picking && (
        <EntityPicker kind="sector" onCancel={() => setPicking(false)}
          onPick={(id, label) => {
            setPicking(false);
            set("sector", textValue(id, label));
          }} />
      )}
      <PlainFields {...props} section={{ ...section, fields: section.fields.filter((f) => !f.key.startsWith("location_class") && f.key !== "location_macro") }} />
    </>
  );
}

// (three.js comes with it)
const StationDesigner = lazy(() => import("../stations/StationDesigner"));
const StationWidget = (props: WidgetProps) => <Suspense fallback={<Skeleton />}><StationDesigner {...props} /></Suspense>;

export const widgets: Record<string, ComponentType<WidgetProps>> = {
  station: StationWidget,
  price: PriceWidget,
  recipes: RecipesWidget,
  owners: OwnersWidget,
  relations: RelationsWidget,
  licences: RowsWidget,
  rows: RowsWidget,
  place: PlaceWidget,
  taskparams: TaskSettings,
  stats: PlainFields,
  range: RangeWidget,
  shot: ShotWidget,
  factionlook: FactionLook,
  colour: ColourFields,
  outcomes: Outcomes,
  planets: Planets,
  outcome: OutcomeFields,
  paintpattern: PaintPattern,
};
