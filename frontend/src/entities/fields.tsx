// One field of an entity form: its control by type, its unit, whether the mod changes it, and the way back to the
// game's own value
import { Translations } from "./Translations";
import { createContext, useContext, useId, useState, type ReactNode } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, cx, editMarked, EntityLink, formatDecimal, IconButton, NumberField, plainText, SelectField, Slider, Switch, TextField, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { joinTags, splitTags } from "./tags";
import { kindById, pageOf, refId, refText, sameValue, textValue, useSummary, type Field, type Value } from "./model";
import { FilmButton } from "./FilmPlayer";
import { EffectButton } from "./EffectView";
import { MusicButton } from "./MusicPlayer";
import { isTextRef, RecordingsButton } from "./Recordings";
import { fromPoints, toPoints } from "./loadout";

// what the host refused at the last save, shown at its field until that is changed
export const Refused = createContext<{ key: string; message: string } | null>(null);

const number = (v: Value | undefined): number | null => {
  const n = v?.text ? Number(v.text) : NaN;
  return Number.isFinite(n) ? n : null;
};
export const numberText = (n: number) => String(Math.round(n * 1e6) / 1e6);
export const showNumber = (n: number) => n.toLocaleString(document.documentElement.lang || undefined, { maximumFractionDigits: 3 });
// a value as its field shows it: 0.125 of a percentage is "12.5 %"
export const fromFile = (field: Field | undefined, n: number) => (field?.percent ? Math.round(n * 1e8) / 1e6 : n);
export const toFile = (field: Field, n: number) => (field.percent ? n / 100 : n);
export const unitOf = (field: Field) => (field.percent ? "%" : field.unit ? t(field.unit) : "");
export const showValue = (v: Value | undefined, field?: Field): string => {
  const n = number(v);
  return n !== null ? showNumber(fromFile(field, n)) + (field?.percent ? " %" : "") : plainText(v?.display || v?.text || "\u2013");
};

// `bar`: room for the slider beside it (a form's row, not a table's cell)
export function NumberInput({ field, value, onChange, label, bar }: { field: Field; value: Value; onChange: (v: Value) => void; label?: string; bar?: boolean }) {
  const [sliding, setSliding] = useState<number | null>(null);  // under the mouse: one change when it is let go
  const n = number(value);
  const name = label ?? t(field.label);
  const clear = () => onChange(textValue(""));  // back to "not set"
  // the file's relation runs over orders of magnitude (0.01 is 10 points, 0.1 is 20): nobody reads it as it stands
  if (field.standing)
    return <NumberField value={n === null ? null : toPoints(n)} placeholder={t("not set")} min={field.min === 0 ? 0 : -30} max={30} digits={0} step={1} ariaLabel={name} onClear={clear} onCommit={(next) => onChange(textValue(fromPoints(next)))} />;
  const shown = n === null ? null : fromFile(field, n), size = Math.abs(shown ?? 0);
  const step = field.type === "integer" ? Math.max(1, Math.round(size / 100)) : size >= 10 || field.percent ? 1 : 0.1;
  const bound = (b: number | undefined) => (b === undefined ? undefined : fromFile(field, b));
  // what the game takes instead, where that is known
  const usual = field.fallback ? Number(field.fallback) : NaN;
  const commit = (next: number) => onChange(textValue(numberText(toFile(field, next))));
  const box = (
    <NumberField
      value={sliding ?? shown}
      placeholder={Number.isFinite(usual) ? t("not set: %1", showValue(textValue(field.fallback!), field)) : t("not set")}
      min={bound(field.min)}
      max={bound(field.max)}
      digits={field.type === "integer" ? 0 : undefined}
      step={step}
      ariaLabel={name}
      disabled={field.readonly}
      ungrouped={field.ungrouped}
      onClear={clear}
      onCommit={commit}
    />
  );
  const from = bound(field.min), to = bound(field.max);
  if (!bar || !field.bar || from === undefined || to === undefined || field.readonly) return box;
  return (
    <span className="number-bar">
      <Slider value={sliding ?? shown ?? (Number.isFinite(usual) ? fromFile(field, usual) : from)} unset={shown === null} min={from} max={to} whole={field.type === "integer"} label={name}
        onSlide={setSliding}
        onCommit={(next) => {
          setSliding(null);
          if (next !== shown) commit(next);
        }} />
      {box}
    </span>
  );
}

