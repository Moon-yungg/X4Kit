// Shape kinds in words
import { t } from "../i18n";
import { sounds } from "./shapes";

const moves: Record<string, string> = {
  blink: "Blink", smile: "Smile", sad: "Sad mouth", inner_brow_up: "Inner brows up", inner_brow_down: "Inner brows down", outer_brow_up: "Outer brows up",
  brow_up: "Brows up", middle_brow_up: "Brows up in the middle", middle_brow_down: "Brows down in the middle", low_lid_up: "Lower lids up", squint: "Squint",
  sneer: "Sneer", up_lip_up: "Upper lip up", sadness: "Sadness", anger: "Anger",
};
export function kindLabel(key: string): string {
  if (key.startsWith("p:")) return t("Sound %1", sounds.find((s) => "p:" + s.key === key)?.label ?? key.slice(2));
  const [move, side] = key.slice(2).split(".");
  const word = moves[move] ? t(moves[move]) : move;
  return side === "left" ? t("%1, left", word) : side === "right" ? t("%1, right", word) : word;
}
// sounds first, then the eyes, brows and the rest of the mouth
export const kindOrder = (a: string, b: string) => Number(b.startsWith("p:")) - Number(a.startsWith("p:")) || a.localeCompare(b);
