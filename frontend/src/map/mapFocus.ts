// A cluster (and one of its sectors) the map is to show, asked for from another page
import { useSyncExternalStore } from "react";
import { openDocument } from "../shell/workbench";

let focus = { cluster: "", sector: "", nth: 0 };  // (nth: the same one asked for again)
const listeners = new Set<() => void>();
export function showOnMap(cluster: string, sector = "") {
  focus = { cluster, sector, nth: focus.nth + 1 };
  listeners.forEach((l) => l());
  openDocument("map");
}
export const useMapFocus = () => useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), () => focus);
