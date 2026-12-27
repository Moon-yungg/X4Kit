// the landing pads of the game, of the mods and of one's own, as host model.pads has them
import { useEffect, useState } from "react";
import { request } from "../bridge";
import { useGeneration } from "../game";
import { gameLanguage, t } from "../i18n";
import { plainText } from "../ui/GameText";
import { baysOf, padSizes, type Pad } from "./padRows";

export function usePadList(wanted = true): { pads: Pad[] | null; error: string } {
  const generation = useGeneration();
  const [pads, setPads] = useState<Pad[] | null>(null);
  const [error, setError] = useState("");
  useEffect(() => {
    if (!wanted) return;
    let live = true;
    request<Pad[]>("model.pads", { lang: gameLanguage() }).then((l) => live && (setError(""), setPads(l.map((p) => ({ ...p, ship: plainText(p.ship), title: plainText(p.title) })))), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [wanted, generation]);
  return { pads, error };
}

// "1 × S, 2 × M"
export const padHolds = (p: Pad) => padSizes.map((s) => [s, baysOf(p, s)] as const).filter(([, n]) => n).map(([s, n]) => `${n} \u00D7 ${s.toUpperCase()}`).join(", ");
export const padTitle = (p: Pad) => (p.own ? p.title || p.macro : t("as on %1", p.ship));