// kinds chosen by their looks: the picker shows the highlighted one large
const pictured = new Set(["startpicture", "playercharacter", "factionicon", "raceicon", "factionbanner", "factioncolor", "colour"]);

export function RefInput({ field, value, onChange }: { field: Field; value: Value; onChange: (v: Value) => void }) {
  const [picking, setPicking] = useState(false);
  const known = field.ref && kindById(field.ref);
  const target = refId(field, value.text);
  const row = useSummary(known ? field.ref : undefined, target);
  const page = pageOf(field.ref, row, target);
  if (!known) return <TextField value={value.text} ariaLabel={t(field.label)} onCommit={(v) => onChange(textValue(v))} />;
  if (field.readonly)
    return (
      <span className="ref-fixed">
        {value.text && <EntityIcon kind={known.id} id={value.text} />}
        <EntityLink onClick={() => openDocument(entityDoc(known.id, value.text))}>{value.display || value.text}</EntityLink>
      </span>
    );
  return (
    <>
      <ValueButton className="ref-value" aria-label={t(field.label)} onClick={() => setPicking(true)}>
        {value.text && <EntityIcon kind={known.id} id={target} />}
        <span title={value.display || value.text}>{value.display || value.text || (field.optional === false ? t("Choose\u2026") : t("none"))}</span>
      </ValueButton>
      {value.text && page && (
        <IconButton icon={Glyph.Open} label={t("Open %1", value.display || value.text)} onClick={() => openDocument(entityDoc(page.kind, page.id))} />
      )}
      {field.optional && value.text && <IconButton icon={Glyph.Cancel} label={t("Remove %1", value.display || value.text)} onClick={() => onChange(textValue(""))} />}
      {(known.id === "music" || known.id === "sound" || known.id === "voicesequence") && target && <MusicButton kind={known.id} id={target} />}
      {(known.id === "shoteffect" || known.id === "effect") && target && <EffectButton id={target} name={value.display || target} />}
      {known.id === "film" && target && <FilmButton id={target} name={value.display || target} />}
      {picking && (
        <EntityPicker
          kind={known.id}
          current={row?.id ?? target}
          size={pictured.has(known.id) ? 220 : undefined}
          forField={t(field.label)}
          onCancel={() => setPicking(false)}
          onPick={(id, name, picked) => {
            setPicking(false);
            onChange(textValue(refText(field, id, picked), name));
          }}
        />
      )}
    </>
  );
}

function EntityChip({ kind, id: written, onRemove }: { kind: string; id: string; onRemove: () => void }) {
  const id = kind === "faction" ? written.replace(/^faction\./, "") : written;  // (jobs.xml has both)
  const name = useSummary(kind, id)?.name ?? id;
  return (
    <span className="chip chip-entity">
      <EntityIcon kind={kind} id={id} />
      <EntityLink onClick={() => openDocument(entityDoc(kind, id))}>{name}</EntityLink>
      <button type="button" aria-label={t("Remove %1", name)} onClick={onRemove}>
        <span className="ui-glyph">{glyph(Glyph.Cancel)}</span>
      </button>
    </span>
  );
}

