// One field of an entity form: its control by type, its unit, whether the mod changes it, and the way back to the
// game's own value
import { Translations } from "./Translations";
import { createContext, useContext, useState } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, cx, EntityLink, formatDecimal, IconButton, NumberField, SelectField, Switch, TextField, ValueButton } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { EntityPicker } from "./EntityPicker";
import { joinTags, splitTags } from "./tags";
import { kindById, pageOf, refId, refText, sameValue, textValue, useSummary, type Field, type Value } from "./model";
import { FilmButton } from "./FilmPlayer";
import { MusicButton } from "./MusicPlayer";
import { fromPoints, toPoints } from "./loadout";

// what the host refused at the last save, shown at its field until that is changed
export const Refused = createContext<{ key: string; message: string } | null>(null);

const number = (v: Value | undefined): number | null => {
  const n = v?.text ? Number(v.text) : NaN;
  return Number.isFinite(n) ? n : null;
};
export const numberText = (n: number) => String(Math.round(n * 1e6) / 1e6);
export const showNumber = (n: number) => n.toLocaleString(document.documentElement.lang || undefined, { maximumFractionDigits: 3 });
export const showValue = (v: Value | undefined): string => {
  const n = number(v);
  return n !== null ? showNumber(n) : v?.display || v?.text || "\u2013";
};

export function NumberInput({ field, value, onChange, label }: { field: Field; value: Value; onChange: (v: Value) => void; label?: string }) {
  const n = number(value);
  const name = label ?? t(field.label);
  const clear = () => onChange(textValue(""));  // back to "not set"
  // the file's relation runs over orders of magnitude (0.01 is 10 points, 0.1 is 20): nobody reads it as it stands
  if (field.standing)
    return <NumberField value={n === null ? null : toPoints(n)} placeholder={t("not set")} min={field.min === 0 ? 0 : -30} max={30} digits={0} step={1} ariaLabel={name} onClear={clear} onCommit={(next) => onChange(textValue(fromPoints(next)))} />;
  const step = field.type === "integer" ? Math.max(1, Math.round(Math.abs(n ?? 0) / 100)) : Math.abs(n ?? 0) >= 10 ? 1 : 0.1;
  return (
    <NumberField
      value={n}
      placeholder={t("not set")}
      min={field.min}
      max={field.max}
      digits={field.type === "integer" ? 0 : undefined}
      step={step}
      ariaLabel={name}
      disabled={field.readonly}
      ungrouped={field.ungrouped}
      onClear={clear}
      onCommit={(next) => onChange(textValue(numberText(next)))}
    />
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
      {(known.id === "music" || known.id === "voicesequence") && target && <MusicButton kind={known.id} id={target} />}
      {known.id === "film" && target && <FilmButton id={target} name={value.display || target} />}
      {picking && (
        <EntityPicker
          kind={known.id}
          current={row?.id ?? target}
          size={pictured.has(known.id) ? 220 : undefined}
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

function EntityChip({ kind, id, onRemove }: { kind: string; id: string; onRemove: () => void }) {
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
        <EntityPicker kind={field.ref!} exclude={ids} onCancel={() => setAdding(false)}
          onPick={(id) => {
            setAdding(false);
            set([...ids, id]);
          }} />
      )}
    </div>
  );
}

export function TagsInput({ value, onChange, label, bracketed }: { value: Value; onChange: (v: Value) => void; label: string; bracketed?: boolean }) {
  const [adding, setAdding] = useState("");
  const tags = splitTags(value.text);
  const set = (list: string[]) => onChange(textValue(joinTags(list, bracketed)));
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
        placeholder={t("Add tag")}
        aria-label={t("Add tag")}
        onChange={(e) => setAdding(e.target.value)}
        onKeyDown={(e) => {
          const word = adding.trim().replace(/[\s,[\]]+/g, "_");
          if (e.key === "Enter" && word) {
            e.preventDefault();
            if (!tags.includes(word)) set([...tags, word]);
            setAdding("");
          } else if (e.key === "Backspace" && !adding && tags.length) set(tags.slice(0, -1));
        }}
      />
    </div>
  );
}

