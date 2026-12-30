// Something new made for a field: the form it is for stays open in its tab, the picker there waits out of sight, and what
// was made is entered through it, as if it had been picked (EntityPicker). One at a time.
import { useSyncExternalStore } from "react";

export interface Making {
  kind: string;
  from: string;   // the document of the form it is made for
  name: string;   // what that form is about
  field: string;  // the field's label
  at: string;     // the document it is made on; "": none yet, a dialog asks
  made: string;   // its id, once it is in the mod
  entered: boolean;
}

let making: Making | null = null;
const listeners = new Set<() => void>();
const set = (next: Making | null) => {
  making = next;
  listeners.forEach((l) => l());
};
export const currentMaking = () => making;
export const useMaking = () => useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), currentMaking);

export const beginMaking = (kind: string, from: string, name: string, field: string) => set({ kind, from, name, field, at: "", made: "", entered: false });
export const makeAt = (at: string) => making && !making.made && set({ ...making, at });
// said by whatever makes one: what was made on another page than the one it is waited for on is somebody else's
export const madeNew = (kind: string, id: string, doc: string, at = "") => making && !making.made && making.kind === kind && making.at === at && set({ ...making, made: id, at: doc });
export const enteredMaking = () => making && set({ ...making, entered: true });
export const dropMaking = () => making && set(null);
