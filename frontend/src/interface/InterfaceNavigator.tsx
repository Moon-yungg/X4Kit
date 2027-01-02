// The interface area's side bar beside the lists: colours, pictures, the HUD and the mod's own panels and menus
import { useState } from "react";
import { isDirty, kUiColours, dirtyDocs, useDraftVersion } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { GameIcon } from "../GameIcon";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, Dialog, ErrorState, Field, SelectField, TextField } from "../ui";
import { menuTitle, startMenu } from "./menuState";
import { idFor, menuDoc, useMenus } from "./model";
import { kHud, panelDoc, panelTitle, startPanel, usePanels, type Start } from "./panels";
import "./interface.css";

// what has a page and no list
export function ScreenPages() {
  const { active } = useWorkbench();
  useDraftVersion();
  const page = (doc: string, label: string, icon: number) => (
    <button type="button" data-page={doc} className="nav-kind" aria-current={active === doc ? "page" : undefined} onClick={() => openDocument(doc)}>
      <span className="ui-glyph" aria-hidden="true">{glyph(icon)}</span>{label}{isDirty(doc) && " *"}
    </button>
  );
  return (
    <div className="nav-map">
      {page(kUiColours, t("Colours"), Glyph.Color)}
      {page("uipictures", t("Pictures"), Glyph.Image)}
      {page(kHud, t("HUD in flight"), Glyph.Gauge)}
    </div>
  );
}

// the panels and menus the mod brings
export function OwnScreens() {
  const { active } = useWorkbench();
  const { data, error } = useMenus();
  const panels = usePanels();
  const [making, setMaking] = useState<"" | "menu" | "panel">("");
  const [start, setStart] = useState<Start>("ship");
  const [title, setTitle] = useState("");
  useDraftVersion();
  const open = dirtyDocs().filter((d) => d.startsWith("uimenu:")).map((d) => d.slice(7));
  const ids = [...new Set([...(data?.menus ?? []).map((m) => m.id), ...open])];
  const panelIds = [...new Set([...(panels.data?.panels ?? []).map((p) => p.id), ...dirtyDocs().filter((d) => d.startsWith("uipanel:")).map((d) => d.slice(8))])];
  const make = () => {
    const id = idFor(title, making === "panel" ? panelIds : ids);
    if (making === "panel") startPanel(id, title.trim(), start);
    else startMenu(id, title.trim());
    openDocument(making === "panel" ? panelDoc(id) : menuDoc(id));
    setMaking("");
    setTitle("");
  };
  return (
    <div className="own-screens">
      <div className="nav-section menu-list-head"><span>{t("Panels of your mod")}</span>
        <button type="button" className="nav-mine" title={t("New panel")} aria-label={t("New panel")} data-new-panel onClick={() => setMaking("panel")}><span className="ui-glyph">{glyph(Glyph.Add)}</span></button>
      </div>
      {panels.error ? <ErrorState title={t("The panels could not be read")} error={panels.error} /> : panelIds.length === 0 ? <p className="form-note menu-none">{t("None yet. A panel stands freely on the screen while you fly, with texts, bars and values such as hull, money or target.")}</p> : (
        <div className="nav-kinds menu-list">
          {panelIds.map((id) => {
            const doc = panelDoc(id);
            return (
              <button key={id} type="button" data-panel={id} className={cx("nav-kind", active === doc && "nav-kind-active")} onClick={() => openDocument(doc, { preview: true })} onDoubleClick={() => pinDocument(doc)}>
                <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Desktop)}</span>
                <span className="nav-name">{panelTitle(id, panels.data?.panels)}{isDirty(doc) && " *"}</span>
              </button>
            );
          })}
        </div>
      )}
      <div className="nav-section menu-list-head"><span>{t("Menus of your mod")}</span>
        <button type="button" className="nav-mine" title={t("New menu")} aria-label={t("New menu")} data-new-menu onClick={() => setMaking("menu")}><span className="ui-glyph">{glyph(Glyph.Add)}</span></button>
      </div>
      {error ? <ErrorState title={t("The menus could not be read")} error={error} /> : ids.length === 0 ? <p className="form-note menu-none">{t("None yet. A menu of your own can show texts, pictures and values, and its buttons make something happen in the game.")}</p> : (
        <div className="nav-kinds menu-list">
          {ids.map((id) => {
            const doc = menuDoc(id), picture = data?.menus.find((m) => m.id === id)?.picture;
            return (
              <button key={id} type="button" data-menu={id} className={cx("nav-kind", active === doc && "nav-kind-active")} onClick={() => openDocument(doc, { preview: true })} onDoubleClick={() => pinDocument(doc)}>
                {picture ? <GameIcon name={picture} size={18} /> : <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Window)}</span>}
                <span className="nav-name">{menuTitle(id, data?.menus)}{isDirty(doc) && " *"}</span>
              </button>
            );
          })}
        </div>
      )}
      {making && (
        <Dialog title={making === "panel" ? t("New panel") : t("New menu")} size="narrow" onClose={() => setMaking("")} footer={<><Button onClick={() => setMaking("")}>{t("Cancel")}</Button><Button variant="primary" disabled={!title.trim()} onClick={make}>{t("Create")}</Button></>}>
          <Field label={making === "panel" ? t("Name") : t("Title")}><TextField value={title} onChange={setTitle} autoFocus ariaLabel={making === "panel" ? t("Name") : t("Title")} onKeyDown={(e) => e.key === "Enter" && title.trim() && make()} /></Field>
          {making === "panel" && <Field label={t("Starts with")}><SelectField value={start} ariaLabel={t("Starts with")} onChange={(s) => setStart(s as Start)} options={[{ value: "ship", label: t("Ship, hull and shield") }, { value: "player", label: t("Name, sector and money") }, { value: "empty", label: t("Nothing") }]} /></Field>}
        </Dialog>
      )}
    </div>
  );
}
