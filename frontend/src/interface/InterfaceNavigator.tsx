// The interface area's side bar: colours, pictures and the mod's own menus
import { useState } from "react";
import { isDirty, kUiColours, dirtyDocs, useDraftVersion } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { GameIcon } from "../GameIcon";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, Dialog, ErrorState, Field, TextField } from "../ui";
import { menuTitle, startMenu } from "./menuState";
import { idFor, menuDoc, useMenus } from "./model";
import "./interface.css";

export function InterfaceNavigator() {
  const { active } = useWorkbench();
  const { data, error } = useMenus();
  const [making, setMaking] = useState(false);
  const [title, setTitle] = useState("");
  useDraftVersion();
  const open = dirtyDocs().filter((d) => d.startsWith("uimenu:")).map((d) => d.slice(7));
  const ids = [...new Set([...(data?.menus ?? []).map((m) => m.id), ...open])];
  const make = () => {
    const id = idFor(title, ids);
    startMenu(id, title.trim());
    openDocument(menuDoc(id));
    setMaking(false);
    setTitle("");
  };
  const page = (doc: string, label: string, icon: number) => (
    <button type="button" data-page={doc} className={cx("nav-kind", active === doc && "nav-kind-active")} onClick={() => openDocument(doc)}>
      <span className="ui-glyph" aria-hidden="true">{glyph(icon)}</span>{label}{isDirty(doc) && " *"}
    </button>
  );
  return (
    <div className="navigator">
      <div className="nav-kinds">
        {page(kUiColours, t("Colours"), Glyph.Color)}
        {page("uipictures", t("Pictures"), Glyph.Image)}
      </div>
      <div className="nav-section menu-list-head"><span>{t("Menus of your mod")}</span>
        <button type="button" className="nav-mine" title={t("New menu")} aria-label={t("New menu")} data-new-menu onClick={() => setMaking(true)}><span className="ui-glyph">{glyph(Glyph.Add)}</span></button>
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
        <Dialog title={t("New menu")} size="narrow" onClose={() => setMaking(false)} footer={<><Button onClick={() => setMaking(false)}>{t("Cancel")}</Button><Button variant="primary" disabled={!title.trim()} onClick={make}>{t("Create")}</Button></>}>
          <Field label={t("Title")}><TextField value={title} onChange={setTitle} autoFocus ariaLabel={t("Title")} onKeyDown={(e) => e.key === "Enter" && title.trim() && make()} /></Field>
        </Dialog>
      )}
    </div>
  );
}
