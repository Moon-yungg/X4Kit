// "Own panel": parts placed freely on a game screen, beside the form of the one that is chosen
import { useState, type ReactNode } from "react";
import { discard, isDirty, redo, undo, useDraft } from "../entities/drafts";
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { NumberBar } from "../NumberBar";
import { fail, saveDocument } from "../shell/documents";
import { askRemoval } from "../shell/questions";
import { closeDocument } from "../shell/workbench";
import { Button, ColorField, cx, EmptyState, ErrorState, Field, IconButton, NumberField, Section, SelectField, SidePane, Skeleton, Switch, TextField, toast, Toolbar, ToolbarSpacer } from "../ui";
import { Choice } from "./MenuPage";
import { uiRequest } from "./model";
import { bounds, boxOf, fontPixels, freeId, hudRect, kLine, newPart, panelDoc, samples, screenWidth, share, shift, usePanel, type HudPart, type HudPlace, type PanelPart, type PartType, type Side } from "./panels";
import { ScreenStage } from "./ScreenStage";
import "./interface.css";

const partTypes: { id: PartType; label: string; glyph: number }[] = [
  { id: "text", label: "Text or value", glyph: Glyph.Document },
  { id: "bar", label: "Bar", glyph: Glyph.Gauge },
  { id: "box", label: "Filled area", glyph: Glyph.Stop },
  { id: "picture", label: "Picture", glyph: Glyph.Image },
];
const sides: { id: Side; label: string }[] = [
  { id: "left", label: "To the left edge" },
  { id: "centre", label: "To the middle of the screen" },
  { id: "right", label: "To the right edge" },
];
const aligns: { id: Side; label: string }[] = [
  { id: "left", label: "Left" },
  { id: "centre", label: "Centred" },
  { id: "right", label: "Right" },
];

export function HudOutlines({ places, parts, width }: { places: HudPlace[]; parts: HudPart[]; width: number }) {
  return (
    <>
      {places.map((p) => {
        const r = hudRect(p, parts.find((x) => x.id === p.id));
        return <span key={p.id} className="stage-hud" style={{ left: r.x + (width - 1920) / 2, top: r.y, width: r.w, height: r.h }}>{t(p.label)}</span>;
      })}
    </>
  );
}

function look(p: PanelPart): ReactNode {
  const opacity = p.opacity / 100;
  if (p.type === "box") return <span className="part-fill" style={{ background: p.colour, opacity }} />;
  if (p.type === "bar")
    return (
      <>
        {p.back && <span className="part-fill" style={{ background: p.back, opacity }} />}
        <span className="part-fill" style={{ background: p.colour, opacity, width: `${share(p.value)}%` }} />
      </>
    );
  if (p.type === "picture") return p.picture ? <span className="part-picture" style={{ opacity }}><GameIcon name={p.picture} size={Math.max(p.w, p.h)} fallbackGlyph={Glyph.Image} /></span> : <span className="part-missing">{t("No picture yet")}</span>;
  const words = [p.text, p.value && samples[p.value]].filter(Boolean).join(" ");
  return <span className="part-text" style={{ color: p.colour, opacity: words ? opacity : 0.5, fontSize: fontPixels(p.size ?? 18), lineHeight: kLine, textAlign: p.align === "centre" ? "center" : p.align ?? "left" }}>{words || t("No text yet")}</span>;
}

