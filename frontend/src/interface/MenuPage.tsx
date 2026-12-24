// "Own menu": the menu as the game will lay it out, in the game's colours, beside the form of the row one clicked
import { useState, type ReactNode } from "react";
import { discard, isDirty, redo, undo, useDraft } from "../entities/drafts";
import { EntityPicker } from "../entities/EntityPicker";
import { EntityIcon } from "../entities/EntityIcon";
import { fromPoints, toPoints } from "../entities/loadout";
import { useEntities } from "../entities/model";
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { NumberBar } from "../NumberBar";
import { fail, saveDocument } from "../shell/documents";
import { askRemoval } from "../shell/questions";
import { closeDocument } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, Field, IconButton, NumberField, Section, SelectField, SidePane, Skeleton, Switch, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { css, useColours } from "./colours";
import { useMenu } from "./menuState";
import { menuDoc, newRow, uiRequest, type Effect, type MenuRow, type RowType } from "./model";
import { PicturePicker } from "./PicturePicker";
import "./interface.css";

const rowTypes: { id: RowType; label: string; glyph: number }[] = [
  { id: "text", label: "Text", glyph: Glyph.Document },
  { id: "heading", label: "Subheading", glyph: Glyph.List },
  { id: "value", label: "Value of the game", glyph: Glyph.Info },
  { id: "picture", label: "Picture", glyph: Glyph.Image },
  { id: "button", label: "Button", glyph: Glyph.CheckMark },
  { id: "space", label: "Space", glyph: Glyph.Subtract },
];
const values = [
  { id: "money", label: "The player's money" },
  { id: "name", label: "The player's name" },
  { id: "sector", label: "The sector the player is in" },
  { id: "relation", label: "Relation to a faction" },
];
const samples: Record<string, string> = { money: "1 250 000 Cr", name: "Val Selton", sector: "Argon Prime", relation: "+7" };
const actions = [
  { id: "close", label: "Close the menu" },
  { id: "effects", label: "Make something happen" },
  { id: "game", label: "Open a page of the game" },
  { id: "menu", label: "Open another menu of the mod" },
];
const effectTypes = [
  { id: "credits", label: "Give or take credits" },
  { id: "item", label: "Give or take an item" },
  { id: "relation", label: "Change a relation" },
  { id: "message", label: "Show a message" },
];
const options = (list: { id: string; label: string }[], empty?: string) => [...(empty ? [{ value: "", label: empty }] : []), ...list.map((x) => ({ value: x.id, label: t(x.label) }))];

// something of the game, by its name and picture
export function Choice({ kind, id, onPick, onClear, empty }: { kind: "item" | "faction" | "uiplace" | "picture"; id: string; onPick: (id: string) => void; onClear?: () => void; empty?: string }) {
  const [open, setOpen] = useState(false);
  const { rows } = useEntities(kind === "picture" ? "faction" : kind);
  const name = kind === "picture" ? id : rows?.find((r) => r.id === id)?.name ?? id;
  const pick = (next: string) => {
    onPick(next);
    setOpen(false);
  };
  return (
    <span className="field-row">
      <button type="button" className="ui-button menu-choice" data-choice={kind} onClick={() => setOpen(true)}>
        {id && (kind === "picture" ? <GameIcon name={id} size={18} /> : <EntityIcon kind={kind} id={id} size={18} />)}
        <span>{id ? name : empty ?? t("Choose \u2026")}</span>
      </button>
      {id && onClear && <IconButton icon={Glyph.Cancel} label={t("Remove")} onClick={onClear} />}
      {open && (kind === "picture" ? <PicturePicker current={id} onPick={pick} onCancel={() => setOpen(false)} /> : <EntityPicker kind={kind} current={id} onPick={pick} onCancel={() => setOpen(false)} />)}
    </span>
  );
}

