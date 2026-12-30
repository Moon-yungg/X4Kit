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

// The galaxy most game starts use, whatever the map shows: a mod may bring its own instead of the game's
let main = "xu_ep2_universe_macro", mainOf = -1;
const mainListeners = new Set<() => void>();
export const mainGalaxy = () => main;
export function useMainGalaxy(wanted = true): string {
  const generation = useGeneration();
  useEffect(() => {
    if (!wanted || mainOf === generation) return;
    mainOf = generation;
    request<{ galaxy: string }>("map.members", { galaxy: "" }).then((m) => {
      if (mainOf !== generation || !m.galaxy) return;
      main = m.galaxy;
      mainListeners.forEach((l) => l());
    }, () => (mainOf = -1));
  }, [generation, wanted]);
  return useSyncExternalStore((l) => (mainListeners.add(l), () => void mainListeners.delete(l)), mainGalaxy);
}

// "swi_galaxy_macro" -> "swi galaxy"
const galaxyLabel = (macro: string) => /^xu_ep2_universe_macro$/i.test(macro) ? t("Main game") : macro.replace(/_macro$/i, "").replace(/_/g, " ");
export const galaxyOptions = (all: { macro: string; starts: number }[]) =>
  all.map((g) => ({ value: g.macro, label: g.starts === 1 ? t("%1 (1 game start)", galaxyLabel(g.macro)) : t("%1 (%2 game starts)", galaxyLabel(g.macro), g.starts) }));

export interface Members { galaxy: string; clusters: Set<string>; sectors: Set<string>; of: Record<string, string> }  // all in lower case; of: a sector's cluster
// the members of the chosen galaxy; null while asked or when the game has none
export function useGalaxyMembers(active: boolean): Members | null {
  const wanted = useGalaxyChoice();
  const generation = useGeneration();
  const [members, setMembers] = useState<Members | null>(null);
  useEffect(() => {
    if (!active) return;
    let live = true;
    request<{ galaxy: string; clusters: string[]; sectors: string[]; of: Record<string, string> }>("map.members", { galaxy: wanted }).then(
      (m) => live && setMembers({ galaxy: m.galaxy, clusters: new Set(m.clusters), sectors: new Set(m.sectors), of: m.of }),
      () => live && setMembers(null),
    );
    return () => {
      live = false;
    };
  }, [active, wanted, generation]);
  return members;
}
