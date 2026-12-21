// The special editors of a section: prices, recipes, who sells it, how factions stand to each other. Each gets the
// section's fields with their values and hands back whole new values; EntityDocument keeps drafts and undo.
import { Fragment, useState, type ComponentType } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, cx, EntityLink, IconButton, NumberField, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { FieldControl, FieldRow, NumberInput, numberText, showNumber } from "./fields";
import { sameValue, textValue, twinsLeft, type Field, type Row, type Section, type Value } from "./model";
import { TaskSettings } from "./tasks";

export interface WidgetProps {
  section: Section;
  value: (key: string) => Value;
  game: (key: string) => Value | undefined;  // undefined: the mod adds this entity
  dirty: (key: string) => boolean;
  onChange: (key: string, value: Value) => void;
  onChanges: (fields: Record<string, Value>, join?: boolean) => void;  // several fields, one undo step; join: the last one
  saved?: (key: string) => Value;  // as the mod has it, without the unsaved edits
  labelOf?: (key: string) => string;  // of any field of the entity
}

const num = (v: Value | undefined) => Number(v?.text) || 0;

export function PlainFields(props: WidgetProps) {
  const { section, value, game, dirty, onChange } = props;
  return (
    <>
      {section.fields.map((f) => (
        <Fragment key={f.key}>
          <FieldRow field={f} value={value(f.key)} game={game(f.key)} dirty={dirty(f.key)} onChange={(v) => onChange(f.key, v)} />
          {f.twins && <Twins field={f} {...props} />}
        </Fragment>
      ))}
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
  const { section, value, game, onChange } = props;
  const [min, avg, max] = section.fields.map((f) => num(value(f.key)));
  const at = max > min ? Math.min(100, Math.max(0, ((avg - min) / (max - min)) * 100)) : 50;
  const valid = min <= avg && avg <= max;
  const scale = (factor: number) => section.fields.forEach((f) => onChange(f.key, textValue(numberText(Math.round(num(value(f.key)) * factor)))));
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
            <span className="price-mark price-mark-game" style={{ left: `${((gameAvg - min) / (max - min)) * 100}%` }} title={t("In the game: %1", showNumber(gameAvg))} />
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

// a numeric cell of a row, with its unit
function Cell({ field, row, onChange }: { field: Field; row: Row; onChange: (v: Value) => void }) {
  return (
    <label className="cell">
      <span>{t(field.label)}</span>
      <NumberInput field={field} value={row[field.key] ?? { text: "" }} onChange={onChange} />
      {field.unit && <span className="form-unit">{t(field.unit)}</span>}
    </label>
  );
}

const methods: Record<string, string> = { default: "Standard", recycling: "Recycling", teladi: "Teladi", terran: "Terran", closedloop: "Closed loop", research: "Research" };

function RecipesWidget({ section, value, onChange }: WidgetProps) {
  const field = section.fields[0];
  const columns = Object.fromEntries((field.columns ?? []).map((c) => [c.key, c]));
  const amount = columns.ingredients?.columns?.[1];
  const [adding, setAdding] = useState<number | null>(null);
  const recipes = value(field.key).rows ?? [];
  const update = (index: number, cells: Partial<Row>) =>
    onChange(field.key, { text: "", rows: recipes.map((r, i) => (i === index ? ({ ...r, ...cells } as Row) : r)) });
  if (!recipes.length)
    return (
      <div className="empty-part">
        {t("This cannot be produced.")}{" "}
        <Button icon={Glyph.Add} onClick={() => onChange(field.key, { text: "", rows: [{ method: textValue("default"), time: textValue("60"), amount: textValue("1"), ingredients: { text: "", rows: [{ ware: textValue("energycells"), amount: textValue("10") }] } }] })}>
          {t("Add a recipe")}
        </Button>
      </div>
    );
  return (
    <div className="recipes">
      {recipes.map((r, i) => {
        const parts = r.ingredients?.rows ?? [];
        const setParts = (rows: Row[]) => update(i, { ingredients: { text: "", rows } });
        const time = num(r.time), out = num(r.amount);
        return (
          <div key={r.method.text + i} className="recipe">
            <div className="recipe-head">
              <span className="recipe-title">{r.name?.display || t(methods[r.method.text] ?? r.method.text)}</span>
              {time > 0 && <span className="recipe-rate">{t("%1 per hour", showNumber(Math.round((out * 3600) / time)))}</span>}
              <IconButton icon={Glyph.Delete} label={t("Remove this recipe")} onClick={() => onChange(field.key, { text: "", rows: recipes.filter((_, x) => x !== i) })} />
            </div>
            <div className="recipe-flow">
              <div className="ingredients" role="list">
                {parts.map((p, n) => (
                  <div key={p.ware.text} className="ingredient" role="listitem">
                    <EntityIcon kind="ware" id={p.ware.text} />
                    <EntityLink onClick={() => openDocument(entityDoc("ware", p.ware.text))}>{p.ware.display || p.ware.text}</EntityLink>
                    <NumberField value={num(p.amount)} min={amount?.min} digits={0} step={1} ariaLabel={t("Amount of %1", p.ware.display || p.ware.text)}
                      onCommit={(v) => setParts(parts.map((x, k) => (k === n ? { ...x, amount: textValue(numberText(v)) } : x)))} />
                    <IconButton icon={Glyph.Cancel} label={t("Remove %1", p.ware.display || p.ware.text)} onClick={() => setParts(parts.filter((_, k) => k !== n))} />
                  </div>
                ))}
                <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(i)}>{t("Add ingredient")}</Button>
              </div>
              <span className="ui-glyph recipe-arrow" aria-hidden="true">{glyph(Glyph.Forward)}</span>
              <div className="recipe-out">
                {columns.amount && <Cell field={columns.amount} row={r} onChange={(v) => update(i, { amount: v })} />}
                {columns.time && <Cell field={columns.time} row={r} onChange={(v) => update(i, { time: v })} />}
              </div>
            </div>
            {adding === i && (
              <EntityPicker kind="ware" exclude={parts.map((p) => p.ware.text)} onCancel={() => setAdding(null)}
                onPick={(id, name) => {
                  setAdding(null);
                  setParts([...parts, { ware: textValue(id, name), amount: textValue("10") }]);
                }} />
            )}
          </div>
        );
      })}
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
        <EntityPicker kind="faction" exclude={rows.map((r) => r.faction.text)} onCancel={() => setAdding(false)}
          onPick={(id, name) => {
            setAdding(false);
            set([...rows, { faction: textValue(id, name) }]);
          }} />
      )}
    </div>
  );
}

