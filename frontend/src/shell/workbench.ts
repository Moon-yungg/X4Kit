// The workbench's state: the active area, which side parts are open, and the document tabs (dockview's api)
import type { DockviewApi } from "dockview-react";
import { useSyncExternalStore } from "react";
import { Glyph } from "../icons";
import { readView, writeView } from "../services/viewState";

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
  { id: "factions", label: "Factions", glyph: Glyph.Flag },
  { id: "jobs", label: "Jobs", glyph: Glyph.Timer },
  { id: "characters", label: "NPCs", glyph: Glyph.People },
  { id: "scripts", label: "Scripts", glyph: Glyph.Code },
  { id: "gamestarts", label: "Game starts", glyph: Glyph.Play },
  { id: "interface", label: "Interface", glyph: Glyph.Window },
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

let dock: DockviewApi | null = null;
export function setDock(api: DockviewApi) {
  dock = api;
  const sync = () => setWorkbench({ active: api.activePanel?.id ?? "", open: api.panels.map((p) => p.id) });
  api.onDidActivePanelChange(sync);
  api.onDidAddPanel(sync);
  api.onDidRemovePanel(sync);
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
  old?.api.close();
}
export const pinDocument = (id: string) => state.preview === id && setWorkbench({ preview: "" });
export const closeDocument = (id: string) => dock?.getPanel(id)?.api.close();
export function selectArea(id: string) {
  setWorkbench(state.area === id && state.navigator ? { navigator: false } : { area: id, navigator: true });
  if (id === "universe") openDocument("map");  // one works on this area in the map first
}
