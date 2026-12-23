// A change the host writes at once (reset, remove, duplicate) shows only when the game has been read again with it. Until
// then the page it stands on rests, and "done" is said when it is true.
import { useSyncExternalStore } from "react";
import { begunLoad, on } from "../bridge";
import type { GameState } from "../game";

let loaded = 0;  // the host's number of the newest load that is over
const waiting = new Set<() => void>();
on<GameState>("game", (g) => {
  if (g.state === "loading") return;
  loaded = Math.max(loaded, g.generation ?? 0);
  waiting.forEach((w) => w());
});

const working = new Map<string, number>();
const listeners = new Set<() => void>();
const count = (doc: string, by: number) => {
  const n = (working.get(doc) ?? 0) + by;
  if (n > 0) working.set(doc, n);
  else working.delete(doc);
  listeners.forEach((l) => l());
};
export const isWorking = (doc: string) => working.has(doc);
export const useWorking = (doc: string) => useSyncExternalStore((l) => (listeners.add(l), () => void listeners.delete(l)), () => isWorking(doc));

// What a page reads of the game anew: "done" waits for it, so that the form shows the new state by then
const reads = new Map<string, Promise<unknown>>();
export function reading<T>(doc: string, answer: Promise<T>): Promise<T> {
  const settled = answer.catch(() => {}).then(() => {
    if (reads.get(doc) === settled) reads.delete(doc);
  });
  reads.set(doc, settled);
  return answer;
}

// `work` and the reload it starts; ends when the page shows the new state. Answers and refusals alike carry the number of
// the load they began: nothing is waited for when nothing was written
export async function untilReloaded<T>(doc: string, work: () => Promise<T>): Promise<T> {
  count(doc, 1);
  try {
    try {
      return await work();
    } finally {
      const load = begunLoad();
      if (loaded < load)
        await new Promise<void>((done) => {
          const look = () => {
            if (loaded < load) return;
            waiting.delete(look);
            done();
          };
          waiting.add(look);
        });
      await new Promise((next) => setTimeout(next));  // (the pages begin to read once they hear of the load)
      await reads.get(doc);
    }
  } finally {
    count(doc, -1);
  }
}
