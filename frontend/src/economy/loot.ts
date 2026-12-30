// What a loot list leaves behind (LootCard.tsx): every row is rolled by itself (docs/ENTITIES.md)
export interface Drop { chance: number; min: number; max: number }  // chance in percent
export const dropOf = (chance: string, min: string, max: string): Drop => {
  const low = min.trim() === "" ? 1 : Math.max(0, Math.trunc(Number(min)) || 0);
  return { chance: chance.trim() === "" ? 100 : Math.max(0, Math.min(100, Number(chance) || 0)), min: low, max: max.trim() === "" ? low : Math.max(low, Math.trunc(Number(max)) || 0) };
};
export const expected = (drops: Drop[]) => drops.reduce((s, d) => s + (d.chance / 100) * ((d.min + d.max) / 2), 0);

// Dice that fall the same way as long as `seed` stays: while one drags, only what the new chance changes changes
export function dice(seed: number, row: number, turn: number): [number, number] {
  let h = (seed * 73856093) ^ ((row + 1) * 19349663) ^ ((turn + 1) * 83492791);
  const next = () => {
    h = (h + 0x6d2b79f5) | 0;
    let x = Math.imul(h ^ (h >>> 15), 1 | h);
    x = (x + Math.imul(x ^ (x >>> 7), 61 | x)) ^ x;
    return ((x ^ (x >>> 14)) >>> 0) / 4294967296;
  };
  return [next(), next()];
}
export const rolled = (d: Drop, [hit, many]: [number, number]) => (hit * 100 < d.chance ? d.min + Math.floor(many * (d.max - d.min + 1)) : 0);
