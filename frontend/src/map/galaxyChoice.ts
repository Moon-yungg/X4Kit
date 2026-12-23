// The galaxy chosen on the map, shared with the lists of sectors and clusters beside it, which show only its members.
// "": the one most game starts use (the host decides). Kept between runs.
import { useEffect, useState, useSyncExternalStore } from "react";
import { request } from "../bridge";
import { useGeneration } from "../game";
import { t } from "../i18n";
import { readView, writeView } from "../services/viewState";

let chosen = readView("mapGalaxy", "");
const listeners = new Set<() => void>();
export function setGalaxyChoice(macro: string) {
  chosen = macro;
  writeView("mapGalaxy", macro);
  listeners.forEach((l) => l());
}
export const useGalaxyChoice = () => useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), () => chosen);

// "swi_galaxy_macro" -> "swi galaxy"
const galaxyLabel = (macro: string) => /^xu_ep2_universe_macro$/i.test(macro) ? t("Main game") : macro.replace(/_macro$/i, "").replace(/_/g, " ");
export const galaxyOptions = (all: { macro: string; starts: number }[]) =>
  all.map((g) => ({ value: g.macro, label: g.starts === 1 ? t("%1 (1 game start)", galaxyLabel(g.macro)) : t("%1 (%2 game starts)", galaxyLabel(g.macro), g.starts) }));

export interface Members { galaxy: string; clusters: Set<string>; sectors: Set<string> }
// the members of the chosen galaxy; null while asked or when the game has none
export function useGalaxyMembers(active: boolean): Members | null {
  const wanted = useGalaxyChoice();
  const generation = useGeneration();
  const [members, setMembers] = useState<Members | null>(null);
  useEffect(() => {
    if (!active) return;
    let live = true;
    request<{ galaxy: string; clusters: string[]; sectors: string[] }>("map.members", { galaxy: wanted }).then(
      (m) => live && setMembers({ galaxy: m.galaxy, clusters: new Set(m.clusters), sectors: new Set(m.sectors) }),
      () => live && setMembers(null),
    );
    return () => {
      live = false;
    };
  }, [active, wanted, generation]);
  return members;
}
