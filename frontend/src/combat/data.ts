// Guns and shield generators of one size (or those named), read once for every generation of the game's data
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { useEntities, type Summary } from "../entities/model";
import { gameLanguage, useGeneration } from "../game";
import type { PlayItem } from "../play";

export interface Piece extends Summary { item: PlayItem }
const kept = new Map<string, Promise<PlayItem[]>>();
let keptOf = -1;

// only: macros in lower case that are meant instead of a size; null while they are not known
export function usePieces(kind: "weapon" | "shield", group: string | undefined, only?: ReadonlySet<string> | null): { pieces: Piece[] | null; error: string } {
  const generation = useGeneration();
  const { rows, error } = useEntities(kind);
  const [state, setState] = useState<{ asked: string; items: PlayItem[] | null; error: string }>({ asked: "", items: null, error: "" });
  const mine = useMemo(() => (rows ?? []).filter((r) => r.macro && (only === undefined ? r.group === group : only?.has(r.macro.toLowerCase()))), [rows, group, only]);
  const asked = mine.map((r) => r.macro).join("\n");
  useEffect(() => {
    if (!asked) return;
    let live = true;
    if (keptOf !== generation) (kept.clear(), (keptOf = generation));
    const found = kept.get(asked) ?? request<PlayItem[]>("model.guns", { macros: asked.split("\n"), lang: gameLanguage() });
    kept.set(asked, found);
    found.then((items) => live && setState({ asked, items, error: "" }), (e: Error) => (kept.delete(asked), live && setState({ asked, items: null, error: e.message })));
    return () => void (live = false);
  }, [asked, generation]);
  const known = !!rows && only !== null;
  const pieces = useMemo(() => {
    if (known && !asked) return [];  // (none of that size: drones have no shields; nothing is asked for, so nothing would ever come)
    if (!state.items || state.asked !== asked) return null;
    const by = new Map(state.items.map((i) => [i.macro, i]));
    return mine.flatMap((r) => (by.has(r.macro!) ? [{ ...r, item: by.get(r.macro!)! }] : []));
  }, [state, mine, asked, known]);
  return { pieces, error: error || (state.asked === asked ? state.error : "") };
}
