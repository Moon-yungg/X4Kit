// The rays of a gun's field of fire (fireRays.ts), away from the page: a hull is sent once and asked for one gun after another
import { fireField, Hull, type FireAsk, type FireField, type HullPart } from "./fireRays";

export interface Ask { id: number; hull?: HullPart[]; gun: FireAsk }
export type Answer = { id: number; field: FireField } | { id: number; error: string };

const scope = self as unknown as { postMessage(m: Answer, t?: Transferable[]): void; onmessage: ((e: MessageEvent<Ask>) => void) | null };
let hull = new Hull([]);
scope.onmessage = ({ data: { id, hull: parts, gun } }) => {
  try {
    if (parts) hull = new Hull(parts);
    const field = fireField(hull, gun);
    scope.postMessage({ id, field }, [field.far.buffer, field.pivotFar.buffer, field.muzzle.buffer]);
  } catch (e) {
    scope.postMessage({ id, error: (e as Error).message });
  }
};
