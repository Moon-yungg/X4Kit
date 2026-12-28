// The stations a game starts with, as symbols on the galaxy map: the game's own ones, where they stand in their sector
import type { Sector } from "./SectorSide";

export interface StationKind { id: string; label: string; icon: string }
export const stationKinds: StationKind[] = [
  { id: "shipyard", label: "Shipyard", icon: "mapob_shipyard" },
  { id: "wharf", label: "Wharf", icon: "mapob_wharf" },
  { id: "equipmentdock", label: "Equipment dock", icon: "mapob_equipmentdock" },
  { id: "tradingstation", label: "Trading station", icon: "mapob_tradestation" },
  { id: "defence", label: "Defence station", icon: "mapob_defensestation" },
  { id: "piratebase", label: "Pirate base", icon: "mapob_piratestation" },
  { id: "other", label: "Other stations", icon: "mapob_factory" },
];
export const stationKind = (type: string) => stationKinds.find((k) => k.id === (type === "tradestation" ? "tradingstation" : type)) ?? stationKinds[stationKinds.length - 1];

export interface StationSpot { id: string; owner: string; kind: StationKind; x: number; y: number; sure: boolean }
// Screen pixels from the sector's middle. As the gates (MapView.tsx, reach), but never out of the hexagon; those the game places itself
// stand in a row at its lower edge
export function stationSpots(s: Pick<Sector, "stations">, reach: number, radius: number, edge: number): StationSpot[] {
  const loose = s.stations.filter((p) => !p.at).length, most = radius * 0.72;
  let nth = 0;
  return s.stations.map((p) => {
    const one = { id: p.id, owner: p.owner, kind: stationKind(p.type) };
    if (!p.at) return { ...one, sure: false, x: (nth++ - (loose - 1) / 2) * edge, y: radius * 0.78 - edge / 2 };
    const k = (radius * 0.66) / reach, far = Math.hypot(p.at.x, p.at.z) * k, back = far > most ? most / far : 1;
    return { ...one, sure: true, x: p.at.x * k * back, y: -p.at.z * k * back };
  });
}
