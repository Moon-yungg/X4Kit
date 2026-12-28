// Whether a place's page shows it in 3D; the galaxy in 3D asks for it when it opens one
import { useEffect, useState, useSyncExternalStore } from "react";

let asked = { macro: "", nth: 0 }, taken = 0;
const listeners = new Set<() => void>();
export function askSolid(macro: string) {
  asked = { macro: macro.toLowerCase(), nth: asked.nth + 1 };
  listeners.forEach((l) => l());
}
export function useSolid(macro: string): [boolean, (on: boolean) => void] {
  const [solid, setSolid] = useState(false);
  const now = useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), () => asked);
  useEffect(() => {
    if (now.nth === taken || now.macro !== macro.toLowerCase()) return;
    taken = now.nth;
    setSolid(true);
  }, [now, macro]);
  return [solid, setSolid];
}
