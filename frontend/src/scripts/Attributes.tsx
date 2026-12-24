// An element's attributes as a small form, made from what the game's schema says about them; and choosing a thing or a
// text of the mod by its name instead of typing how a script writes it
import { useEffect, useId, useRef, useState } from "react";
import { request } from "../bridge";
import { EntityIcon } from "../entities/EntityIcon";
import { EntityPicker } from "../entities/EntityPicker";
import { gameLanguage, gameState, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { Button, Checkbox, Dialog, EntityLink, IconButton, NumberField, Picker, Select, TextField } from "../ui";
import { attributeWords } from "./words";
import { inputOf, isFlag, toggled, wordsOf, written, type Attribute, type Choice, type Thing } from "./inputs";
import { neededUnless, openThing, type ElementHelp, type Piece } from "./model";

export interface ModText {
  key: string;
  wording: Record<string, string>;
  used: number;
}
export const wordingOf = (x: ModText) => x.wording[gameLanguage()] ?? x.wording[44] ?? Object.values(x.wording)[0] ?? "";
export function useModTexts(): { rows: ModText[] | null; error: string } {
  const generation = useGeneration();
  const [state, setState] = useState<{ rows: ModText[] | null; error: string }>({ rows: null, error: "" });
  useEffect(() => {
    let live = true;
    request<ModText[]>("script.texts").then((rows) => live && setState({ rows, error: "" }), (e: Error) => live && setState({ rows: null, error: e.message }));
    return () => {
      live = false;
    };
  }, [generation]);
  return state;
}
export async function addText(text: string): Promise<string> {
  const { key } = await request<{ key: string }>("script.addText", { text, lang: gameLanguage() });
  return key;
}

function TextPicker({ onPick, onCancel }: { onPick: (key: string) => void; onCancel: () => void }) {
  const { rows, error } = useModTexts();
  const [making, setMaking] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  if (making === null)
    return (
      <Picker title={t("Choose a text of your mod")} placeholder={t("Search")} entries={rows && rows.map((r) => ({ key: r.key, label: wordingOf(r), hint: r.key }))} error={error || undefined}
        empty={t("Your mod has no texts of its own yet")} hint={<Button icon={Glyph.Add} data-new-text onClick={() => setMaking("")}>{t("New text")}</Button>} onPick={onPick} onCancel={onCancel} />
    );
  const create = async () => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    await addText(making).then(onPick, (e: Error) => {
      setBusy(false);
      fail(e);
    });
  };
  return (
    <Dialog title={t("New text")} size="narrow" onClose={busy ? null : onCancel}
      footer={<><Button disabled={busy} onClick={onCancel}>{t("Cancel")}</Button><Button variant="primary" disabled={busy || !making.trim()} onClick={() => void create()}>{t("Create")}</Button></>}>
      <TextField multiline rows={4} autoFocus value={making} onChange={setMaking} ariaLabel={t("Text")} />
      <p className="form-note">{t("It is written into your mod at once, so that every language can have its own wording.")}</p>
    </Dialog>
  );
}

// what can be named in a script and chosen from a list
const kinds: { kind: string; label: string }[] = [
  { kind: "ware", label: "Ware" }, { kind: "ship", label: "Ship" }, { kind: "module", label: "Station module" }, { kind: "faction", label: "Faction" },
  { kind: "race", label: "Race" }, { kind: "sector", label: "Sector" }, { kind: "cluster", label: "Star system" }, { kind: "weapon", label: "Weapon" }, { kind: "shield", label: "Shield" }, { kind: "engine", label: "Engine" },
  { kind: "item", label: "Inventory item" }, { kind: "research", label: "Research" }, { kind: "job", label: "Job" }, { kind: "music", label: "Music" }, { kind: "stationplan", label: "Station plan" },
  { kind: "text", label: "Text of your mod" },
];
export function ThingDialog({ onPick, onClose }: { onPick: (literal: string) => void; onClose: () => void }) {
  const [kind, setKind] = useState("");
  if (!kind)
    return (
      <Dialog title={t("What do you want to name?")} size="narrow" onClose={onClose} footer={<Button onClick={onClose}>{t("Cancel")}</Button>}>
        <div className="script-kinds">
          {kinds.map((k) => (
            <button key={k.kind} type="button" className="script-kind" data-thing-kind={k.kind} onClick={() => setKind(k.kind)}>
              {k.kind === "text" ? <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Translate)}</span> : <EntityIcon kind={k.kind} />}
              {t(k.label)}
            </button>
          ))}
        </div>
      </Dialog>
    );
  return <ThingPicker thing={{ kind }} onPick={onPick} onClose={onClose} />;
}
function ThingPicker({ thing, onPick, onClose }: { thing: Thing; onPick: (literal: string) => void; onClose: () => void }) {
  if (thing.kind === "text") return <TextPicker onPick={onPick} onCancel={onClose} />;
  return <EntityPicker kind={thing.kind} onPick={(id, _, row) => onPick(written(thing, id, row?.macro))} onCancel={onClose} />;
}
const choiceWord = (c: Choice, flag: boolean) => (flag ? (c.value === "true" ? t("Yes") : t("No")) : c.help ? `${c.value} (${c.help.slice(0, 80)})` : c.value);
const kFree = "~free";  // no value a script could hold

