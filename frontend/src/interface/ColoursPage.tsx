// "Colours": sample screens in the game's colours beside the editor of the place one clicked. Edits are the drafts of
// the entities behind it (a palette colour, a place), so Save, undo and "My mod" work as everywhere
import { useMemo, useRef, useState } from "react";
import { useVirtualizer } from "@tanstack/react-virtual";
import { discard, entityDoc, isDirty, kUiColours, redo, tableDoc, tableSteps, undo } from "../entities/drafts";
import { EntityPicker } from "../entities/EntityPicker";
import { openDocument } from "../shell/workbench";
import { askForMod } from "../shell/ModDialogs";
import { fail, saveDocument } from "../shell/documents";
import { gameState } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { NumberBar } from "../NumberBar";
import { useViewState } from "../services/viewState";
import { Button, ColorField, cx, EmptyState, ErrorState, Field, IconButton, NumberField, SearchField, Section, SidePane, Skeleton, Tabs, toast, Toolbar, ToolbarSpacer, useRowHeight } from "../ui";
import { CockpitPreview, MapPreview, MenuPreview } from "./ColourPreview";
import { css, setColour, setPlace, useColours, type Colour, type Colours } from "./colours";
import { fromHex, toHex, uiRequest } from "./model";
import { folded } from "../folded";
import "./interface.css";

function PlaceList({ colours, chosen, onChoose }: { colours: Colours; chosen: string; onChoose: (id: string) => void }) {
  const [query, setQuery] = useState("");
  const box = useRef<HTMLDivElement>(null);
  const height = useRowHeight();
  const rows = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    return [...(colours.places?.values() ?? [])].map((r) => ({ id: r.id, group: t(r.groupName) }))
      .filter((r) => words.every((w) => folded(`${r.id} ${r.group}`).includes(w)))
      .sort((a, b) => a.group.localeCompare(b.group) || a.id.localeCompare(b.id));
  }, [colours.places, query]);
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  return (
    <div className="colour-list">
      <SearchField value={query} onChange={setQuery} placeholder={t("Search all places")} list={box} />
      <div ref={box} className="colour-rows" role="listbox" aria-label={t("Coloured places")} tabIndex={0}
        onKeyDown={(e) => {
          const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
          const to = rows.findIndex((r) => r.id === chosen) + step;
          if (!step || !rows[to]) return;
          e.preventDefault();
          onChoose(rows[to].id);
          virtual.scrollToIndex(to);
        }}>
        <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
          {virtual.getVirtualItems().map((v) => {
            const r = rows[v.index];
            const dirty = isDirty(entityDoc("uiplace", r.id)) || isDirty(entityDoc("colour", colours.ref(r.id)));
            return (
              <div key={r.id} role="option" aria-selected={r.id === chosen} data-row={r.id} className={cx("nav-row", r.id === chosen && "nav-row-active")} title={r.group}
                style={{ transform: `translateY(${v.start}px)`, height: v.size }} onClick={() => onChoose(r.id)}>
                <span className="colour-swatch" style={{ backgroundColor: css(colours.of(r.id)) }} />
                <span className="nav-name">{r.id}{dirty && " *"}</span>
              </div>
            );
          })}
        </div>
      </div>
    </div>
  );
}

