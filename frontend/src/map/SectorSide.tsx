// What the map tells about the chosen sector: owner, conditions, resources, where its gates lead, and the way to the forms
import { entityDoc } from "../entities/drafts";
import { EntityIcon } from "../entities/EntityIcon";
import { showNumber } from "../entities/fields";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, EntityLink, IconButton } from "../ui";
import type { Clash } from "../reports/model";
import type { Point } from "./hex";

export interface Sector {
  own: boolean;  // the open mod added it
  noField?: boolean;  // resources the mod gave it have no asteroid or gas field: nothing can be mined
  canAddFields?: boolean;  // the game has a ready field for one of them
  macro: string; name: string; x: number; z: number; sunlight: number; economy: number; security: number;
  owner: string; stations: { id: string; owner: string; type: string }[]; resources: { ware: string; yield: string; region: string; connection: string; speed: string; amount: number }[];
}
export interface Cluster { own: boolean; connection: string; macro: string; name: string; x: number; z: number; sectors: Sector[] }
export interface Galaxy {
  clusters: Cluster[];
  links: { name: string; from: string; to: string; highway: boolean }[];
  factions: { id: string; name: string; color: [number, number, number] }[];
  galaxy: string;  // the one shown: chosen, else the one most game starts use
  galaxies: { macro: string; starts: number }[];
  regions: boolean;  // resources come from regions placed in the sector (until 8.00), else from the sector itself
  clashes?: Clash[];  // clusters of mods on top of each other
  editable: boolean;  // adding clusters and gates goes into the game's own galaxy only
}
export interface Placed { sector: Sector; cluster: Cluster; at: Point; radius: number }

// sunlight, economy and security as the forms and reports show them: 1 in the file is 100 %
export const showShare = (n: number) => `${showNumber(n * 100)} %`;

const types: Record<string, string> = { factory: "Factory", tradingstation: "Trading station", tradestation: "Trading station", equipmentdock: "Equipment dock", defence: "Defence station", shipyard: "Shipyard", wharf: "Wharf", piratebase: "Pirate base" };
export const stationType = (type: string) => t(types[type] ?? "Station");

