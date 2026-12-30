// How many ships jobs keep in the galaxy, by faction (JobCard.tsx)
export interface JobCount { id: string; faction: string; size: string; tags: string[]; galaxy: number; off: boolean }
// what a job's ships are for: the first of these its kind of ship names
const kRoles = ["military", "trader", "miner", "builder", "resupplier", "plunderer", "police", "scout", "tug"];
const kWar = ["fighter", "corvette", "frigate", "destroyer", "carrier", "battleship", "escort"];
export const roleOf = (tags: string[]) => kRoles.find((r) => tags.includes(r)) ?? (tags.some((x) => kWar.includes(x)) ? "military" : "");

// the escorts one ship gets of a job: the game draws from 0 to 2 * variation, the upper end left out, so 3 with 1 is 2 or 3
export const escortsOf = (wing: number, variation: number): [number, number] => (!(wing > 0) ? [1, 1] : variation > 0 ? [Math.max(0, wing - variation), wing + variation - 1] : [wing, wing]);

export interface Total { faction: string; all: number; mine: number }  // mine: of the job in question
export function totals(jobs: JobCount[], of: { id: string; faction: string; size: string; role: string; galaxy: number; off: boolean }): Total[] {
  const sums = new Map<string, Total>([[of.faction, { faction: of.faction, all: of.off ? 0 : of.galaxy, mine: of.off ? 0 : of.galaxy }]]);
  for (const j of jobs) {
    if (j.id === of.id || j.off || !(j.galaxy > 0) || j.size !== of.size || roleOf(j.tags) !== of.role) continue;
    const s = sums.get(j.faction) ?? { faction: j.faction, all: 0, mine: 0 };
    s.all += j.galaxy;
    sums.set(j.faction, s);
  }
  return [...sums.values()].sort((a, b) => b.all - a.all || a.faction.localeCompare(b.faction));
}
