// A new variant of a ship, as the game makes them: in all its pairs the Sentinel has a fifth more hull, hold, mass and
// price than the Vanguard and about a tenth more drag (measured over the 61 pairs of 9.00)
import type { Value } from "./model";

export type Sort = "same" | "sturdy" | "fast";
const kHeavy = ["hull", "cargo", "mass", "price_min", "price_average", "price_max"], kDrag = ["drag_forward", "drag_reverse", "drag_horizontal", "drag_vertical"];
const kWhole = new Set(["hull", "cargo", "price_min", "price_average", "price_max"]);

export function variantValues(values: Record<string, Value | undefined>, sort: Sort): Record<string, Value> {
  const out: Record<string, Value> = {};
  if (sort === "same") return out;
  for (const [keys, by] of [[kHeavy, 1.2], [kDrag, 1.1]] as const)
    for (const key of keys) {
      const n = Number(values[key]?.text || NaN);
      if (!Number.isFinite(n) || n <= 0) continue;
      const now = sort === "sturdy" ? n * by : n / by;
      out[key] = { text: String(kWhole.has(key) ? Math.max(1, Math.round(now)) : Number(now.toFixed(3))) };
    }
  return out;
}
export const shortOf = (variant: string) => (variant.normalize("NFKD").match(/[\p{L}\p{N}]/gu) ?? []).slice(0, 2).join("").toUpperCase();
