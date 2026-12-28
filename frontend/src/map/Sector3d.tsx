import { useCallback } from "react";
import { t } from "../i18n";
import { Scene3dBox } from "./Scene3dBox";
import { SectorScene, type Seen } from "./sector3dScene";

// The sector in 3D, in place of the view from above: with what is changed and not saved yet
export default function Sector3d({ name, seen, selected, onSelect, onBack }: { name: string; seen: Seen[]; selected: string; onSelect: (key: string) => void; onBack: () => void }) {
  const show = useCallback((scene: SectorScene) => scene.show(seen, selected), [seen, selected]);
  return (
    <Scene3dBox name={name} make={(host) => new SectorScene(host)} show={show} onPick={onSelect} onBack={onBack} whole={t("Whole sector")}>
      <span className="map-note">{t("Things are drawn larger than they are.")}</span>
    </Scene3dBox>
  );
}
