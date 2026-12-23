// An own menu being edited: the whole menu is one draft value, so undo, "*" and Save work as in every other document
import { useEffect } from "react";
import { draftOf, endStep, forgetSaved, isDirty, justSaved, registerSaver, setField, useDraft } from "../entities/drafts";
import { textValue } from "../entities/model";
import { t } from "../i18n";
import { menuDoc, uiRequest, useMenus, type Menu } from "./model";

registerSaver("uimenu", (_, changes) => uiRequest("ui.saveMenu", { menu: JSON.parse(changes.menu.text) }));

const written = (m: Menu) => {
  const { event: _, ...menu } = m;
  return JSON.stringify(menu);
};

let typing = { doc: "", step: "" };

export function useMenu(id: string) {
  const doc = menuDoc(id);
  const draft = useDraft(doc);
  const { data, error } = useMenus();
  const stored = data?.menus.find((m) => m.id === id);
  useEffect(() => void forgetSaved(doc), [data, doc]);
  // what was just saved shows until the game is read again with it
  const saved = justSaved(doc)?.menu?.text ?? (stored && written(stored));
  const text = draft.changes.menu?.text ?? saved;
  const menu = text ? (JSON.parse(text) as Menu) : null;
  return {
    menu, stored, error, pages: data?.pages ?? [], others: (data?.menus ?? []).filter((m) => m.id !== id), loading: !data,
    // `step`: what is being typed in; typing on in one field is one undo step
    set: (next: Menu, step = "") => {
      if (!step || typing.doc !== doc || typing.step !== step) endStep(doc);
      typing = { doc, step };
      setField(doc, "menu", textValue(written(next)), textValue(stored ? written(stored) : ""));
    },
  };
}

export function startMenu(id: string, title: string): void {
  const doc = menuDoc(id);
  forgetSaved(doc);
  if (isDirty(doc)) return;
  const menu: Menu = { id, title, picture: "", width: 600, bar: true, rows: [{ id: "r1", type: "text", text: "" }, { id: "r2", type: "button", text: t("Close"), action: "close" }] };
  setField(doc, "menu", textValue(written(menu)), textValue(""));
}
export const menuTitle = (id: string, menus: Menu[] | undefined): string => {
  const text = draftOf(menuDoc(id)).changes.menu?.text;
  return (text ? (JSON.parse(text) as Menu).title : menus?.find((m) => m.id === id)?.title) || id;
};