export function MenuPage({ id }: { id: string }) {
  const doc = menuDoc(id);
  const { menu, stored, error, pages, others, loading, set } = useMenu(id);
  const draft = useDraft(doc);
  const colours = useColours();
  const [at, setAt] = useState("");
  if (!menu) return error ? <ErrorState title={t("The menu could not be read")} error={error} /> : loading ? <Skeleton /> : <EmptyState title={t("This menu is not in your mod any more")} />;

  const index = menu.rows.findIndex((r) => r.id === at), row = menu.rows[index];
  const change = (next: Partial<MenuRow>, step = "") => set({ ...menu, rows: menu.rows.map((r) => (r.id === at ? { ...r, ...next } : r)) }, step && `${at}.${step}`);
  const add = (type: RowType) => {
    const made = newRow(menu.rows, type), rows = [...menu.rows];
    rows.splice(index < 0 ? rows.length : index + 1, 0, made);
    set({ ...menu, rows });
    setAt(made.id);
  };
  const move = (by: number) => {
    const rows = [...menu.rows];
    [rows[index], rows[index + by]] = [rows[index + by], rows[index]];
    set({ ...menu, rows });
  };
  const remove = () => {
    set({ ...menu, rows: menu.rows.filter((r) => r.id !== at) });
    setAt(menu.rows[index + 1]?.id ?? menu.rows[index - 1]?.id ?? "");
  };
  const removeMenu = async () => {
    if (stored && !(await askRemoval(menu.title || id))) return;
    try {
      if (stored) await uiRequest("ui.removeMenu", { id });
      discard(doc);
      closeDocument(doc);
      toast(t("Removed from your mod"), { severity: "success" });
    } catch (e) {
      fail(e as Error);
    }
  };
  const paint = (place: string) => css(colours.of(place));
  const inert = (r: MenuRow) => !!r.cost || !!r.once;
  const picture = (r: MenuRow): ReactNode => {
    const words = r.text || <span className="menu-empty">{t("No text yet")}</span>;
    if (r.type === "heading") return <span className="menu-heading" style={{ backgroundColor: paint("row_title_background") }}>{words}</span>;
    if (r.type === "text") return <span className="menu-text" style={{ color: paint(r.colour || "text_normal") }}>{words}</span>;
    if (r.type === "space") return <span className="menu-space" style={{ height: r.size }} />;
    if (r.type === "picture") return <span className="menu-picture">{r.picture ? <GameIcon name={r.picture} size={Math.min(r.size ?? 64, menu.width)} fallbackGlyph={Glyph.Image} /> : <span className="menu-empty">{t("No picture yet")}</span>}</span>;
    if (r.type === "value") return <span className="menu-value"><span>{words}</span><span>{samples[r.value ?? ""] ?? ""}</span></span>;
    return (
      <span className="menu-button" style={{ backgroundColor: paint("button_background_default") }}>
        <span className="menu-button-icon">{r.picture && <GameIcon name={r.picture} size={20} />}</span>
        <span className="menu-button-text">{words}</span>
        <span className="menu-button-cost">{r.action === "effects" && r.cost ? `${r.cost.toLocaleString(document.documentElement.lang || undefined)} Cr` : ""}</span>
      </span>
    );
  };
  const effects = row?.effects ?? [];
  const effect = (i: number, next: Partial<Effect>, step = "") => change({ effects: effects.map((e, k) => (k === i ? { ...e, ...next } : e)) }, step && `${i}.${step}`);
  return (
    <div className="entity-page">
      <Toolbar label={t("The menu")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant="primary" disabled={!isDirty(doc)} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        <ToolbarSpacer />
        <Button icon={Glyph.Delete} onClick={() => void removeMenu()}>{t("Remove from mod")}</Button>
      </Toolbar>
      <div className="colour-page">
        <div className="colour-stage">
          <div className="menu-add" role="group" aria-label={t("Add a row")}>
            <span className="form-note">{t("Add a row")}</span>
            {rowTypes.map((r) => <Button key={r.id} icon={r.glyph} data-add={r.id} onClick={() => add(r.id)}>{t(r.label)}</Button>)}
          </div>
          <div className="colour-preview menu-stage" onClick={() => setAt("")}>
            <div className="menu-frame" style={{ width: menu.width, maxWidth: "100%", backgroundColor: paint("frame_background_semitransparent"), color: paint("text_normal") }}>
              <div className="menu-title" style={{ backgroundColor: paint("row_title_background") }}>{menu.title || <span className="menu-empty">{t("No title yet")}</span>}</div>
              {menu.rows.map((r) => (
                <div key={r.id} role="button" tabIndex={0} data-menu-row={r.id} aria-pressed={r.id === at} className={cx("menu-row", r.id === at && "menu-row-chosen")} title={inert(r) ? t("Off in the game while it cannot be used") : undefined}
                  onClick={(e) => {
                    e.stopPropagation();
                    setAt(r.id);
                  }}
                  onKeyDown={(e) => {
                    if (e.key === "Enter" || e.key === " ") {
                      e.preventDefault();
                      setAt(r.id);
                    } else if (e.key === "Delete" && r.id === at) remove();
                  }}>{picture(r)}</div>
              ))}
            </div>
          </div>
          <p className="form-note">{t("Shown as it is laid out on a screen 1080 lines high; values stand in for those of the game.")}</p>
        </div>
        <SidePane stateKey="uiMenu" fallback={400} min={320} max={640} className="colour-side">
          {row && (
            <Section title={t(rowTypes.find((r) => r.id === row.type)?.label ?? row.type)} actions={
              <>
                <IconButton icon={Glyph.Up} label={t("Move up")} disabled={index === 0} onClick={() => move(-1)} />
                <IconButton icon={Glyph.Up} className="menu-down" label={t("Move down")} disabled={index === menu.rows.length - 1} onClick={() => move(1)} />
                <IconButton icon={Glyph.Delete} label={t("Remove this row")} onClick={remove} />
              </>
            }>
              {!["space", "picture"].includes(row.type) && <Field label={t("Text")}><TextField value={row.text ?? ""} multiline={row.type === "text"} rows={4} onChange={(text) => change({ text }, "text")} ariaLabel={t("Text")} /></Field>}
              {row.type === "text" && <Field label={t("Colour")}><Choice kind="uiplace" id={row.colour ?? ""} empty={t("The usual one")} onPick={(colour) => change({ colour })} onClear={() => change({ colour: "" })} /></Field>}
              {(row.type === "picture" || row.type === "button") && <Field label={t("Picture")}><Choice kind="picture" id={row.picture ?? ""} empty={row.type === "button" ? t("No picture") : undefined} onPick={(p) => change({ picture: p })} onClear={row.type === "button" ? () => change({ picture: "" }) : undefined} /></Field>}
              {(row.type === "picture" || row.type === "space") && <Field label={row.type === "space" ? t("Height") : t("Size")}><span className="field-row"><NumberField value={row.size ?? 64} min={1} max={1000} digits={0} step={4} ariaLabel={row.type === "space" ? t("Height") : t("Size")} onCommit={(size) => change({ size }, "size")} /><span className="form-unit">px</span></span></Field>}
              {row.type === "value" && <Field label={t("Shows")}><SelectField value={row.value ?? ""} options={options(values)} ariaLabel={t("Shows")} onChange={(value) => change({ value })} /></Field>}
              {row.type === "value" && row.value === "relation" && <Field label={t("Faction")}><Choice kind="faction" id={row.faction ?? ""} onPick={(faction) => change({ faction })} /></Field>}
              {row.type === "button" && (
                <>
                  <Field label={t("When pressed")}><SelectField value={row.action ?? ""} options={options(actions)} ariaLabel={t("When pressed")} onChange={(action) => change({ action, target: "" })} /></Field>
                  {row.action === "game" && <Field label={t("Page")}><SelectField value={row.target ?? ""} options={options(pages, t("Choose \u2026"))} ariaLabel={t("Page")} onChange={(target) => change({ target })} /></Field>}
                  {row.action === "menu" && <Field label={t("Menu")} hint={others.length ? undefined : t("Your mod has no other menu yet.")}><SelectField value={row.target ?? ""} options={options(others.map((m) => ({ id: m.id, label: m.title })), t("Choose \u2026"))} ariaLabel={t("Menu")} onChange={(target) => change({ target })} /></Field>}
                  {row.action === "effects" && (
                    <>
                      <Field label={t("Costs")}><span className="field-row"><NumberField value={row.cost ?? 0} min={0} max={1e12} digits={0} step={1000} ariaLabel={t("Costs")} onCommit={(cost) => change({ cost }, "cost")} /><span className="form-unit">Cr</span></span></Field>
                      <Field label=""><Switch checked={!!row.once} label={t("Only once in a game")} onChange={(once) => change({ once })} /></Field>
                      <p className="form-note">{t("What happens, one after the other:")}</p>
                      {effects.map((e, i) => (
                        <div key={i} className="menu-effect" data-effect={i}>
                          <SelectField value={e.type} options={options(effectTypes)} ariaLabel={t("What happens")} onChange={(type) => effect(i, { type: type as Effect["type"], target: "", text: "", amount: type === "relation" ? 0.01 : type === "credits" ? 1000 : 1 })} />
                          {(e.type === "item" || e.type === "relation") && <Choice kind={e.type === "item" ? "item" : "faction"} id={e.target ?? ""} onPick={(target) => effect(i, { target })} />}
                          {e.type === "message" ? <TextField value={e.text ?? ""} ariaLabel={t("Message")} placeholder={t("Message")} onChange={(text) => effect(i, { text }, "text")} />
                            : e.type === "relation" ? (
                              // (the script takes -1 to 1, over orders of magnitude: 0.01 is 10 points, 0.1 is 20)
                              <span className="field-row"><NumberField className="ui-input ui-number menu-amount" value={toPoints(e.amount ?? 0)} min={-30} max={30} digits={0} step={1} ariaLabel={t("Amount")} title={t("In points, counted from a neutral 0. The further the relation already is from it, the less the same amount changes.")} onCommit={(n) => effect(i, { amount: Number(fromPoints(n)) }, "amount")} /><span className="form-unit">{t("Points")}</span></span>
                            ) : (
                              <span className="field-row"><NumberField className="ui-input ui-number menu-amount" value={e.amount ?? 0} min={e.type === "credits" ? -1e12 : -1e6} max={e.type === "credits" ? 1e12 : 1e6} digits={0} step={e.type === "credits" ? 1000 : 1} ariaLabel={t("Amount")} title={t("Less than 0 takes away")} onCommit={(amount) => effect(i, { amount }, "amount")} />{e.type === "credits" && <span className="form-unit">Cr</span>}</span>
                            )}
                          <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={() => change({ effects: effects.filter((_, k) => k !== i) })} />
                        </div>
                      ))}
                      <Button icon={Glyph.Add} data-add-effect onClick={() => change({ effects: [...effects, { type: "credits", amount: 1000 }] })}>{t("Add something that happens")}</Button>
                    </>
                  )}
                </>
              )}
            </Section>
          )}
          <Section title={t("The menu")}>
            <Field label={t("Title")} error={menu.title ? undefined : t("The menu needs a title.")}><TextField value={menu.title} ariaLabel={t("Title")} onChange={(title) => set({ ...menu, title }, "title")} /></Field>
            <Field label={t("Width")}><NumberBar live value={menu.width} min={200} max={1900} digits={0} step={20} unit="px" label={t("Width")} onCommit={(width) => set({ ...menu, width }, "width")} /></Field>
            <Field label="" hint={t("All mods made with X4Kit share one entry there; with several menus it opens a list. Without it the menu opens only from a button of another menu.")}><Switch checked={menu.bar} label={t("In the bar at the top of the screen")} onChange={(bar) => set({ ...menu, bar })} /></Field>
            {menu.bar && <Field label={t("Symbol")}><Choice kind="picture" id={menu.picture} empty={t("The usual one")} onPick={(p) => set({ ...menu, picture: p })} onClear={() => set({ ...menu, picture: "" })} /></Field>}
          </Section>
          {!row && <p className="form-note menu-tip"><span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Info)}</span> {t("Click a row to change it.")}</p>}
        </SidePane>
      </div>
    </div>
  );
}