export function Pieces({ pieces, script }: { pieces: Piece[]; script: string }) {
  return (
    <>
      {pieces.map((p, i) => typeof p === "string" ? <span key={i}>{p}</span>
        : p.kind ? <EntityLink key={i} title={t("Open %1", p.text)} onClick={(e) => (e.stopPropagation(), openThing(p, script))}>{p.text}</EntityLink>
        : <span key={i} className="script-named">{p.text}</span>)}
    </>
  );
}

function Row({ element, attribute, value, pieces, script, readonly, onChange, onRemove }: {
  element: string;
  attribute: Attribute;
  value: string;
  pieces?: Piece[];
  script: string;
  readonly?: boolean;
  onChange: (value: string) => void;
  onRemove?: () => void;
}) {
  const suggestions = useId();
  const input = useRef<HTMLInputElement | HTMLTextAreaElement>(null);
  const [choosing, setChoosing] = useState(false);
  const [free, setFree] = useState<boolean | null>(null);  // an expression instead of a choice; null: as the value is
  const way = inputOf(element, attribute, value);
  const word = attributeWords.get(attribute.name);
  const listed = way.kind === "choice" && way.choices.some((c) => c.value === value);
  const select = way.kind === "choice" && !(way.open && (free ?? (value !== "" && !listed)));
  const pick = way.kind === "text" ? way.pick : null, offered = way.kind === "number" ? [] : way.choices;
  const several = way.kind === "text" && !!way.several;
  // (a whole value that names one thing is replaced, and one that is no expression; else the new name goes where the cursor was)
  const put = (literal: string) => {
    if (several) {
      if (!wordsOf(value).includes(literal)) onChange(toggled(value, literal));
      return setChoosing(false);
    }
    const whole = pieces?.length === 1 || !value || !attribute.expression || offered.some((c) => c.value === value);
    const at = whole ? [0, value.length] : [input.current?.selectionStart ?? value.length, input.current?.selectionEnd ?? value.length];
    onChange(value.slice(0, at[0]) + literal + value.slice(at[1]));
    setChoosing(false);
  };
  return (
    <div className="form-row script-attribute" data-attribute={attribute.name}>
      <span className="form-label" title={[attribute.name, attribute.help].filter(Boolean).join("\n")}>{word ? <>{t(word)}<span className="nav-id">{attribute.name}</span></> : attribute.name}{attribute.required && <span className="form-help">{t("needed")}</span>}</span>
      <div className="form-control">
        {way.kind === "number" ? (
          <NumberField value={value.trim() === "" ? null : Number(value)} min={way.min} max={way.max} digits={way.whole ? 0 : undefined} ungrouped disabled={readonly} ariaLabel={attribute.name}
            onCommit={(n) => onChange(String(n))} onClear={attribute.required ? undefined : () => onChange("")} />
        ) : select ? (
          <Select className="ui-input" value={value} disabled={readonly} aria-label={attribute.name} onChange={(e) => (e.target.value === kFree ? setFree(true) : onChange(e.target.value))}>
            {!listed && <option value={value}>{value || t("Choose")}</option>}
            {way.choices.map((c) => <option key={c.value} value={c.value} title={c.help || undefined}>{choiceWord(c, isFlag(way.choices))}</option>)}
            {way.open && <option value={kFree}>{t("Something else, written as in a script")}</option>}
          </Select>
        ) : (
          <TextField value={value} readOnly={readonly} onCommit={onChange} ariaLabel={attribute.name} inputRef={input} list={offered.length && !several ? suggestions : undefined} className="script-value"
            placeholder={way.kind === "text" && way.example ? t("e.g. %1", way.example) : undefined} />
        )}
        {!select && !several && offered.length > 0 && <datalist id={suggestions}>{offered.map((c) => <option key={c.value} value={c.value}>{c.help}</option>)}</datalist>}
        {way.kind === "choice" && !select && !readonly && <IconButton icon={Glyph.ChevronDown} label={t("Choose from the list")} onClick={() => setFree(false)} />}
        {pick && !readonly && (
          <IconButton icon={Glyph.Search} label={pick === "choices" ? t("Choose from the list") : t("Choose a thing by its name")} onMouseDown={(e) => e.preventDefault()} onClick={() => setChoosing(true)} />
        )}
        {onRemove && !readonly && <IconButton icon={Glyph.Cancel} label={t("Take %1 away", attribute.name)} onClick={onRemove} />}
      </div>
      {several && !pick && (
        <div className="script-flags" role="group" aria-label={attribute.name}>
          {offered.map((c) => <Checkbox key={c.value} label={c.value} title={c.help || undefined} checked={wordsOf(value).includes(c.value)} disabled={readonly} onChange={() => onChange(toggled(value, c.value))} />)}
        </div>
      )}
      {pieces && <div className="script-pieces"><Pieces pieces={pieces} script={script} /></div>}
      {attribute.help && <div className="script-help">{attribute.help}</div>}
      {choosing && pick && (pick === "any" ? <ThingDialog onPick={put} onClose={() => setChoosing(false)} />
        : pick !== "choices" ? <ThingPicker thing={pick} onPick={put} onClose={() => setChoosing(false)} />
        : <Picker title={t("Choose: %1", word ? t(word) : attribute.name)} placeholder={t("Search")} entries={offered.map((c) => ({ key: c.value, label: c.value, hint: c.help }))} current={several ? undefined : value} onPick={put} onCancel={() => setChoosing(false)} />)}
    </div>
  );
}

