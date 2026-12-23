// The rows of a ship's "mounts" (core/src/entities/ships.cpp): what hangs at a place, and which is its twin.
import type { Row } from "./model";

export type MountKind = "turret" | "weapon" | "engine" | "shield";

export function mountKind(r: Row): MountKind | "" {
  const tags = (r.tags?.text ?? "").split(/\s+/);
  return (["turret", "weapon", "engine", "shield"] as const).find((k) => tags.includes(k)) ?? "";
}

export function mountSize(r: Row): string {
  const tags = (r.tags?.text ?? "").split(/\s+/);
  return ["small", "medium", "large", "extralarge"].find((s) => tags.includes(s)) ?? "";
}

const at = (r: Row, axis: string) => Number(r[axis]?.text) || 0;

// the place of the same kind at the mirrored spot on the ship's other side
export function partnerOf(r: Row, rows: Row[]): Row | undefined {
  const x = at(r, "x"), y = at(r, "y"), z = at(r, "z");
  const near = Math.max(0.05, Math.hypot(x, y, z) * 0.01);
  if (Math.abs(x) <= near) return undefined;  // in the middle
  let best: Row | undefined, least = near;
  for (const o of rows) {
    if (o === r || mountKind(o) !== mountKind(r)) continue;
    const d = Math.hypot(at(o, "x") + x, at(o, "y") - y, at(o, "z") - z);
    if (d <= least) best = o, least = d;
  }
  return best;
}
