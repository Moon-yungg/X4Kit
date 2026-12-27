// Which documents were in front one after the other, for the mouse's side buttons: back and forward as in a browser
export interface TabHistory { list: string[]; at: number }
const kMost = 100;

// a document came to the front: what lay ahead is gone
export function visited({ list, at }: TabHistory, id: string): TabHistory {
  if (!id || list[at] === id) return { list, at };
  const next = [...list.slice(0, at + 1), id].slice(-kMost);
  return { list: next, at: next.length - 1 };
}

// a tab the user closed is not opened again by going back
export function forgotten({ list, at }: TabHistory, id: string): TabHistory {
  const next: string[] = [];
  let now = -1;
  list.forEach((x, i) => {
    if (x !== id && next[next.length - 1] !== x) next.push(x);
    if (i === at) now = next.length - 1;
  });
  return { list: next, at: next.length ? Math.max(0, now) : -1 };
}

export const stepped = ({ list, at }: TabHistory, by: -1 | 1): TabHistory | null => (list[at + by] === undefined ? null : { list, at: at + by });