function PlaceEditor({ place, colours, onChoose }: { place: string; colours: Colours; onChoose: (id: string) => void }) {
  const [picking, setPicking] = useState(false);
  // the shared colour this place just left: until the game is read again it is still shown, and not to be changed by mistake
  const [left, setLeft] = useState("");
  const row = colours.places?.get(place), id = colours.ref(place), palette = colours.palette?.get(id), c = colours.colour(id);
  if (!row) return <EmptyState icon={Glyph.Paint} title={t("Click something in the picture")} text={t("Or choose one of all places below.")} />;
  const others = colours.usedBy(id).filter((p) => p !== place);
  const busy = left !== "" && left === id;
  const own = async () => {
    // saved at once: the new colour is a new entry of the mod, as a copy of an entity is
    if (!c || (!gameState().project && !(await askForMod()))) return;
    setLeft(id);
    try {
      const pending = entityDoc("uiplace", place);
      await uiRequest("ui.placeColour", { place, ...c });
      discard(pending);
      toast(t("%1 now has a colour of its own", place), { severity: "success" });
    } catch (e) {
      setLeft("");
      fail(e as Error);
    }
  };
  const change = (next: Partial<Colour>) => palette && setColour(palette, next);
  return (
    <fieldset className="colour-form" disabled={busy}><Section title={place} hint={t(row.groupName)}>
      {!palette || !c ? <p className="form-warning">{t("The palette has no colour %1.", id)}</p> : (
        <>
          <Field label={t("Colour")}><span className="field-row"><ColorField value={toHex(c)} onChange={(hex) => change(fromHex(hex))} ariaLabel={t("Colour")} showThemeColor={false} />
            {([["r", t("Red")], ["g", t("Green")], ["b", t("Blue")]] as const).map(([k, name]) => <NumberField key={k} className="ui-input colour-number" value={c[k]} min={0} max={255} digits={0} step={1} ariaLabel={name} title={name} onCommit={(n) => change({ [k]: n })} />)}</span>
          </Field>
          {/* (the file counts 0 to 255: one decimal tells each of them apart) */}
          <Field label={t("Opacity")}><NumberBar live label={t("Opacity")} min={0} max={100} step={1} unit="%" value={Math.round(c.a / 0.255) / 10} onCommit={(a) => change({ a: Math.round(a * 2.55) })} /></Field>
          <Field label={t("Glow")}><NumberBar live label={t("Glow")} min={0} max={100} digits={0} step={5} unit="%" value={Math.round(c.glow * 100)} onCommit={(g) => change({ glow: g / 100 })} /></Field>
        </>
      )}
      <Field label={t("Palette colour")}>
        <span className="field-row"><span className="colour-ref"><span className="colour-swatch" style={{ backgroundColor: css(c) }} />{id}</span>
        <Button onClick={() => setPicking(true)}>{t("Take another")}</Button></span>
      </Field>
      {others.length > 0 && (
        <div className="colour-shared">
          <p className="form-note">{others.length === 1 ? t("One other place shows this colour and changes with it:") : t("%1 other places show this colour and change with it:", others.length)}</p>
          <div className="colour-others">
            {others.slice(0, 12).map((p) => <button key={p} type="button" className="colour-other" onClick={() => onChoose(p)}>{p}</button>)}
            {others.length > 12 && <span className="form-note">{t("and %1 more", others.length - 12)}</span>}
          </div>
          <Button icon={Glyph.Unlink} disabled={busy || !c} onClick={() => void own()}>{t("A colour of its own for this place")}</Button>
        </div>
      )}
      {picking && (
        <EntityPicker kind="colour" current={id} onCancel={() => setPicking(false)} onPick={(next) => {
          setPlace(row, next);
          setPicking(false);
        }} />
      )}
    </Section></fieldset>
  );
}

export function ColoursPage() {
  const colours = useColours();
  const [tab, setTab] = useViewState("uiColourPreview", "menu");
  const [place, setPlaceId] = useState("");
  const dirty = isDirty(kUiColours), steps = tableSteps(kUiColours);
  if (colours.error && !colours.ready) return <ErrorState title={t("The colours could not be read")} error={colours.error} />;
  if (!colours.ready) return <Skeleton />;
  const paint = { colours, chosen: place, onChoose: setPlaceId };
  return (
    <div className="entity-page">
      <Toolbar label={t("Colours")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant="primary" disabled={!dirty} onClick={() => void saveDocument(kUiColours)}>{t("Save")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!steps.undo} onClick={() => undo(kUiColours)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!steps.redo} onClick={() => redo(kUiColours)} />
        <IconButton icon={Glyph.Table} label={t("Compare: %1", t("Colours"))} onClick={() => openDocument(tableDoc("colour"))} />
        <ToolbarSpacer />
        <Button icon={Glyph.Discard} disabled={!dirty} onClick={() => discard(kUiColours)}>{t("Discard")}</Button>
      </Toolbar>
      <div className="colour-page">
        <div className="colour-stage">
          <Tabs label={t("Preview")} active={tab} onChange={setTab} tabs={[{ id: "menu", label: t("Menu") }, { id: "cockpit", label: t("Cockpit") }, { id: "map", label: t("Map") }]} />
          <div className="colour-preview">{tab === "cockpit" ? <CockpitPreview {...paint} /> : tab === "map" ? <MapPreview {...paint} /> : <MenuPreview {...paint} />}</div>
          <p className="form-note">{t("A sample, not a picture of the game: glow and shapes are only close. A player's own colours in the game's options go before those of a mod.")}</p>
        </div>
        <SidePane stateKey="uiColours" fallback={380} min={300} max={620} className="colour-side">
          <PlaceEditor key={place} place={place} colours={colours} onChoose={setPlaceId} />
          <PlaceList colours={colours} chosen={place} onChoose={setPlaceId} />
        </SidePane>
      </div>
    </div>
  );
}