export const standing = (r: number) => (r <= -0.1 ? "At war" : r < -0.01 ? "Hostile" : r < 0.01 ? "Neutral" : r < 0.1 ? "Friendly" : "Allied");

function RelationsWidget({ section, value, game, onChange }: WidgetProps) {
  const field = section.fields[0];
  const [adding, setAdding] = useState(false);
  const rows = value(field.key).rows ?? [];
  const before = new Map((game(field.key)?.rows ?? []).map((r) => [r.faction.text, r]));
  const set = (next: Row[]) => onChange(field.key, { text: "", rows: next });
  const sorted = [...rows].sort((a, b) => (a.faction.display ?? a.faction.text).localeCompare(b.faction.display ?? b.faction.text));
  return (
    <div className="relations">
      {sorted.map((r) => {
        const v = num(r.relation), name = r.faction.display || r.faction.text;
        const change = (n: number) => set(rows.map((x) => (x === r ? { ...x, relation: textValue(numberText(Math.round(n * 1000) / 1000)) } : x)));
        const old = before.get(r.faction.text);
        return (
          <div key={r.faction.text} className={cx("relation", (!old || !sameValue(old.relation, r.relation)) && "relation-changed")}>
            <EntityIcon kind="faction" id={r.faction.text} />
            <EntityLink title={r.faction.text} onClick={() => openDocument(entityDoc("faction", r.faction.text))}>{name}</EntityLink>
            <input type="range" min={-1} max={1} step={0.01} value={v} aria-label={t("Relation to %1", name)} className={v < -0.01 ? "relation-bad" : v > 0.01 ? "relation-good" : undefined}
              onChange={(e) => change(Number(e.target.value))} />
            <NumberField value={v} min={-1} max={1} step={0.01} ariaLabel={t("Relation to %1", name)} onCommit={change} />
            <span className="relation-word">{t(standing(v))}</span>
            <IconButton icon={Glyph.Cancel} label={t("Remove %1", name)} onClick={() => set(rows.filter((x) => x !== r))} />
          </div>
        );
      })}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add relation")}</Button>
      {adding && (
        <EntityPicker kind="faction" exclude={rows.map((r) => r.faction.text)} onCancel={() => setAdding(false)}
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
export function RowsWidget({ section, value, onChange }: WidgetProps) {
  return (
    <>
      {section.fields.map((field) => (
        <Fragment key={field.key}>
          {field.help && <p className="form-note rows-note">{t(field.help)}</p>}
          <RowsGrid field={field} rows={value(field.key).rows ?? []} onChange={(rows) => onChange(field.key, { text: "", rows })} />
        </Fragment>
      ))}
    </>
  );
}

function RowsGrid({ field, rows, onChange }: { field: Field; rows: Row[]; onChange: (rows: Row[]) => void }) {
  const [picking, setPicking] = useState(false);
  const columns = field.columns ?? [];
  const first = columns[0];
  const lists = first?.type === "tags";
  const add = (v: Value) => onChange([...rows, { [first.key]: v }]);
  return (
    <div className="rows">
      {rows.length > 0 && (
        <table className={cx("rows-grid", lists && "rows-grid-lists")}>
          <thead>
            <tr>{columns.map((c) => <th key={c.key}>{t(c.label)}</th>)}<th className="rows-remove" /></tr>
          </thead>
          <tbody>
            {rows.map((r, i) => (
              <tr key={i}>
                {columns.map((c, n) => {
                  const v = r[c.key] ?? { text: "" };
                  return (
                    <td key={c.key}>
                      <div className="rows-cell">
                        {(n === 0 && !lists) || c.type === "name"
                          ? c.type === "ref" && c.ref && v.text
                            ? <><EntityIcon kind={c.ref} id={v.text} /><EntityLink title={v.text} onClick={() => openDocument(entityDoc(c.ref!, v.text))}>{v.display || v.text}</EntityLink></>
                            : <span title={c.choices && v.text}>{t(c.choices?.find((x) => x.value === v.text)?.label ?? "") || v.display || v.text || "\u2013"}</span>
                          : <FieldControl field={c} value={v} onChange={(x) => onChange(rows.map((y, k) => (k === i ? { ...y, [c.key]: x } : y)))} />}
                        {n > 0 && c.unit && <span className="form-unit">{t(c.unit)}</span>}
                      </div>
                    </td>
                  );
                })}
                <td className="rows-remove"><IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => onChange(rows.filter((_, k) => k !== i))} /></td>
              </tr>
            ))}
          </tbody>
        </table>
      )}
      {(first?.type === "ref" || lists) && first.ref
        ? <Button variant="quiet" icon={Glyph.Add} onClick={() => setPicking(true)}>{lists ? t("Add row") : t("Add")}</Button>
        : first?.type === "text" && <div className="rows-add"><AddWord label={t(first.label)} onAdd={(word) => add(textValue(word))} /></div>}
      {picking && first.ref && (
        <EntityPicker kind={first.ref} exclude={lists ? [] : rows.map((r) => r[first.key]?.text ?? "")} onCancel={() => setPicking(false)}
          onPick={(id, name) => {
            setPicking(false);
            add(lists ? textValue(id) : textValue(id, name));
          }} />
      )}
    </div>
  );
}

function AddWord({ label, onAdd }: { label: string; onAdd: (word: string) => void }) {
  const [text, setText] = useState("");
  const word = text.trim();
  const add = () => {
    if (!word) return;
    onAdd(word);
    setText("");
  };
  return (
    <>
      <input className="chip-input" value={text} placeholder={label} aria-label={label} onChange={(e) => setText(e.target.value)} onKeyDown={(e) => e.key === "Enter" && add()} />
      <Button variant="quiet" icon={Glyph.Add} disabled={!word} onClick={add}>{t("Add")}</Button>
    </>
  );
}

// where a job or a station belongs: the place is picked by the sector's name, its class goes with it
function PlaceWidget(props: WidgetProps) {
  const { section, value, onChange } = props;
  const [picking, setPicking] = useState(false);
  const place = value("location_macro"), area = value("location_class");
  const areas = section.fields.find((f) => f.key === "location_class")?.choices ?? [];
  const name = areas.find((c) => c.value === area.text)?.label;
  const everywhere = areas.some((c) => c.value === "galaxy");
  const set = (cls: string, macro: Value) => {
    onChange("location_class", textValue(cls));
    onChange("location_macro", macro);
  };
  return (
    <>
      <div className="form-row" data-field="location_macro">
        <span className="form-label">{t("Place")}</span>
        <div className="form-control place">
          <ValueButton aria-label={t("Place")} onClick={() => setPicking(true)}>
            {area.text === "galaxy" ? t("Whole galaxy") : place.display || place.text || t("not set")}
          </ValueButton>
          {name && area.text !== "galaxy" && <span className="form-unit" title={place.text}>{t(name)}</span>}
          {place.display && <IconButton icon={Glyph.Open} label={t("Open %1", place.display)} onClick={() => openDocument(entityDoc("sector", sectorOf(place.text)))} />}
          {everywhere && area.text !== "galaxy" && <Button variant="quiet" onClick={() => set("galaxy", textValue("xu_ep2_universe_macro"))}>{t("Whole galaxy")}</Button>}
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
// as core/src/entities/universe.cpp sector_of, in the case mapdefaults.xml mostly has
const sectorOf = (macro: string) => {
  const m = /cluster_(\w+?)_sector(\d+)_macro$/i.exec(macro);
  return m ? `Cluster_${m[1]}_Sector${m[2]}_macro` : macro;
};

export const widgets: Record<string, ComponentType<WidgetProps>> = {
  price: PriceWidget,
  recipes: RecipesWidget,
  owners: OwnersWidget,
  relations: RelationsWidget,
  licences: RowsWidget,
  rows: RowsWidget,
  place: PlaceWidget,
  taskparams: TaskSettings,
  stats: PlainFields,
};
