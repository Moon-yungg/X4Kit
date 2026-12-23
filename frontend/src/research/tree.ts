// Where the research tree (ResearchTree.tsx) draws what: columns from left to right, a research stands right of all it
// needs. What hangs together is a block; a line past a column gets a free lane there, so that it runs behind no card
export const CARD_W = 208, CARD_H = 54, GAP_X = 64, GAP_Y = 14, LANE = 20, BLOCK_GAP = 34;

export interface Item { id: string; name: string; needs: string[]; place: number | null }
export interface Edge { from: string; to: string; loop: boolean; path: string }
export interface Layout {
  cards: Map<string, { x: number; y: number }>;
  edges: Edge[];
  alone: string[];  // neither needs nor leads to anything
  width: number;
  height: number;
}

interface Slot { id: string; lane: boolean; before: string[]; after: string[]; y: number }

export function layOut(items: Item[]): Layout {
  const byId = new Map(items.map((i) => [i.id, i]));
  const needs = new Map(items.map((i) => [i.id, [...new Set(i.needs)].filter((n) => byId.has(n))]));
  const leads = new Map<string, string[]>(items.map((i) => [i.id, []]));
  for (const [id, list] of needs) for (const n of list) leads.get(n)!.push(id);

  // columns: one further than the furthest it needs. A mod may close a loop: what is left then is let in as it stands
  const column = new Map<string, number>();
  const open = new Map([...needs].map(([id, list]) => [id, new Set(list)]));
  while (open.size) {
    const free = [...open].filter(([, left]) => !left.size).map(([id]) => id);
    const next = free.length ? free : [[...open].sort((a, b) => a[1].size - b[1].size)[0][0]];
    for (const id of next) {
      column.set(id, Math.max(0, ...needs.get(id)!.filter((n) => column.has(n)).map((n) => column.get(n)! + 1)));
      open.delete(id);
    }
    for (const left of open.values()) next.forEach((id) => left.delete(id));
  }

  const blocks: string[][] = [], seen = new Set<string>();
  for (const { id } of items) {
    if (seen.has(id)) continue;
    const block = [id];
    seen.add(id);
    for (let i = 0; i < block.length; ++i)
      for (const n of [...needs.get(block[i])!, ...leads.get(block[i])!]) if (!seen.has(n)) seen.add(n), block.push(n);
    blocks.push(block);
  }
  // the order of the game's menu: by the place, what has none last
  const place = (id: string) => byId.get(id)!.place ?? Infinity;
  const compare = (a: string, b: string) => (place(a) === place(b) ? 0 : place(a) - place(b)) || byId.get(a)!.name.localeCompare(byId.get(b)!.name);
  const first = (block: string[]) => [...block].sort(compare)[0];
  blocks.sort((a, b) => compare(first(a), first(b)));

  const out: Layout = { cards: new Map(), edges: [], alone: blocks.filter((b) => b.length === 1 && !needs.get(b[0])!.includes(b[0])).map((b) => b[0]), width: 0, height: 0 };
  let top = 0;
  for (const block of blocks) {
    if (out.alone.includes(block[0])) continue;
    const columns: Slot[][] = [];
    const slots = new Map<string, Slot>();
    const put = (id: string, at: number, lane: boolean) => {
      const slot: Slot = { id, lane, before: [], after: [], y: 0 };
      slots.set(id, slot);
      (columns[at] ??= []).push(slot);
      return slot;
    };
    [...block].sort(compare).forEach((id) => put(id, column.get(id)!, false));
    const lines: { from: string; to: string; via: string[] }[] = [];
    for (const to of block)
      for (const from of needs.get(to)!) {
        const via: string[] = [];
        if (column.get(from)! < column.get(to)!) {
          let last = slots.get(from)!;
          for (let c = column.get(from)! + 1; c < column.get(to)!; ++c) {
            const lane = put(`${from}>${to}@${c}`, c, true);
            via.push(lane.id);
            last.after.push(lane.id);
            lane.before.push(last.id);
            last = lane;
          }
          last.after.push(to);
          slots.get(to)!.before.push(last.id);
        }
        lines.push({ from, to, via });
      }
    const size = (s: Slot) => (s.lane ? LANE : CARD_H);
    const tall = (c: Slot[]) => c.reduce((n, s) => n + size(s) + GAP_Y, -GAP_Y);
    const height = Math.max(...columns.map(tall));
    const settle = (c: Slot[]) => {
      let y = (height - tall(c)) / 2;
      for (const s of c) s.y = y + size(s) / 2, (y += size(s) + GAP_Y);
    };
    columns.forEach(settle);
    // fewer crossings: each column in the order of its neighbours' middle, there and back a few times
    for (let round = 0; round < 6; ++round) {
      const side = round % 2 ? "after" : "before";
      for (const c of round % 2 ? [...columns].reverse() : columns) {
        const middle = new Map(c.map((s) => [s, s[side].length ? s[side].reduce((n, id) => n + slots.get(id)!.y, 0) / s[side].length : s.y]));
        c.sort((a, b) => middle.get(a)! - middle.get(b)!);
        settle(c);
      }
    }
    columns.forEach((c, at) => c.forEach((s) => !s.lane && out.cards.set(s.id, { x: at * (CARD_W + GAP_X), y: top + s.y - CARD_H / 2 })));
    for (const { from, to, via } of lines) {
      const a = out.cards.get(from)!, b = out.cards.get(to)!;
      const loop = column.get(from)! >= column.get(to)!;
      let x = a.x + CARD_W, y = a.y + CARD_H / 2, path = `M${x} ${y}`;
      const curve = (nx: number, ny: number) => {
        const bend = loop ? GAP_X : (nx - x) / 2;
        path += ` C${x + bend} ${y} ${nx - bend} ${ny} ${nx} ${ny}`;
        [x, y] = [nx, ny];
      };
      for (const id of via) {
        const at = Number(id.slice(id.lastIndexOf("@") + 1)) * (CARD_W + GAP_X);
        curve(at, top + slots.get(id)!.y);
        path += ` H${(x = at + CARD_W)}`;
      }
      curve(b.x, b.y + CARD_H / 2);
      out.edges.push({ from, to, loop, path });
    }
    out.width = Math.max(out.width, columns.length * (CARD_W + GAP_X) - GAP_X);
    top += height + BLOCK_GAP;
  }
  out.height = Math.max(0, top - BLOCK_GAP);
  return out;
}

// everything on the way: all that `id` needs, and what that needs (without itself)
export function reach(id: string, next: (id: string) => string[]): Set<string> {
  const out = new Set<string>(), todo = [...next(id)];
  for (let n = todo.pop(); n !== undefined; n = todo.pop())
    if (n !== id && !out.has(n)) out.add(n), todo.push(...next(n));
  return out;
}
