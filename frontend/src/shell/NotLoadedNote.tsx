// The open mod is one the game would leave out (host "left"): X4Kit keeps it open and says so, wherever the mod is shown
import { useGame } from "../game";
import { t } from "../i18n";
import { Banner } from "../ui";

export function NotLoadedNote({ className }: { className?: string }) {
  const game = useGame();
  const left = game.installed?.find((e) => e.project && e.on && e.left)?.left;
  if (!game.project || !left) return null;
  const { why, detail = "" } = left;
  const text = why === "missing" ? t("X4 does not load this mod: it needs %1, which is not installed. X4Kit shows it all the same, but without that extension.", detail)
    : why === "off" ? t("X4 does not load this mod: it needs %1, which is not loaded either. X4Kit shows it all the same, but without that extension.", detail)
    : why === "ring" ? t("X4 does not load this mod: its dependencies go round in a circle. X4Kit shows it all the same.") : "";
  return text ? <Banner severity="warning" className={className}>{text}</Banner> : null;
}