export function PanelPage({ id }: { id: string }) {
  const doc = panelDoc(id);
  const { panel, stored, data, error, set } = usePanel(id);
  const draft = useDraft(doc);
  const [chosen, setChosen] = useState<string[]>([]);
  const [screen, setScreen] = useState("16:9");
  if (!panel) return error ? <ErrorState title={t("The panel could not be read")} error={error} /> : !data ? <Skeleton /> : <EmptyState title={t("This panel is not in your mod any more")} />;

  const values = data?.values ?? [];
  const width = screenWidth(screen), off = shift(panel.side, width);
  const nameOf = (p: PanelPart) => (p.type === "text" && p.text) || (p.value && t(values.find((v) => v.id === p.value)?.label ?? p.value)) || (p.type === "picture" && p.picture) || t(partTypes.find((x) => x.id === p.type)!.label);
  const picked = panel.items.filter((p) => chosen.includes(p.id));
  const part = picked.length === 1 ? picked[0] : undefined, index = part ? panel.items.indexOf(part) : -1;
  const all = bounds(panel.items.map(boxOf));
  const patch = (ids: string[], f: (p: PanelPart) => PanelPart, step = "") => set({ ...panel, items: panel.items.map((p) => (ids.includes(p.id) ? f(p) : p)) }, step);
  const change = (next: Partial<PanelPart>, step = "") => part && patch([part.id], (p) => ({ ...p, ...next }), step && `${part.id}.${step}`);
  const shifted = (ids: string[], dx: number, dy: number, step = "") => patch(ids, (p) => ({ ...p, x: p.x + dx, y: p.y + dy }), step && `${ids.join()}.${step}`);
  const add = (type: PartType) => {
    const made = newPart(panel.items, type);
    set({ ...panel, items: [...panel.items, made] });
    setChosen([made.id]);
  };
  const remove = () => {
    set({ ...panel, items: panel.items.filter((p) => !chosen.includes(p.id)) });
    setChosen([]);
  };
  const duplicate = () => {
    const items = [...panel.items], made: string[] = [];
    for (const p of picked) {
      const copy = { ...p, id: freeId(items), x: p.x + 20, y: p.y + 20 };
      items.push(copy);
      made.push(copy.id);
    }
    set({ ...panel, items });
    setChosen(made);
  };
  const swap = (by: number) => {
    const items = [...panel.items];
    [items[index], items[index + by]] = [items[index + by], items[index]];
    set({ ...panel, items });
  };
  const removePanel = async () => {
    if (stored && !(await askRemoval(panel.title || id))) return;
    try {
      if (stored) await uiRequest("ui.removePanel", { id });
      discard(doc);
      closeDocument(doc);
      toast(t("Removed from your mod"), { severity: "success" });
    } catch (e) {
      fail(e as Error);
    }
  };
  const number = (key: "x" | "y" | "w" | "h", label: string) => part && (
    <Field label={label}><span className="field-row"><NumberField value={part[key]} min={key === "w" || key === "h" ? 1 : -10000} max={10000} digits={0} step={1} ariaLabel={label} onCommit={(n) => change({ [key]: n }, key)} /><span className="form-unit">px</span></span></Field>
  );
  const shown = values.filter((v) => part?.type !== "bar" || v.percent);
  return (
    <div className="entity-page">
      <Toolbar label={t("The panel")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant="primary" disabled={!isDirty(doc)} onClick={() => void saveDocument(doc)}>{t("Save")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(doc)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(doc)} />
        <ToolbarSpacer />
        <Button icon={Glyph.Delete} onClick={() => void removePanel()}>{t("Remove from mod")}</Button>
      </Toolbar>
      <div className="colour-page">
        <div className="colour-stage">
          <div className="menu-add" role="group" aria-label={t("Add")}>
            <span className="form-note">{t("Add")}</span>
            {partTypes.map((p) => <Button key={p.id} icon={p.glyph} data-add={p.id} onClick={() => add(p.id)}>{t(p.label)}</Button>)}
          </div>
          <ScreenStage screen={screen} onScreen={setScreen} chosen={chosen} onChoose={setChosen} onMove={shifted} onDelete={remove}
            onResize={(id, r) => patch([id], (p) => ({ ...p, x: Math.round(r.x - off), w: Math.round(r.w), ...(p.type === "text" ? {} : { y: Math.round(r.y), h: Math.round(r.h) }) }))}
            behind={data && <HudOutlines places={data.hud.places} parts={data.hud.parts} width={width} />}
            note={t("Values stand in for those of the game. The dashed fields show roughly where the game has its own displays.")}
            items={panel.items.map((p) => {
              const r = boxOf(p);
              return { id: p.id, name: nameOf(p), rect: { ...r, x: r.x + off }, angle: p.type === "text" ? 0 : p.angle, handles: p.type === "text" ? ["w", "e"] : ["nw", "n", "ne", "e", "se", "s", "sw", "w"], content: look(p) };
            })} />
        </div>
        <SidePane stateKey="uiPanel" fallback={380} min={320} max={640} className="colour-side">
          {part && (
            <Section title={t(partTypes.find((p) => p.id === part.type)!.label)} actions={
              <>
                <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={duplicate} />
                <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={remove} />
              </>
            }>
              {part.type === "text" && <Field label={t("Text")}><TextField value={part.text ?? ""} ariaLabel={t("Text")} onChange={(text) => change({ text }, "text")} /></Field>}
              {(part.type === "text" || part.type === "bar") && (
                <Field label={part.type === "text" ? t("Value behind it") : t("Shows")} hint={part.value?.startsWith("target") ? t("Hidden while nothing is targeted.") : part.value === "speed" ? t("Not tried in the game yet.") : undefined}>
                  <SelectField value={part.value ?? ""} options={[...(part.type === "text" ? [{ value: "", label: t("None") }] : []), ...shown.map((v) => ({ value: v.id, label: t(v.label) }))]} ariaLabel={part.type === "text" ? t("Value behind it") : t("Shows")} onChange={(value) => change({ value })} />
                </Field>
              )}
              {part.value === "relation" && <Field label={t("Faction")}><Choice kind="faction" id={part.faction ?? ""} onPick={(faction) => change({ faction })} /></Field>}
              {part.type === "picture" && <Field label={t("Picture")} hint={t("Not tried in the game yet.")}><Choice kind="picture" id={part.picture ?? ""} onPick={(picture) => change({ picture })} /></Field>}
              {part.type === "text" && <Field label={t("Font size")}><span className="field-row"><NumberField value={part.size ?? 18} min={6} max={200} digits={0} step={1} ariaLabel={t("Font size")} onCommit={(size) => change({ size }, "size")} /><span className="form-unit">pt</span></span></Field>}
              {part.type === "text" && <Field label={t("Alignment")}><SelectField value={part.align ?? "left"} options={aligns.map((a) => ({ value: a.id, label: t(a.label) }))} ariaLabel={t("Alignment")} onChange={(align) => change({ align: align as Side })} /></Field>}
              <Field label={part.type === "picture" ? t("Tint") : t("Colour")}><ColorField value={part.colour} ariaLabel={part.type === "picture" ? t("Tint") : t("Colour")} showThemeColor={false} onChange={(colour) => change({ colour }, "colour")} /></Field>
              {part.type === "bar" && <Field label={t("Background")}><span className="field-row"><Switch checked={!!part.back} label="" onChange={(on) => change({ back: on ? "#283c50" : "" })} />{part.back && <ColorField value={part.back} ariaLabel={t("Background")} showThemeColor={false} onChange={(back) => change({ back }, "back")} />}</span></Field>}
              <Field label={t("Opacity")}><NumberBar live value={part.opacity} min={0} max={100} digits={0} step={5} unit="%" label={t("Opacity")} onCommit={(opacity) => change({ opacity }, "opacity")} /></Field>
              {number("x", t("From the left"))}
              {number("y", t("From the top"))}
              {number("w", t("Width"))}
              {part.type !== "text" && number("h", t("Height"))}
              {part.type !== "text" && <Field label={t("Turned")}><NumberBar live value={part.angle ?? 0} min={-360} max={360} from={-180} to={180} digits={0} step={5} unit={"\u00B0"} label={t("Turned")} onCommit={(angle) => change({ angle }, "angle")} /></Field>}
            </Section>
          )}
          {picked.length > 1 && (
            <Section title={t("%1 parts chosen", String(picked.length))} actions={
              <>
                <IconButton icon={Glyph.Duplicate} label={t("Duplicate")} onClick={duplicate} />
                <IconButton icon={Glyph.Delete} label={t("Remove")} onClick={remove} />
              </>
            }><p className="form-note">{t("They move together, with the mouse or the arrow keys.")}</p></Section>
          )}
          <Section title={t("The panel")}>
            <Field label={t("Name")} hint={t("Only here in X4Kit; the game does not show it.")} error={panel.title ? undefined : t("The panel needs a name.")}><TextField value={panel.title} ariaLabel={t("Name")} onChange={(title) => set({ ...panel, title }, "title")} /></Field>
            <Field label={t("Shown")} error={panel.flight || panel.foot || panel.menus ? undefined : t("Choose at least one.")}>
              <div className="panel-shown">
                <Switch checked={panel.flight} label={t("While flying")} onChange={(flight) => set({ ...panel, flight })} />
                <Switch checked={panel.foot} label={t("On foot")} onChange={(foot) => set({ ...panel, foot })} />
                <Switch checked={panel.menus} label={t("Over menus and the map")} onChange={(menus) => set({ ...panel, menus })} />
              </div>
            </Field>
            <Field label={t("Keeps its distance")} hint={t("On wider or narrower screens. Try it with the shape of the screen below the picture.")}><SelectField value={panel.side} options={sides.map((s) => ({ value: s.id, label: t(s.label) }))} ariaLabel={t("Keeps its distance")} onChange={(side) => set({ ...panel, side: side as Side })} /></Field>
            {panel.items.length > 0 && (
              <>
                <Field label={t("From the left")}><span className="field-row"><NumberField value={all.x} min={-10000} max={10000} digits={0} step={1} ariaLabel={t("The panel, from the left")} onCommit={(x) => shifted(panel.items.map((p) => p.id), x - all.x, 0, "all")} /><span className="form-unit">px</span></span></Field>
                <Field label={t("From the top")}><span className="field-row"><NumberField value={all.y} min={-10000} max={10000} digits={0} step={1} ariaLabel={t("The panel, from the top")} onCommit={(y) => shifted(panel.items.map((p) => p.id), 0, y - all.y, "all")} /><span className="form-unit">px</span></span></Field>
              </>
            )}
          </Section>
          <Section title={t("Parts")} actions={
            <>
              <Button disabled={!panel.items.length} onClick={() => setChosen(panel.items.map((p) => p.id))}>{t("Choose all")}</Button>
              <IconButton icon={Glyph.Up} label={t("Further to the front")} disabled={!part || index === panel.items.length - 1} onClick={() => swap(1)} />
              <IconButton icon={Glyph.Up} className="menu-down" label={t("Further to the back")} disabled={!part || index === 0} onClick={() => swap(-1)} />
            </>
          }>
            {panel.items.length === 0 ? <p className="form-note">{t("Nothing yet. Add a text, a bar, a filled area or a picture above.")}</p> : (
              <div className="part-list">
                {/* the front first, as one looks at it */}
                {[...panel.items].reverse().map((p) => (
                  <button key={p.id} type="button" data-part-row={p.id} aria-pressed={chosen.includes(p.id)} className={cx("part-row", chosen.includes(p.id) && "part-row-chosen")}
                    onClick={(e) => setChosen(e.ctrlKey || e.shiftKey ? (chosen.includes(p.id) ? chosen.filter((c) => c !== p.id) : [...chosen, p.id]) : [p.id])}>
                    <span className="ui-glyph" aria-hidden="true">{glyph(partTypes.find((x) => x.id === p.type)!.glyph)}</span>
                    <span>{nameOf(p)}</span>
                    <span className="part-colour" style={{ background: p.colour }} />
                  </button>
                ))}
              </div>
            )}
          </Section>
        </SidePane>
      </div>
    </div>
  );
}