export function FieldControl({ field, value, onChange }: { field: Field; value: Value; onChange: (v: Value) => void }) {
  const label = t(field.label);
  switch (field.type) {
    case "number":
    case "integer":
      return <NumberInput field={field} value={value} onChange={onChange} />;
    case "bool": {
      const words = value.text !== "0" && value.text !== "1";  // (a missing one is written as a word, as the game does)
      const on = ["1", "true"].includes(value.text || (field.fallback ?? ""));
      return <Switch label={on ? t("Yes") : t("No")} checked={on} onChange={(on) => onChange(textValue(words ? String(on) : on ? "1" : "0"))} />;
    }
    case "choice": {
      const options = (field.choices ?? []).map((c) => ({ value: c.value, label: t(c.label) }));
      if (!options.some((o) => o.value === value.text)) options.unshift({ value: value.text, label: value.text || t("not set") });
      return <SelectField ariaLabel={label} value={value.text} options={options} onChange={(v) => onChange(textValue(v))} />;
    }
    case "ref":
      return <RefInput field={field} value={value} onChange={onChange} />;
    case "tags":
      return field.ref ? <EntityTags field={field} value={value} onChange={onChange} /> : <TagsInput value={value} onChange={onChange} label={label} bracketed={field.bracketed} />;
    case "name": {
      const shown = value.source ?? value.display ?? value.text;
      const long = shown.length > 70 || field.key === "description";
      return <TextField ariaLabel={label} value={shown} multiline={long} rows={long ? 4 : undefined} onCommit={(v) => v === shown || !v.trim() ? undefined : onChange(textValue(v))} />;
    }
    default:
      return <TextField ariaLabel={label} value={value.text} readOnly={field.readonly} onCommit={(v) => onChange(textValue(v))} />;
  }
}

// how far a number is from the game's: "+61 %"
export function Delta({ value, game }: { value: Value; game?: Value }) {
  const a = number(value), b = number(game);
  if (a === null || b === null || a === b) return null;
  const percent = b === 0 ? null : ((a - b) / Math.abs(b)) * 100;
  return (
    <span className={cx("delta", a > b ? "delta-up" : "delta-down")} title={t("In the game: %1", showNumber(b))}>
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
export function FieldRow({ field, value, game, dirty, onChange, own = false }: {
  field: Field;
  value: Value;
  game?: Value;
  dirty: boolean;
  onChange: (v: Value) => void;
  own?: boolean;  // a field of the page's entity itself (not of a row in it): a name can be translated
}) {
  const changed = game !== undefined && !sameValue(value, game);
  const refused = useContext(Refused), why = own && refused?.key === field.key ? refused.message : "";
  const was = field.ungrouped ? (game?.text ?? "") : showValue(game);
  return (
    <div className={cx("form-row", changed && "form-row-changed", dirty && "form-row-dirty")} data-field={field.key}>
      <FieldLabel field={field} />
      <div className="form-control form-control-field">
        <div className="form-box"><FieldControl field={field} value={value} onChange={onChange} /></div>
        <div className="form-slot">
          {field.unit ? <span className="form-unit">{t(field.unit)}</span> : own && field.type === "name" && <Translations field={field.key} label={t(field.label)} multiline={(value.source ?? value.display ?? value.text).length > 70} />}
        </div>
        {changed && !field.readonly && (
          <div className="form-changed">
            <span className="form-was" title={was}>{t("In the game: %1", was)}</span>
            <Delta value={value} game={game} />
            <IconButton icon={Glyph.Reset} label={t("Back to the game's value: %1", was)} onClick={() => onChange(game!)} />
          </div>
        )}
        {why && <div className="ui-field-error" role="alert">{why}</div>}
      </div>
    </div>
  );
}
