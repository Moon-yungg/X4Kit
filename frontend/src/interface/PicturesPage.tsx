// "Pictures": every picture of the interface; one of the mod's own can stand in its place, and new ones be added
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { gameState } from "../game";
import { GameIcon } from "../GameIcon";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { Banner, Button, Checkbox, cx, Dialog, EmptyState, ErrorState, Field, SearchField, Section, SidePane, Skeleton, TextField, toast } from "../ui";
import { uiRequest, useAnswer, type Picture } from "./model";
import { folded } from "../folded";
import "./interface.css";

const kTile = 104, kShown = 64;  // px: one cell of the grid, the picture in it

const pickPicture = () => request<string | null>("dialog.pickFile", { title: t("Choose your picture"), kind: t("Pictures"), patterns: "*.png;*.jpg;*.jpeg;*.bmp;*.dds" });

export function PicturesPage() {
  const { data, error } = useAnswer<Picture[]>("ui.pictures");
  const [query, setQuery] = useState("");
  const [mine, setMine] = useState(false);
  const [chosen, setChosen] = useState("");
  const [busy, setBusy] = useState(false);
  const [adding, setAdding] = useState(false);
  const [name, setName] = useState("");
  const [wide, setWide] = useState(800);
  const box = useRef<HTMLDivElement>(null);
  useEffect(() => {
    if (!box.current) return;
    const watch = new ResizeObserver(([e]) => setWide(e.contentRect.width));
    watch.observe(box.current);
    return () => watch.disconnect();
  }, [data === null]);
  const shown = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    return (data ?? []).filter((p) => (!mine || p.state) && words.every((w) => folded(p.name).includes(w)));
  }, [data, query, mine]);
  const across = Math.max(1, Math.floor(wide / kTile));
  const virtual = useVirtualizer({ count: Math.ceil(shown.length / across), getScrollElement: () => box.current, estimateSize: () => kTile, overscan: 4 });
  const picture = data?.find((p) => p.name === chosen);

  const put = async (target: string) => {
    if (!gameState().project && !(await askForMod())) return false;
    const path = await pickPicture();
    if (!path) return false;
    setBusy(true);
    try {
      await uiRequest("ui.setPicture", { name: target, path });
      toast(t("Saved to your mod"), { severity: "success" });
      setChosen(target);
      return true;
    } catch (e) {
      fail(e as Error);
      return false;
    } finally {
      setBusy(false);
    }
  };
  const back = async (p: Picture) => {
    setBusy(true);
    try {
      await uiRequest("ui.resetPicture", { name: p.name });
    } catch (e) {
      fail(e as Error);
    }
    setBusy(false);
  };
  if (error && !data) return <ErrorState title={t("The pictures could not be read")} error={error} />;
  if (!data) return <Skeleton />;
  const go = (to: number) => {
    if (!shown[to]) return;
    setChosen(shown[to].name);
    virtual.scrollToIndex(Math.floor(to / across));
  };
  const free = /^[a-z][a-z0-9_]*$/.test(name) && !data.some((p) => p.name === name);
  return (
    <div className="entity-page">
      <div className="picture-tools">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search pictures by name")} list={box} />
        <Checkbox checked={mine} onChange={setMine} label={t("Only what your mod changes")} />
        <Button icon={Glyph.Add} onClick={() => setAdding(true)}>{t("New picture")}</Button>
      </div>
      <div className="colour-page">
        <div ref={box} className="picture-grid" role="listbox" aria-label={t("Pictures")} tabIndex={0}
          onKeyDown={(e) => {
            const step = { ArrowRight: 1, ArrowLeft: -1, ArrowDown: across, ArrowUp: -across }[e.key];
            if (!step) return;
            e.preventDefault();
            go(shown.findIndex((p) => p.name === chosen) + step);
          }}>
          {shown.length === 0 && <EmptyState title={mine ? t("Your mod changes nothing here yet") : t("Nothing found")} />}
          <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
            {virtual.getVirtualItems().map((v) => shown.slice(v.index * across, (v.index + 1) * across).map((p, i) => (
              <div key={p.name} role="option" aria-selected={p.name === chosen} data-picture={p.name} title={p.name} className={cx("picture-tile", p.name === chosen && "picture-chosen")}
                style={{ transform: `translate(${i * kTile}px, ${v.start}px)`, width: kTile, height: kTile }} onClick={() => setChosen(p.name)}>
                <GameIcon name={p.name} size={kShown} fallbackGlyph={Glyph.Image} />
                <span className="picture-name">{p.name}</span>
                {p.state && <span className={cx("picture-mark", p.state === "added" && "picture-mark-added")} />}
              </div>
            )))}
          </div>
        </div>
        <SidePane stateKey="uiPictures" fallback={340} min={260} max={560} className="colour-side">
          {!picture ? <EmptyState icon={Glyph.Image} title={t("Choose a picture")} text={t("Then you can put one of your own in its place.")} /> : (
            <Section title={picture.name} hint={t("%1 \u00D7 %2 pixels", picture.width, picture.height)}>
              <div className="picture-large"><GameIcon name={picture.name} size={200} fallbackGlyph={Glyph.Image} /></div>
              {picture.state && <p className="form-note">{picture.state === "added" ? t("New in your mod") : t("Your mod shows its own picture here")}</p>}
              <div className="picture-actions">
                <Button icon={Glyph.Import} variant="primary" disabled={busy} onClick={() => void put(picture.name)}>{picture.state ? t("Another picture") : t("Put your own picture here")}</Button>
                {picture.state && <Button icon={Glyph.Reset} disabled={busy} onClick={() => void back(picture)}>{picture.state === "added" ? t("Remove from mod") : t("Back to the game's picture")}</Button>}
              </div>
              <p className="form-note">{t("Your picture is fitted into the size of the old one; what is left over stays clear. The game tints many symbols in the colour of the place they stand in: white pictures take that colour best.")}</p>
            </Section>
          )}
        </SidePane>
      </div>
      {adding && (
        <Dialog title={t("New picture")} size="narrow" onClose={() => setAdding(false)}
          footer={<><Button onClick={() => setAdding(false)}>{t("Cancel")}</Button><Button variant="primary" disabled={!free || busy} onClick={() => void put(name).then((ok) => ok && (setAdding(false), setName("")))}>{t("Choose a file")}</Button></>}>
          <Field label={t("Name")} error={name && !free ? (data.some((p) => p.name === name) ? t("There is a picture of that name already") : t("Only a-z, 0-9 and _, starting with a letter")) : undefined}>
            <TextField value={name} onChange={setName} autoFocus ariaLabel={t("Name")} />
          </Field>
          <Banner>{t("A new picture shows only where something names it, such as a row of your own menu.")}</Banner>
        </Dialog>
      )}
    </div>
  );
}
