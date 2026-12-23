// Large answers (docs/EDITOR.md): the host keeps an answer's buffers side by side and names each by its place; the page
// fetches them as they are, once. A hundred megabytes as text in a message took seconds.
import { request } from "./bridge";

interface Place {
  at: number;
  size: number;
}
const isPlace = (v: unknown): v is Place => typeof v === "object" && v !== null && "at" in v && "size" in v && Object.keys(v).length === 2;

// puts the bytes where their places stand: in the answer itself, or in the entries of its lists
export function filled(answer: Record<string, unknown>, all: ArrayBuffer): void {
  for (const [key, v] of Object.entries(answer)) {
    if (isPlace(v)) {
      if (v.at + v.size > all.byteLength) throw new Error("the answer is shorter than it says");
      answer[key] = all.slice(v.at, v.at + v.size);
    } else if (Array.isArray(v)) {
      for (const e of v) if (typeof e === "object" && e !== null && Object.values(e as object).some(isPlace)) filled(e as Record<string, unknown>, all);
    }
  }
}

export async function requestBuffers<T>(method: string, params: Record<string, unknown>): Promise<T> {
  const answer = await request<Record<string, unknown>>(method, { ...params, binary: true });
  if (typeof answer?.buffers === "string") {
    const r = await fetch(answer.buffers);
    if (!r.ok) throw new Error(`${method}: ${r.status}`);
    filled(answer, await r.arrayBuffer());
  }
  return answer as T;
}
