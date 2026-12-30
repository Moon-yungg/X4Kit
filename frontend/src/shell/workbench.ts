// The workbench's state: the active area, which side parts are open, and the document tabs (dockview's api)
import type { DockviewApi } from "dockview-react";
import { useSyncExternalStore } from "react";
import { Glyph } from "../icons";
import { readView, writeView } from "../services/viewState";
import { forgotten, stepped, visited, type TabHistory } from "./tabHistory";

export interface Area {
  id: string;
  label: string;  // catalog key
  glyph: number;
}
// task areas, not files; "files" is the expert's way to the XML and stands last
export const areas: Area[] = [
  { id: "economy", label: "Economy", glyph: Glyph.Money },
  { id: "ships", label: "Ships and equipment", glyph: Glyph.Ship },
  { id: "stations", label: "Stations", glyph: Glyph.Factory },
  { id: "universe", label: "Universe", glyph: Glyph.Planet },
  { id: "missions", label: "Missions", glyph: Glyph.Quest },
  { id: "factions", label: "Factions and diplomacy", glyph: Glyph.Flag },
  { id: "jobs", label: "Jobs", glyph: Glyph.Timer },
  { id: "characters", label: "NPCs", glyph: Glyph.People },
  { id: "scripts", label: "Scripts", glyph: Glyph.Code },
  { id: "gamestarts", label: "Game starts", glyph: Glyph.Play },
  { id: "interface", label: "Interface", glyph: Glyph.Window },
  { id: "reports", label: "Reports", glyph: Glyph.Gauge },
  { id: "basics", label: "Basic data", glyph: Glyph.List },
  { id: "mod", label: "My mod", glyph: Glyph.Project },
  { id: "files", label: "Game files", glyph: Glyph.Folder },
];

interface State {
  area: string;
  navigator: boolean;
  panel: boolean;
  active: string;  // the document tab in front
  preview: string;  // the preview tab (a single click), replaced by the next one
  open: string[];
}
let state: State = {
  area: readView("area", "economy"),
  navigator: readView("navigator", true),
  panel: readView("panel", false),
  active: "",
  preview: "",
  open: [],
};
const listeners = new Set<() => void>();
export function setWorkbench(next: Partial<State>) {
  state = { ...state, ...next };
  for (const k of ["area", "navigator", "panel"] as const) if (k in next) writeView(k, state[k]);
  listeners.forEach((l) => l());
}
export const workbench = () => state;
export const useWorkbench = () =>
  useSyncExternalStore((l) => {
    listeners.add(l);
    return () => {
      listeners.delete(l);
    };
  }, () => state);

// the tab in front stays in sight in its row, also when names arrive later or the window gets narrower
let looking = 0;
function showActiveTab() {
  cancelAnimationFrame(looking);
  looking = requestAnimationFrame(() => {
    for (const row of document.querySelectorAll(".shell-dock .dv-tabs-container")) {
      const tab = row.querySelector(".dv-active-tab");
      if (!tab) continue;
      const r = row.getBoundingClientRect(), a = tab.getBoundingClientRect();
      if (a.left < r.left || a.width > r.width) row.scrollLeft += a.left - r.left;
      else if (a.right > r.right) row.scrollLeft += a.right - r.right;
    }
  });
}

let dock: DockviewApi | null = null;
let been: TabHistory = { list: [], at: -1 };
let replacing = "";  // the preview that makes way for the next one: going back opens it again
// the tab looked at before, or the one after it; false: there is none
export function stepTab(by: -1 | 1): boolean {
  const to = stepped(been, by);
  if (!to || !dock) return false;
  been = to;
  const id = to.list[to.at];
  openDocument(id, { preview: !dock.getPanel(id) });
  return true;
}
export const resetTabHistory = () => {
  been = visited({ list: [], at: -1 }, dock?.activePanel?.id ?? "");
};
export function setDock(api: DockviewApi) {
  dock = api;
  const sync = () => setWorkbench({ active: api.activePanel?.id ?? "", open: api.panels.map((p) => p.id) });
  // (a name is read from the game after its tab is there)
  const watch = new ResizeObserver(showActiveTab);
  let watched: Element | null = null;
  const follow = () => {
    showActiveTab();
    const tab = document.querySelector(".shell-dock .dv-active-group .dv-active-tab");
    if (tab === watched) return;
    watch.disconnect();
    watched = tab;
    if (!tab) return;
    watch.observe(tab);
    if (tab.parentElement) watch.observe(tab.parentElement);
  };
  api.onDidActivePanelChange(() => {
    sync();
    been = visited(been, api.activePanel?.id ?? "");
    requestAnimationFrame(follow);
  });
  api.onDidAddPanel(sync);
  api.onDidRemovePanel((p) => {
    sync();
    if (p.id !== replacing) been = visited(forgotten(been, p.id), api.activePanel?.id ?? "");
    // the last tab closed: the start page instead of an empty window
    setTimeout(() => !api.panels.length && openDocument("start"));
  });
}
export const dockApi = () => dock;

// opens a document or brings its tab to the front; `preview`: the tab the next preview replaces
export function openDocument(id: string, options: { preview?: boolean; params?: Record<string, unknown> } = {}) {
  if (!dock) return;
  const existing = dock.getPanel(id);
  if (existing) {
    if (!options.preview && state.preview === id) setWorkbench({ preview: "" });
    existing.api.setActive();
    return;
  }
  const old = options.preview && state.preview ? dock.getPanel(state.preview) : undefined;
  dock.addPanel({ id, component: id.split(":")[0], tabComponent: "document", params: { id, ...options.params } });
  setWorkbench({ preview: options.preview ? id : state.preview });
  replacing = old?.id ?? "";
  old?.api.close();
  replacing = "";
}
export const pinDocument = (id: string) => state.preview === id && setWorkbench({ preview: "" });
export const closeDocument = (id: string) => dock?.getPanel(id)?.api.close();
export function selectArea(id: string) {
  setWorkbench(state.area === id && state.navigator ? { navigator: false } : { area: id, navigator: true });
  if (id === "universe") openDocument("map");  // one works on this area in the map first
}
