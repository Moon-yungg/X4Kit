// Which station of a new faction stands in which sector (NewFaction.tsx): a suggestion first, then what the modder makes of it
export interface StartStation { kind: string; sector: string }

// as the core does without a choice (x4/faction.h, suggested_stations)
export const suggested = (kinds: string[], sectors: string[]): StartStation[] =>
  sectors.length ? [...sectors.map((sector) => ({ kind: "defence", sector })), ...kinds.map((kind, i) => ({ kind, sector: sectors[i % sectors.length] }))] : [];

// Chosen stations after the sectors changed: a new sector gets its defence, one that goes takes its defences along; what else stood there
// moves to the capital, so no shipyard is lost unseen
export const withSectors = (stations: StartStation[], before: string[], now: string[]): StartStation[] => [
  ...stations.flatMap((s) => (now.includes(s.sector) ? [s] : s.kind === "defence" || !now.length ? [] : [{ ...s, sector: now[0] }])),
  ...now.filter((s) => !before.includes(s)).map((sector) => ({ kind: "defence", sector })),
];
