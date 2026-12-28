import { useCallback, useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { openDocument } from "../shell/workbench";
import { plainText } from "../ui";
import { visible } from "./bands";
import { ClusterScene, type ClusterSeen } from "./cluster3dScene";
import { useGalaxyChoice } from "./galaxyChoice";
import { Scene3dBox } from "./Scene3dBox";
import type { Galaxy } from "./SectorSide";
import { askSolid } from "./solid";
import type { ClusterPlan, Way } from "./ways";

// The cluster in 3D, in place of the view from above: its superhighways as they are drawn now, saved or not
export default function Cluster3d({ name, plan, ways, selected, onSelect, onBack }: { name: string; plan: ClusterPlan; ways: Way[]; selected: string; onSelect: (key: string) => void; onBack: () => void }) {
  const choice = useGalaxyChoice(), generation = useGeneration();
  const [galaxy, setGalaxy] = useState<Galaxy | null>(null);  // whose the sectors are, and what stands in them; without it they are only grey
  useEffect(() => {
    let live = true;
    request<Galaxy>("map.get", { lang: gameLanguage(), galaxy: choice }).then((g) => live && setGalaxy(g), () => live && setGalaxy(null));
    return () => {
      live = false;
    };
  }, [choice, generation]);
  const seen = useMemo((): ClusterSeen => {
    const all = new Map((galaxy?.clusters ?? []).flatMap((c) => c.sectors.map((s) => [s.macro.toLowerCase(), s] as const))), colours = new Map(galaxy?.factions.map((f) => [f.id, visible(f.color)]));
    const nameOf = (macro: string) => plainText(all.get(macro.toLowerCase())?.name ?? "");
    return {
      sectors: plan.sectors.map((p) => {
        const s = all.get(p.macro.toLowerCase()), is = (macro: string) => macro.toLowerCase() === p.macro.toLowerCase();
        const gates = (galaxy?.links ?? []).filter((l) => !l.highway).flatMap((l) => [...(is(l.from) ? [{ ...l.fromAt, to: nameOf(l.to), accelerator: l.accelerator }] : []), ...(is(l.to) ? [{ ...l.toAt, to: nameOf(l.from), accelerator: l.accelerator }] : [])]);
        return { key: `sector:${p.macro}`, name: p.name, x: p.x, y: p.y, z: p.z, colour: colours.get(s?.owner ?? "") ?? "var(--text-disabled)", gates, stations: (s?.stations ?? []).flatMap((x) => (x.at ? [x.at] : [])) };
      }),
      roads: ways.map((w) => ({ key: w.key, way: w.way })),
    };
  }, [galaxy, plan, ways]);
  const show = useCallback((scene: ClusterScene) => scene.show(seen, selected), [seen, selected]);
  const open = (key: string) => {
    if (!key.startsWith("sector:")) return onSelect(key);
    askSolid(key.slice(7));
    openDocument(entityDoc("sector", key.slice(7)));
  };
  return (
    <Scene3dBox name={name} make={(host) => new ClusterScene(host)} show={show} onPick={(key) => onSelect(key.startsWith("sector:") ? "" : key)} onOpen={open} onBack={onBack} whole={t("Whole cluster")}>
      <span className="map-note">{t("Things are drawn larger than they are.")} {t("A double-click opens the place.")}</span>
    </Scene3dBox>
  );
}