export function SectorSide({ placed, galaxy, find, owner, wareName, yieldName, onShow, building, onGate, onNoGate, onRegion, onNoRegion, onOwnRegion, onFields, onSector, onCopy, onRemove, onDelete, onSky }: {
  placed: Placed;
  galaxy: Galaxy;
  find: (macro: string) => Placed | undefined;
  owner?: { id: string; name: string };
  wareName: (id: string) => string;
  yieldName: (id: string) => string;
  onShow: (p: Placed) => void;
  building: boolean;  // a gate from here is being built: the next click on the map is its other end
  onGate: () => void;
  onNoGate: (name: string) => void;
  onRegion: () => void;
  onNoRegion: (connection: string) => void;
  onOwnRegion: (connection: string) => void;
  onFields: () => void;  // the fields its resources need
  onSector: () => void;
  onCopy: (macro: string, name: string) => void;  // a new cluster like this sector, or like its whole cluster
  onRemove: (macro: string) => void;
  onSky: () => void;  // another sky for the cluster
  onDelete: () => void;  // the whole cluster, which is not the mod's own
}) {
  const s = placed.sector;
  const neighbours = galaxy.links
    .filter((l) => l.from === s.macro || l.to === s.macro)
    .map((l) => ({ name: l.name, highway: l.highway, to: find(l.from === s.macro ? l.to : l.from) }))
    .filter((n) => n.to);
  const open = (kind: string, id: string) => openDocument(entityDoc(kind, id));
  // the same region can lie in a sector several times
  const byName = (a: { ware: string }, b: { ware: string }) => wareName(a.ware).localeCompare(wareName(b.ware));
  const resources = [...new Map(s.resources.filter((r) => r.region).map((r) => [`${r.ware}/${r.region}/${r.connection}`, r])).values()].sort(byName);
  // the sector's own areas, those of a ware and yield as one
  const areas = new Map<string, { ware: string; yield: string; amount: number }>();
  for (const r of s.resources.filter((x) => !x.region)) {
    const key = `${r.ware}/${r.yield}`;
    areas.set(key, { ware: r.ware, yield: r.yield, amount: (areas.get(key)?.amount ?? 0) + r.amount });
  }
  const facts: [string, string][] = [
    [t("Sunlight"), showShare(s.sunlight)],
    [t("Economy"), showShare(s.economy)],
    [t("Security"), showShare(s.security)],
  ];
  return (
    <>
      <div className="map-side-title">{s.name}{s.own && <span className="badge badge-added">{t("New")}</span>}</div>
      <div className="map-side-buttons">
        <Button variant="primary" icon={Glyph.Edit} onClick={() => open("sector", s.macro)}>{t("Edit sector")}</Button>
        <Button onClick={() => open("cluster", placed.cluster.macro)}>{t("Cluster")}</Button>
      </div>
      {owner && (
        <div className="map-row">
          <EntityIcon kind="faction" id={owner.id} />
          <EntityLink onClick={() => open("faction", owner.id)}>{owner.name}</EntityLink>
        </div>
      )}
      {facts.map(([label, value]) => (
        <div key={label} className="map-row"><span className="map-label">{label}</span><span className="map-count">{value}</span></div>
      ))}
      <div className="section-title">{t("Resources")}</div>
      {!s.resources.length && <p className="map-note">{t("Nothing to mine here.")}</p>}
      {resources.map((r) => (
        <div key={r.ware + r.region + r.connection} className="map-row">
          <EntityIcon kind="ware" id={r.ware} />
          <EntityLink title={r.region} onClick={() => open("region", r.region)}>{wareName(r.ware)}</EntityLink>
          <span className="map-count">{yieldName(r.yield)}</span>
          {r.connection && <IconButton icon={Glyph.Duplicate} label={t("Change it only here")} onClick={() => onOwnRegion(r.connection)} />}
          {r.connection && <IconButton icon={Glyph.Cancel} label={t("Take these resources out of the sector")} onClick={() => onNoRegion(r.connection)} />}
        </div>
      ))}
      {[...areas].sort(([, a], [, b]) => byName(a, b)).map(([key, r]) => (
        <div key={key} className="map-row">
          <EntityIcon kind="ware" id={r.ware} />
          <EntityLink onClick={() => open("sector", s.macro)}>{wareName(r.ware)}</EntityLink>
          <span className="map-count" title={t("%1 areas", r.amount)}>{yieldName(r.yield)}{" \u00d7 "}{r.amount}</span>
        </div>
      ))}
      {s.noField && <>
        <p className="map-note map-warning">{t("Ships find nothing to mine here: the resources have no asteroid or gas field.")}</p>
        {s.canAddFields && <Button icon={Glyph.Add} className="map-add" data-fields onClick={onFields}>{t("Add the missing fields")}</Button>}
      </>}
      {galaxy.regions
        ? <Button variant="quiet" icon={Glyph.Add} className="map-add" onClick={onRegion}>{t("Add resources")}</Button>
        : <Button variant="quiet" icon={Glyph.Edit} className="map-add" onClick={() => open("sector", s.macro)}>{t("Change the resources")}</Button>}
      <div className="section-title">{t("Stations at the start")}</div>
      {!s.stations.length && <p className="map-note">{t("The game starts without a fixed station here.")}</p>}
      {s.stations.map((p, i) => (
        <div key={p.id + i} className="map-row">
          <EntityIcon kind="faction" id={p.owner} />
          <EntityLink title={p.id} onClick={() => open("startstation", p.id)}>{stationType(p.type)}</EntityLink>
        </div>
      ))}
      <div className="section-title">{t("Connections")}</div>
      {neighbours.map((n, i) => (
        <div key={i} className="map-row">
          <EntityLink onClick={() => onShow(n.to!)}>{n.to!.sector.name}</EntityLink>
          <span className="map-count">{n.highway ? t("Superhighway") : t("Gate")}</span>
          {!n.highway && <IconButton icon={Glyph.Cancel} label={t("Take out the connection to %1", n.to!.sector.name)} onClick={() => onNoGate(n.name)} />}
        </div>
      ))}
      <Button variant={building ? "primary" : "quiet"} icon={Glyph.Add} className="map-add" aria-pressed={building} onClick={onGate}>{t("Build a gate")}</Button>
      <div className="map-side-buttons">
        {placed.cluster.sectors.length < 3 && <Button icon={Glyph.Add} onClick={onSector}>{t("New sector here")}</Button>}
        {galaxy.editable && <Button icon={Glyph.Duplicate} data-copy="sector" title={t("Makes a new cluster like this one, at a place you choose.")} onClick={() => onCopy(s.macro, s.name)}>{t("Use sector as template")}</Button>}
        {galaxy.editable && placed.cluster.sectors.length > 1 && <Button icon={Glyph.Duplicate} data-copy="cluster" title={t("Makes a new cluster like this one, at a place you choose.")} onClick={() => onCopy(placed.cluster.macro, placed.cluster.name)}>{t("Use cluster as template")}</Button>}
        {galaxy.editable && <Button icon={Glyph.Planet} data-sky title={t("Planets, sun and nebula. All sectors of a cluster share them.")} onClick={onSky}>{t("Change the sky")}</Button>}
        {(placed.cluster.own || s.own) && (
          <Button icon={Glyph.Delete} onClick={() => onRemove(placed.cluster.own && placed.cluster.sectors.length === 1 ? placed.cluster.macro : s.own ? s.macro : placed.cluster.macro)}>{t("Remove from mod")}</Button>
        )}
        {galaxy.editable && !placed.cluster.own && <Button variant="danger" icon={Glyph.Delete} data-ask-delete-cluster onClick={onDelete}>{t("Delete cluster")}</Button>}
      </div>
    </>
  );
}