// a list of entities by id, picked by name
function EntityTags({ field, value, onChange }: { field: Field; value: Value; onChange: (v: Value) => void }) {
  const [adding, setAdding] = useState(false);
  const ids = splitTags(value.text);
  const set = (list: string[]) => onChange(textValue(joinTags(list, field.bracketed)));
  return (
    <div className="chips" role="group" aria-label={t(field.label)}>
      {ids.map((id) => <EntityChip key={id} kind={field.ref!} id={id} onRemove={() => set(ids.filter((x) => x !== id))} />)}
      <Button variant="quiet" icon={Glyph.Add} onClick={() => setAdding(true)}>{t("Add")}</Button>
      {adding && (
        <EntityPicker kind={field.ref!} exclude={ids} forField={t(field.label)} onCancel={() => setAdding(false)}
          onPick={(id) => {
            setAdding(false);
            set([...ids, id]);
          }} />
      )}
    </div>
  );
}

// `offered`: the words the game knows; any other may be typed, too
export function TagsInput({ value, onChange, label, bracketed, offered }: { value: Value; onChange: (v: Value) => void; label: string; bracketed?: boolean; offered?: Field["choices"] }) {
  const list = useId();
  const [adding, setAdding] = useState("");
  const tags = splitTags(value.text);
  const set = (list: string[]) => onChange(textValue(joinTags(list, bracketed)));
  const add = () => {
    const word = adding.trim().replace(/[\s,[\]]+/g, "_");
    if (word && !tags.includes(word)) set([...tags, word]);
    setAdding("");
  };
  return (
    <div className="chips" role="group" aria-label={label}>
      {tags.map((tag) => (
        <span key={tag} className="chip">
          {tag}
          <button type="button" aria-label={t("Remove %1", tag)} onClick={() => set(tags.filter((x) => x !== tag))}>
            <span className="ui-glyph">{glyph(Glyph.Cancel)}</span>
          </button>
        </span>
      ))}
      <input
        className="chip-input"
        value={adding}
        list={offered && list}
        placeholder={t("Add tag")}
        aria-label={t("Add tag")}
        onChange={(e) => setAdding(e.target.value)}
        onBlur={add}
        onKeyDown={(e) => {
          if (e.key === "Enter" && adding.trim()) {
            e.preventDefault();
            add();
          } else if (e.key === "Backspace" && !adding && tags.length) set(tags.slice(0, -1));
        }}
      />
      {offered && <datalist id={list}>{offered.filter((c) => !tags.includes(c.value)).map((c) => <option key={c.value} value={c.value}>{c.label === c.value ? undefined : t(c.label)}</option>)}</datalist>}
    </div>
  );
}

export function FieldControl({ field, value, onChange, bar }: { field: Field; value: Value; onChange: (v: Value) => void; bar?: boolean }) {
  const label = t(field.label);
  switch (field.type) {
    case "number":
    case "integer":
      return <NumberInput field={field} value={value} onChange={onChange} bar={bar} />;
    case "bool": {
      const words = value.text !== "0" && value.text !== "1";  // (a missing one is written as a word, as the game does)
      const on = ["1", "true"].includes(value.text || (field.fallback ?? ""));
      return <Switch label={on ? t("Yes") : t("No")} checked={on} onChange={(on) => onChange(textValue(words ? String(on) : on ? "1" : "0"))} />;
    }
    case "choice": {
      const options = (field.choices ?? []).map((c) => ({ value: c.value, label: t(c.label) }));
      const usual = field.fallback && options.find((o) => o.value === field.fallback)?.label;  // what the game takes then
      if (!options.some((o) => o.value === value.text)) options.unshift({ value: value.text, label: value.text || (usual ? t("not set: %1", usual) : t("not set")) });
      return <SelectField ariaLabel={label} value={value.text} options={options} onChange={(v) => onChange(textValue(v))} />;
    }
    case "ref":
      return <RefInput field={field} value={value} onChange={onChange} />;
    case "tags":
      return field.ref ? <EntityTags field={field} value={value} onChange={onChange} /> : <TagsInput value={value} onChange={onChange} label={label} bracketed={field.bracketed} offered={field.choices} />;
    case "name": {
      const marked = value.source ?? value.display ?? value.text, shown = plainText(marked);
      const long = shown.length > 70 || field.key === "description";
      const commit = (v: string) => {
        if (v === shown || (!v.trim() && !field.optional)) return;
        const next = textValue(v.trim() ? editMarked(marked, v) : "");
        const from = value.from ?? (isTextRef(value.text) ? value.text : undefined);
        onChange(field.spoken && next.text ? { ...next, ...(value.voice && { voice: value.voice }), ...(from && { from }) } : next);  // other words keep the recording
      };
      return (
        <>
          <TextField ariaLabel={label} value={shown} multiline={long} rows={long ? 4 : undefined} onCommit={commit} />
          {field.spoken && <RecordingsButton value={value} onChange={onChange} />}
        </>
      );
    }
    default:
      return <TextField ariaLabel={label} value={value.text} readOnly={field.readonly} placeholder={t("not set")} onCommit={(v) => onChange(textValue(v))} />;
  }
}

