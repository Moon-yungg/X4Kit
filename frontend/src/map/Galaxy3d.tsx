import { useCallback, useEffect, useMemo, useState } from "react";
import { t } from "../i18n";
import { SelectField } from "../ui";
import { GalaxyScene, type GalaxySeen } from "./galaxy3dScene";
import type { Height } from "./heights";
import type { Point } from "./hex";
import { Scene3dBox } from "./Scene3dBox";

const heights: [Height, string][] = [["", "Flat, as in the game"], ["holds", "Resources"], ["stations", "Stations at the start"], ["sunlight", "Sunlight"], ["economy", "Economy"], ["security", "Security"]];

// The galaxy in 3D, in place of the map: the same sectors, colours and choice
export default function Galaxy3d({ seen, selected, height, onHeight, goTo, onSelect, onOpen, onBack }: {
  seen: GalaxySeen;
  selected: string;
  height: Height;
  onHeight: (h: Height) => void;
  goTo: { at: Point | null; nth: number };  // a place to go to, null: all of it
  onSelect: (macro: string) => void;
  onOpen: (macro: string) => void;
  onBack: () => void;
}) {
  const [scene, setScene] = useState<GalaxyScene | null>(null);
  const text = JSON.stringify(seen), same = useMemo(() => seen, [text]);  // (the map gives a new one each time it renders)  eslint-disable-line react-hooks/exhaustive-deps
  const show = useCallback((s: GalaxyScene) => {
    s.show(same, selected);
    setScene(s);
  }, [same, selected]);
  useEffect(() => {
    if (scene && goTo.nth) goTo.at ? scene.goTo(goTo.at) : scene.look();
  }, [scene, goTo]);
  return (
    <Scene3dBox name={t("Galaxy map")} make={(host) => new GalaxyScene(host)} show={show} onPick={onSelect} onOpen={onOpen} onBack={onBack} whole={t("Whole galaxy")}>
      <SelectField ariaLabel={t("What the height shows")} value={height} onChange={(h) => onHeight(h as Height)} className="map-mode" options={heights.map(([value, label]) => ({ value, label: t("Height: %1", t(label)) }))} />
      <span className="map-note">{t("A double-click opens the place.")}</span>
    </Scene3dBox>
  );
}
