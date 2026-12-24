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
import { Button, Dialog, EntityLink, IconButton, Picker, Select, TextField } from "../ui";
import { attributeWords } from "./words";
import { literalOf, neededUnless, openThing, type ElementHelp, type Piece } from "./model";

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
  return <KindPicker kind={kind} onPick={onPick} onClose={onClose} />;
}
function KindPicker({ kind, onPick, onClose }: { kind: string; onPick: (literal: string) => void; onClose: () => void }) {
  if (kind === "text") return <TextPicker onPick={onPick} onCancel={onClose} />;
  return <EntityPicker kind={kind} onPick={(id, _, row) => onPick(literalOf(kind, id, row?.macro))} onCancel={onClose} />;
}

// attribute types of the schema that ask for one kind of thing
const kindOfType: Record<string, string> = { ware: "ware", faction: "faction", sector: "sector", race: "race" };

export function Pieces({ pieces, script }: { pieces: Piece[]; script: string }) {
  return (
    <>
      {pieces.map((p, i) => typeof p === "string" ? <span key={i}>{p}</span>
        : p.kind ? <EntityLink key={i} title={t("Open %1", p.text)} onClick={(e) => (e.stopPropagation(), openThing(p, script))}>{p.text}</EntityLink>
        : <span key={i} className="script-named">{p.text}</span>)}
    </>
  );
}

type Attribute = ElementHelp["attributes"][number];
function Row({ attribute, value, pieces, script, readonly, onChange, onRemove }: {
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
  const { choices } = attribute;
  const word = attributeWords.get(attribute.name);
  const fixed = !!choices?.length && !attribute.expression;
  const flag = fixed && choices.every((c) => c.value === "true" || c.value === "false");
  const typed = kindOfType[attribute.type];
  // (a whole value that names one thing is replaced; else the new name goes where the cursor was)
  const put = (literal: string) => {
    const at = pieces?.length === 1 || !value ? [0, value.length] : [input.current?.selectionStart ?? value.length, input.current?.selectionEnd ?? value.length];
    onChange(value.slice(0, at[0]) + literal + value.slice(at[1]));
    setChoosing(false);
  };
  return (
    <div className="form-row script-attribute" data-attribute={attribute.name}>
      <span className="form-label" title={[attribute.name, attribute.help].filter(Boolean).join("\n")}>{word ? <>{t(word)}<span className="nav-id">{attribute.name}</span></> : attribute.name}{attribute.required && <span className="form-help">{t("needed")}</span>}</span>
      <div className="form-control">
        {fixed ? (
          <Select className="ui-input" value={value} disabled={readonly} aria-label={attribute.name} onChange={(e) => onChange(e.target.value)}>
            {!choices.some((c) => c.value === value) && <option value={value}>{value || t("Choose")}</option>}
            {choices.map((c) => <option key={c.value} value={c.value}>{flag ? (c.value === "true" ? t("Yes") : t("No")) : c.help ? `${c.value} (${c.help.slice(0, 80)})` : c.value}</option>)}
          </Select>
        ) : (
          <TextField value={value} readOnly={readonly} onCommit={onChange} ariaLabel={attribute.name} inputRef={input} list={choices?.length ? suggestions : undefined} className="script-value" />
        )}
        {!!choices?.length && !fixed && <datalist id={suggestions}>{choices.map((c) => <option key={c.value} value={c.value}>{c.help}</option>)}</datalist>}
        {!fixed && !readonly && attribute.type !== "comment" && attribute.name !== "comment" && (
          <IconButton icon={Glyph.Search} label={t("Choose a thing by its name")} onMouseDown={(e) => e.preventDefault()} onClick={() => setChoosing(true)} />
        )}
        {onRemove && !readonly && <IconButton icon={Glyph.Cancel} label={t("Take %1 away", attribute.name)} onClick={onRemove} />}
      </div>
      {pieces && <div className="script-pieces"><Pieces pieces={pieces} script={script} /></div>}
      {attribute.help && <div className="script-help">{attribute.help}</div>}
      {choosing && (typed ? <KindPicker kind={typed} onPick={put} onClose={() => setChoosing(false)} /> : <ThingDialog onPick={put} onClose={() => setChoosing(false)} />)}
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
        <Row key={a.name} attribute={a} value={values[a.name] ?? ""} pieces={pieces[a.name]} script={script} readonly={readonly} onChange={(v) => onChange(a.name, v === "" && !a.required ? null : v)}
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