// how far a number is from the game's: "+61 %"
export function Delta({ value, game }: { value: Value; game?: Value }) {
  const a = number(value), b = number(game);
  if (a === null || b === null || a === b) return null;
  const percent = b === 0 ? null : ((a - b) / Math.abs(b)) * 100;
  return (
    <span className={cx("delta", a > b ? "delta-up" : "delta-down")} title={t("Original: %1", showNumber(b))}>
      {percent === null ? showNumber(a - b) : `${percent > 0 ? "+" : ""}${Math.abs(percent) < 10 ? formatDecimal(percent, 1) : Math.round(percent)} %`}
    </span>
  );
}

// a field's name; what the game does with the value is its tooltip. The sign shows with the row under the mouse only: nearly
// every field has one.
export function FieldLabel({ field, label }: { field?: Field; label?: string }) {
  return (
    <span className={cx("form-label", field?.help && "form-label-help")} title={field?.help ? t(field.help) : undefined}>
      {label ?? t(field?.label ?? "")}
      {field?.help && <span className="ui-glyph form-help" aria-hidden="true">{glyph(Glyph.Info)}</span>}
    </span>
  );
}

// Every control has the same width; right of it stands a slot of fixed width for the unit or the languages, and what
// differs from the game goes on a line of its own, so that no box moves when a value changes
export function FieldRow({ field, value, game, dirty, onChange, own = false, control }: {
  field: Field;
  value: Value;
  game?: Value;
  dirty: boolean;
  onChange: (v: Value) => void;
  own?: boolean;  // a field of the page's entity itself (not of a row in it): a name can be translated
  control?: ReactNode;  // instead of the usual one
}) {
  const changed = game !== undefined && !sameValue(value, game);
  const refused = useContext(Refused), why = own && refused?.key === field.key ? refused.message : "";
  const was = field.ungrouped ? (game?.text ?? "") : showValue(game, field);
  return (
    <div className={cx("form-row", changed && "form-row-changed", dirty && "form-row-dirty")} data-field={field.key}>
      <FieldLabel field={field} />
      <div className="form-control form-control-field">
        <div className="form-box">{control ?? <FieldControl field={field} value={value} onChange={onChange} bar />}</div>
        <div className="form-slot">
          {unitOf(field) ? <span className="form-unit">{unitOf(field)}</span> : own && field.type === "name" && <Translations field={field.key} label={t(field.label)} multiline={(value.source ?? value.display ?? value.text).length > 70} />}
        </div>
        {changed && !field.readonly && (
          <div className="form-changed">
            <span className="form-was" title={was}>{t("Original: %1", was)}</span>
            {field.zeroNoLimit && number(value) === 0 ? <span className="delta delta-up">{t("no limit")}</span> : !field.percent && <Delta value={value} game={game} />}
            <IconButton icon={Glyph.Reset} label={t("Back to the original: %1", was)} onClick={() => onChange(game!)} />
          </div>
        )}
        {why && <div className="ui-field-error" role="alert">{why}</div>}
      </div>
    </div>
  );
}
