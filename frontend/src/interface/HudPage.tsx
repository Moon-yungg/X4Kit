// "HUD": the game's own displays in flight, moved and resized on a game screen
import { useState } from "react";
import { isDirty, redo, undo } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { NumberBar } from "../NumberBar";
import { fail, saveDocument } from "../shell/documents";
import { Banner, Button, ErrorState, Field, IconButton, NumberField, Section, SidePane, Skeleton, Toolbar } from "../ui";
import { uiRequest } from "./model";
import { useNote } from "./noteState";
import { hudRect, kHud, screenWidth, usePanels, type HudPart, type HudPlace } from "./panels";
import { ScreenStage } from "./ScreenStage";
import "./interface.css";

const still = (p: HudPart) => !p.x && !p.y && p.scale === 1;

// what one sees in the display, by hand: enough to know it again
function Look({ id }: { id: string }) {
  if (id === "radar") return <span className="hud-radar"><span /><span /><span /></span>;
  return (
    <span className="hud-lines">
      {id === "target" ? [t("Name of the target"), t("Hull"), t("Shield")].map((x) => <span key={x}>{x}</span>) : [t("Mission"), t("Next step")].map((x) => <span key={x}>{x}</span>)}
      <span className="hud-foot">{id === "target" ? t("Information") : t("Messages")}</span>
    </span>
  );
}

export function HudPage() {
  const { data, error } = usePanels();
  const { note, set, draft } = useNote<HudPart[]>(kHud, "parts", data?.hud.parts, data);
  const [chosen, setChosen] = useState<string[]>([]);
  const [screen, setScreen] = useState("16:9");
  if (!data || !note) return error ? <ErrorState title={t("The HUD could not be read")} error={error} /> : <Skeleton />;
  const { places, rival, stale } = data.hud;
  const width = screenWidth(screen), off = (width - 1920) / 2;
  const partOf = (id: string): HudPart => note.find((p) => p.id === id) ?? { id, x: 0, y: 0, scale: 1 };
  const change = (ids: string[], f: (p: HudPart) => HudPart, step = "") => {
    // in one order, and without those that are where the game has them, so that going back leaves no change
    const next = places.map((p) => (ids.includes(p.id) ? f(partOf(p.id)) : partOf(p.id))).filter((p) => !still(p));
    set(next, step && `${ids.join()}.${step}`);
  };
  const again = () => uiRequest("ui.saveHud", { parts: data.hud.parts }).catch((e) => fail(e as Error));
  const row = (p: HudPlace) => {
    const part = partOf(p.id), name = t(p.label);
    return (
      <Section key={p.id} title={name} actions={<IconButton icon={Glyph.Reset} label={t("Back to the game's place: %1", name)} disabled={still(part)} onClick={() => change([p.id], () => ({ id: p.id, x: 0, y: 0, scale: 1 }))} />}>
        <Field label={t("To the right")}><span className="field-row"><NumberField value={part.x} min={-4000} max={4000} digits={0} step={5} ariaLabel={`${name}: ${t("To the right")}`} onCommit={(x) => change([p.id], (q) => ({ ...q, x }), "x")} /><span className="form-unit">px</span></span></Field>
        <Field label={t("Down")}><span className="field-row"><NumberField value={part.y} min={-4000} max={4000} digits={0} step={5} ariaLabel={`${name}: ${t("Down")}`} onCommit={(y) => change([p.id], (q) => ({ ...q, y }), "y")} /><span className="form-unit">px</span></span></Field>
        <Field label={t("Size")}><NumberBar live value={Math.round(part.scale * 100)} min={20} max={300} digits={0} step={5} unit="%" label={`${name}: ${t("Size")}`} onCommit={(n) => change([p.id], (q) => ({ ...q, scale: n / 100 }), "scale")} /></Field>
      </Section>
    );
  };
  return (
    <div className="entity-page">
      <Toolbar label="HUD" className="entity-toolbar">
        <Button icon={Glyph.Save} variant="primary" disabled={!isDirty(kHud)} onClick={() => void saveDocument(kHud)}>{t("Save")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!draft.past.length} onClick={() => undo(kHud)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!draft.future.length} onClick={() => redo(kHud)} />
      </Toolbar>
      {stale && !isDirty(kHud) && <Banner severity="warning" action={{ label: t("Make it again"), onClick: () => void again() }}>{t("The game was updated since you moved the HUD. Make the file again, or the game runs with the old one.")}</Banner>}
      {rival && <Banner severity="warning">{t("The mod %1 changes the HUD, too. Only one of the two takes effect in the game.", rival)}</Banner>}
      <div className="colour-page">
        <div className="colour-stage">
          <ScreenStage screen={screen} onScreen={setScreen} chosen={chosen} onChoose={setChosen}
            onMove={(ids, dx, dy, step) => change(ids, (p) => ({ ...p, x: p.x + dx, y: p.y + dy }), step)}
            onResize={(id, r) => change([id], (p) => ({ ...p, scale: Math.min(3, Math.max(0.2, Math.round((r.w / places.find((x) => x.id === id)!.w) * 100) / 100)) }))}
            note={t("Drag a display to move it, its lower right corner to resize it. The places are close, not exact: in the game the displays hang in the cockpit and are slightly tilted.")}
            items={places.map((p) => {
              const r = hudRect(p, partOf(p.id));
              return { id: p.id, name: t(p.label), rect: { ...r, x: r.x + off }, handles: ["se"], content: <span className="hud-look" style={{ width: p.w, height: p.h, transform: `scale(${r.w / p.w})` }}><Look id={p.id} /></span> };
            })} />
        </div>
        <SidePane stateKey="uiHud" fallback={360} min={300} max={600} className="colour-side">
          {places.map(row)}
          <Section title={t("Before you publish it")}>
            <p className="form-note">{t("To move its HUD, the game needs a changed copy of its own script. X4Kit makes that copy from your game. It holds code by Egosoft, and whether it may be passed on is not settled: ask Egosoft before you publish such a mod.")}</p>
            <p className="form-note">{t("After an update of the game the copy has to be made again; X4Kit tells you here.")}</p>
          </Section>
        </SidePane>
      </div>
    </div>
  );
}
