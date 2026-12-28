// What the height of a sector stands for on the galaxy in 3D: the game's own galaxy is flat (all clusters at height 0), so it is free to tell something
import { showNumber } from "../entities/fields";
import { heldIn, shortAmount } from "./amounts";
import { showShare, type Sector } from "./SectorSide";

export type Height = "" | "holds" | "stations" | "sunlight" | "economy" | "security";
// `ware`: of this resource alone, "" of all
export const heightOf = (s: Sector, what: Height, ware = ""): number =>
  what === "" ? 0 : what === "stations" ? s.stations.length : what === "holds" ? heldIn(s).reduce((sum, h) => sum + (ware && h.ware !== ware ? 0 : h.holds), 0) : Math.max(0, s[what]);
export const heightText = (n: number, what: Height) => (what === "" ? "" : what === "holds" ? shortAmount(n) : what === "stations" ? showNumber(n) : showShare(n));
