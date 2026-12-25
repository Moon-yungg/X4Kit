// What the game's movements of a ship are called, and what sets them off (docs/SHIPS.md, "What sets a movement off")
import { t } from "../i18n";

export const motionLabel = (motion = "") => ({
  landinggears: t("Landing gear"), cockpit: t("Way into the cockpit"), dockingbay: t("Docking hatch"), turrethatch: t("Turret hatch"),
  scraphatch: t("Scrap hatch"), loop: t("Always moving"),
} as Record<string, string>)[motion];

export const motionWhen = (motion: string) => ({
  landinggears: t("Out when the ship lands on a dock, back in when it leaves."),
  cockpit: t("Opens when the ship has docked where people can get in and out, and closes when it leaves."),
  dockingbay: t("Opens when a ship flies into its hangar or out of it."),
  turrethatch: t("Opens for the turret behind it."),
  scraphatch: t("Opens to take in scrap."),
} as Record<string, string>)[motion];