// `values`: what is set; the needed ones always show, the others are added by name
export function AttributeForm({ help, values, pieces = {}, script, readonly, hide = [], onChange }: {
  help: ElementHelp;
  values: Record<string, string>;
  pieces?: Record<string, Piece[] | undefined>;
  script: string;
  readonly?: boolean;
  hide?: string[];
  onChange: (name: string, value: string | null) => void;
}) {
  const [added, setAdded] = useState<string[]>([]);
  const known = help.attributes.filter((a) => !hide.includes(a.name));
  const strange = Object.keys(values).filter((n) => !hide.includes(n) && !/^(xmlns|xsi)(:|$)/.test(n) && !known.some((a) => a.name === n)).map((name): Attribute => ({ name, type: "", expression: true }));
  const shown = [...known.filter((a) => a.required || a.name in values || (neededUnless(a.help) && !(neededUnless(a.help) in values)) || added.includes(a.name)), ...strange];
  const rest = known.filter((a) => !shown.includes(a));
  return (
    <div className="script-form">
      {shown.map((a) => (
        <Row key={a.name} element={help.name} attribute={a} value={values[a.name] ?? ""} pieces={pieces[a.name]} script={script} readonly={readonly} onChange={(v) => onChange(a.name, v === "" && !a.required ? null : v)}
          onRemove={a.required ? undefined : () => {
            setAdded(added.filter((n) => n !== a.name));
            if (a.name in values) onChange(a.name, null);
          }} />
      ))}
      {!shown.length && <p className="form-note">{t("Nothing is set here.")}</p>}
      {!readonly && rest.length > 0 && (
        <div className="form-row">
          <span className="form-label" />
          <div className="form-control">
            <Select className="ui-input" value="" aria-label={t("Set something else")} data-add-attribute onChange={(e) => e.target.value && setAdded([...added, e.target.value])}>
              <option value="">{t("Set something else")}</option>
              {rest.map((a) => <option key={a.name} value={a.name} title={a.help}>{[attributeWords.has(a.name) ? `${t(attributeWords.get(a.name)!)} (${a.name})` : a.name, a.help?.slice(0, 90)].filter(Boolean).join(": ")}</option>)}
            </Select>
          </div>
        </div>
      )}
    </div>
  );
}
