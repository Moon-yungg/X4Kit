// The tabs that were open, back after a restart: the dock's layout as it stood, kept with the mod it belongs to. A tab is
// only its id, what it shows is read anew.
import type { SerializedDockview } from "dockview-react";
import { gameState, gameWhen } from "../game";
import { readView, writeView } from "../services/viewState";
import { dockApi, openDocument, setWorkbench, workbench, resetTabHistory } from "./workbench";

export interface Session {
  project: string;
  preview: string;
  layout: SerializedDockview;
}

// not brought back: forms whose input lived in the page only, and the camera, which nobody wants switched on by a start
export const comesBack = (doc: string, known: (component: string) => boolean) =>
  known(doc.split(":")[0]) && !/^(facerecorder|newcharacter|newanimation)(:|$)/.test(doc) && !/^new[a-z]+:new$/.test(doc);

type Node = SerializedDockview["grid"]["root"];
interface Leaf { id: string; views: string[]; activeView?: string }

// the layout without the tabs that do not come back; null: nothing is left of it
export function pruned(layout: SerializedDockview, keep: (doc: string) => boolean): SerializedDockview | null {
  const groups: string[] = [];
  const walk = (n: Node): Node | null => {
    if (Array.isArray(n.data)) {
      const data = (n.data as Node[]).map(walk).filter((x) => x !== null);
      return data.length ? ({ ...n, data } as Node) : null;
    }
    const leaf = n.data as Leaf;
    const views = leaf.views.filter((v) => keep(v) && v in layout.panels);
    if (!views.length) return null;
    groups.push(leaf.id);
    return { ...n, data: { ...leaf, views, activeView: leaf.activeView && views.includes(leaf.activeView) ? leaf.activeView : views[0] } } as Node;
  };
  const root = walk(layout.grid.root);
  if (!root || !Array.isArray(root.data)) return null;
  const panels = Object.fromEntries(Object.entries(layout.panels).filter(([id]) => keep(id)).map(([id, p]) => [id, { ...p, params: { id } }]));
  return { grid: { ...layout.grid, root }, panels, activeGroup: layout.activeGroup && groups.includes(layout.activeGroup) ? layout.activeGroup : groups[0] };
}

const mod = () => gameState().project?.folder ?? "";

// once per start, when the game is read and the last mod is open again; from then on every change of the tabs is kept
export async function keepTabs(components: string[]): Promise<void> {
  const dock = dockApi();
  if (!dock) return;
  await gameWhen((g) => g.state === "ready");
  const keep = (doc: string) => comesBack(doc, (c) => components.includes(c));
  const saved = readView<Session | null>("tabs", null);
  try {
    const layout = saved?.project === mod() ? pruned(saved.layout, keep) : null;
    if (layout) {
      const meanwhile = workbench().open.filter((d) => d !== "start");  // opened while the game was read
      dock.fromJSON(layout);
      setWorkbench({ preview: saved && dock.getPanel(saved.preview) ? saved.preview : "" });
      meanwhile.forEach((d) => openDocument(d));
    }
  } catch {
    dock.clear();  // a layout of another version: the start page instead of half a layout
    openDocument("start");
  }
  resetTabHistory();
  const save = () => writeView("tabs", { project: mod(), preview: workbench().preview, layout: dock.toJSON() } satisfies Session);
  dock.onDidLayoutChange(save);
  dock.onDidActivePanelChange(save);
  window.addEventListener("pagehide", save);
  save();
}
