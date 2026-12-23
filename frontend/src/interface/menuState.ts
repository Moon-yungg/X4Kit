// An own menu being edited
import { registerSaver } from "../entities/drafts";
import { t } from "../i18n";
import { menuDoc, uiRequest, useMenus, type Menu } from "./model";
import { draftNote, startNote, useNote } from "./noteState";

registerSaver("uimenu", (_, changes) => uiRequest("ui.saveMenu", { menu: JSON.parse(changes.menu.text) }));

const plain = ({ event: _, ...menu }: Menu): Menu => menu;

export function useMenu(id: string) {
  const { data, error } = useMenus();
  const stored = data?.menus.find((m) => m.id === id);
  const { note, set } = useNote<Menu>(menuDoc(id), "menu", stored && plain(stored), data);
  return { menu: note, stored, error, pages: data?.pages ?? [], others: (data?.menus ?? []).filter((m) => m.id !== id), loading: !data, set: (next: Menu, step = "") => set(plain(next), step) };
}

export const startMenu = (id: string, title: string) =>
  startNote<Menu>(menuDoc(id), "menu", { id, title, picture: "", width: 600, bar: true, rows: [{ id: "r1", type: "text", text: "" }, { id: "r2", type: "button", text: t("Close"), action: "close" }] });
export const menuTitle = (id: string, menus: Menu[] | undefined): string =>
  (draftNote<Menu>(menuDoc(id), "menu") ?? menus?.find((m) => m.id === id))?.title || id;
