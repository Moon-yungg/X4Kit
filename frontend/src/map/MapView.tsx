// The galaxy as a map: clusters on their hexagons, sectors coloured by owner or by what one asks for, gates and
// superhighways. A click shows a sector, "Move clusters" drags them to free cells; saving goes through the drafts.
import { lazy, Suspense, useEffect, useLayoutEffect, useMemo, useRef, useState, type PointerEvent as ReactPointerEvent, type WheelEvent as ReactWheelEvent } from "react";
import { request } from "../bridge";
import { discard, draftOf, draftsOf, entityDoc, forgetSaved, justSaved, kMap, redo, setTableField, tableSteps, undo, useDraftVersion, useSaving } from "../entities/drafts";
import { textValue, useEntities, useKinds } from "../entities/model";
import { EntityIcon } from "../entities/EntityIcon";
import { gameLanguage, gameState, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { shortcutText } from "../shell/commands";
import { fail } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { ClashCard, clashKey } from "../reports/ClashCard";
import { heldIn, layOut, shownText, wareColour, wareOrder, type Held, type Shown } from "./amounts";
import { useViewState } from "../services/viewState";
import { showNumber } from "../entities/fields";
import { useMapFocus } from "./mapFocus";
import { galaxyOptions, setGalaxyChoice, useGalaxyChoice } from "./galaxyChoice";
import { askForMod } from "../shell/ModDialogs";
import { askRemoval } from "../shell/questions";
import { untilReloaded, useWorking } from "../shell/reload";
import { EntityPicker } from "../entities/EntityPicker";
import { ClusterRemoval } from "./ClusterRemoval";
import { SkyPicker } from "./SkyPicker";
import { CopyPlaceDialog, NewPlaceDialog } from "./MapDialogs";
import { Button, Checkbox, cx, ErrorState, SearchField, SelectField, Skeleton, IconButton, Toolbar, ToolbarSpacer, toast } from "../ui";
import { limits, STEPS, stepColour, valueStep, visible, yieldNames, yieldStep } from "./bands";
import { border, hexagon, placeSectors, RADIUS, sameCell, snap, toGame, toMap, type Point } from "./hex";
import type { GalaxySeen } from "./galaxy3dScene";
import { heightOf, heightText, type Height } from "./heights";
import { askSolid } from "./solid";
import { stationKinds, stationSpots } from "./mapStations";
import { SectorSide, showShare, type Cluster, type Galaxy, type Placed, type Sector } from "./SectorSide";
import { folded } from "../folded";
import "./map.css";

const Galaxy3d = lazy(() => import("./Galaxy3d"));
const positionDoc = (c: Cluster) => entityDoc("clusterposition", c.connection);
export const movedClusters = () => draftsOf(kMap);

function useGalaxy(wanted: string) {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ galaxy: Galaxy | null; error: string }>({ galaxy: null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    request<Galaxy>("map.get", { lang: gameLanguage(), galaxy: wanted }).then(
      (galaxy) => {
        if (!live) return;
        for (const c of galaxy.clusters) forgetSaved(positionDoc(c));  // (it says itself now where they are)
        setState({ galaxy, error: "" });
      },
      (e: Error) => live && setState((s) => ({ ...s, error: e.message })),
    );
    return () => {
      live = false;
    };
  }, [generation, ready, wanted]);
  return state;
}

// gates, places and regions are made at once, not kept as drafts: "My mod" takes them back
async function change<T>(method: string, params: Record<string, unknown>, done: string): Promise<T | undefined> {
  if (!gameState().project && !(await askForMod())) return undefined;
  try {
    const result = await untilReloaded(kMap, () => request<T>(method, { ...params, lang: gameLanguage() }));
    toast(done, { severity: "success" });
    return result;
  } catch (e) {
    fail(e as Error);
    return undefined;
  }
}

type Tool = "" | "move" | "cluster" | "gate" | "system";
interface View { x: number; y: number; scale: number }  // the map point in the middle, pixels per unit
// Drawing the map anew for every movement of the mouse is too much for a large window. It is drawn wider than it is seen,
// and while one drags or turns the wheel only that picture is moved and stretched, which the graphics card does by itself.
// It is drawn again when that rests, or when the picture does not reach or suit any more
const kMargin = 0.35;  // of the view's width and height, on every side
const kRest = 140;  // ms

export function MapView({ onSave }: { onSave: () => void }) {
  // the galaxy shown: "" lets the host take the one most game starts use
  const wanted = useGalaxyChoice(), setWanted = setGalaxyChoice;
  const { galaxy, error } = useGalaxy(wanted);
  const kinds = useKinds();
  const wares = useEntities("ware").rows;
  const drafts = useDraftVersion(), saving = useSaving(), working = useWorking(kMap);
  const [mode, setMode] = useState("owner");
  const [numbers, setNumbers] = useViewState<Shown>("mapNumbers", "");  // resource numbers in every sector
  const [hidden, setHidden] = useViewState<string[]>("mapWaresOff", []);
  const [stations, setStations] = useViewState("mapStations", false);  // their symbols
  const [noStations, setNoStations] = useViewState<string[]>("mapStationsOff", []);
  const [only, setOnly] = useState<number | null>(null);  // the step of the scale to pick out
  const [query, setQuery] = useState("");
  const [selected, setSelected] = useState("");
  const [tool, setTool] = useState<Tool>("");
  const moving = tool === "move";
  const [in3d, setIn3d] = useViewState("mapSolid", false);
  const solid = in3d && !moving && tool !== "cluster";  // (places are chosen on the flat map)
  const [height, setHeight] = useViewState<Height>("mapHeight", "holds");
  const [goTo, setGoTo] = useState<{ at: Point | null; nth: number }>({ at: null, nth: 0 });  // of the 3D view
  const head = (at: Point | null) => setGoTo((g) => ({ at, nth: g.nth + 1 }));
  const [ghost, setGhost] = useState<Point | null>(null);  // the cell a new cluster would get
  const [like, setLike] = useState<{ macro: string; name: string } | null>(null);  // the next new cluster is a copy of it
  const [creating, setCreating] = useState<{ at: Point } | { cluster: Cluster } | null>(null);
  const [regionFor, setRegionFor] = useState("");
  const [deleting, setDeleting] = useState<Cluster | null>(null);
  const [skyFor, setSkyFor] = useState<Cluster | null>(null);
  const [drag, setDrag] = useState<{ cluster: string; at: Point; free: boolean } | null>(null);
  const [view, setView] = useState<View | null>(null);
  const live = useRef<View | null>(null), resting = useRef(0);  // where a movement is now, before it is drawn
  const drawn = useRef<View | null>(null), svg = useRef<SVGSVGElement>(null);
  const look = (to: View | null) => {
    live.current = null;
    window.clearTimeout(resting.current);
    setView(to);
  };
  const stretch = () => {
    const from = drawn.current, to = live.current;
    if (svg.current) svg.current.style.transform = from && to ? `translate(${(from.x - to.x) * to.scale}px, ${(from.y - to.y) * to.scale}px) scale(${to.scale / from.scale})` : "";
  };
  useLayoutEffect(stretch);
  useEffect(() => () => window.clearTimeout(resting.current), []);
  const [size, setSize] = useState({ w: 800, h: 600 });
  const box = useRef<HTMLDivElement>(null);
  const press = useRef<{ x: number; y: number; view: View; cluster?: Cluster; from?: Point; moved: boolean } | null>(null);

  useEffect(() => {
    if (!box.current) return;
    const watch = new ResizeObserver(([e]) => setSize({ w: Math.max(1, e.contentRect.width), h: Math.max(1, e.contentRect.height) }));
    watch.observe(box.current);
    return () => watch.disconnect();
  }, [galaxy !== null, solid]);

  const yields = useMemo(() => {
    // (since 9.00 the sector has them itself, before it was the regions placed in it)
    const field = kinds.filter((k) => k.id === "region" || k.id === "sector").flatMap((k) => k.sections.flatMap((s) => s.fields)).find((f) => f.key === "resources" || f.key === "resourceareas");
    return field?.columns?.find((c) => c.key === "yield")?.choices ?? [];
  }, [kinds]);
  const modeName = (m: string) => (m.startsWith("ware:") ? wareName(m.slice(5)) : t(m === "sunlight" ? "Sunlight" : m === "economy" ? "Economy" : "Security"));
  const wareName = (id: string) => wares?.find((w) => w.id === id)?.name ?? id;

  // unsaved moves show at their new place
  const places = useMemo(() => {
    const out = new Map<string, Point>();
    for (const c of galaxy?.clusters ?? []) {
      const changes = { ...justSaved(positionDoc(c)), ...draftOf(positionDoc(c)).changes };
      out.set(c.connection, toMap(changes.x ? Number(changes.x.text) : c.x, changes.z ? Number(changes.z.text) : c.z));
    }
    return out;
  }, [galaxy, drafts]);
  const placed = useMemo(() => {
    const out = new Map<string, Placed>();
    for (const c of galaxy?.clusters ?? []) {
      const at = drag?.cluster === c.connection ? drag.at : places.get(c.connection)!;
      const { points, radius } = placeSectors(c.sectors.map((s) => toMap(s.x, s.z)));
      c.sectors.forEach((sector, i) => out.set(sector.macro, { sector, cluster: c, at: { x: at.x + points[i].x, y: at.y + points[i].y }, radius }));
    }
    return out;
  }, [galaxy, places, drag]);
  const factions = useMemo(() => new Map((galaxy?.factions ?? []).map((f) => [f.id, { ...f, css: visible(f.color) }])), [galaxy]);
  const resourceWares = useMemo(() => [...new Set((galaxy?.clusters ?? []).flatMap((c) => c.sectors.flatMap((s) => s.resources.map((r) => r.ware))))], [galaxy]);

  const held = useMemo(() => new Map((galaxy?.clusters ?? []).flatMap((c) => c.sectors.map((s) => [s.macro, heldIn(s)] as const))), [galaxy]);
  const heldWares = useMemo(() => [...new Set([...held.values()].flatMap((l) => l.map((h) => h.ware)))].sort(wareOrder), [held]);
  // a gate's place in the hexagon: true to scale within a sector, whose farthest gate comes near its edge
  const reach = useMemo(() => {
    const out = new Map<string, number>();
    const far = (macro: string, p: { x: number; z: number }) => out.set(macro, Math.max(out.get(macro) ?? 200_000, Math.hypot(p.x, p.z)));
    for (const l of galaxy?.links ?? []) far(l.from, l.fromAt), far(l.to, l.toAt);
    return out;
  }, [galaxy]);

  // another page wants a cluster shown
  const focus = useMapFocus(), focused = useRef(0);
  useEffect(() => {
    if (focus.make === "cluster" && galaxy && focus.nth !== focused.current) {
      focused.current = focus.nth;
      setLike(null);
      setTool("cluster");
      return;
    }
    const c = focus.nth !== focused.current && galaxy?.clusters.find((x) => x.macro.toLowerCase() === focus.cluster.toLowerCase());
    if (!c) return;
    focused.current = focus.nth;
    const at = places.get(c.connection)!;
    setSelected((c.sectors.find((s) => s.macro.toLowerCase() === focus.sector.toLowerCase()) ?? c.sectors[0])?.macro ?? "");
    look({ x: at.x, y: at.y, scale: 7 });
    head(at);
    if (focus.make === "sector") setCreating({ cluster: c });
  }, [focus, galaxy, places]);

  if (error && !galaxy) return <ErrorState title={t("The map could not be read")} error={error} />;
  if (!galaxy) return <Skeleton />;

  const whole = (): View => {
    const all = [...places.values()];
    const x0 = Math.min(...all.map((p) => p.x)) - RADIUS, x1 = Math.max(...all.map((p) => p.x)) + RADIUS;
    const y0 = Math.min(...all.map((p) => p.y)) - RADIUS, y1 = Math.max(...all.map((p) => p.y)) + RADIUS;
    return { x: (x0 + x1) / 2, y: (y0 + y1) / 2, scale: Math.min(size.w / (x1 - x0), size.h / (y1 - y0)) };
  };
  const v = view ?? whole();
  drawn.current = v;
  const now = () => live.current ?? v;
  const goto = (to: View) => {
    live.current = to;
    window.clearTimeout(resting.current);
    const k = to.scale / v.scale, reach = (0.5 + kMargin) * k - 0.5;
    if (k > 1.8 || Math.abs(to.x - v.x) * to.scale > reach * size.w || Math.abs(to.y - v.y) * to.scale > reach * size.h) return look(to);
    stretch();
    resting.current = window.setTimeout(() => look(to), press.current ? 1000 : kRest);
  };
  const ware = mode.startsWith("ware:") ? mode.slice(5) : "";
  const order = yields.map((y) => y.value);
  const amount = (s: Sector) => (mode === "sunlight" ? s.sunlight : mode === "economy" ? s.economy : s.security);
  const stepOf = (s: Sector) => (ware ? yieldStep(order, s.resources.filter((r) => r.ware === ware).map((r) => r.yield)) : valueStep(amount(s), limits[mode] ?? []));
  const stepName = (n: number) => {
    const bounds = limits[mode];
    if (!bounds) return t(yieldNames[n]);
    return n === 0 ? t("None") : n === 1 ? t("up to %1", showShare(bounds[0])) : n > bounds.length ? t("over %1", showShare(bounds[n - 2])) : t("%1 to %2", showShare(bounds[n - 2]), showShare(bounds[n - 1]));
  };
  // colour and strength of a sector in the chosen view
  const paint = (s: Sector): { color: string; strength: number } => {
    if (mode === "owner") return s.owner ? { color: factions.get(s.owner)?.css ?? "var(--text-dim)", strength: 0.4 } : { color: "var(--text-dim)", strength: 0.08 };
    const n = stepOf(s);
    return { color: stepColour(n), strength: n ? 0.6 : 0.03 };
  };
  // all there is to say of a sector's resources
  const heldText = (s: Sector) => (held.get(s.macro) ?? []).map((h) => `\n${wareName(h.ware)}: ${showNumber(h.holds)} (${[t("Deposits: %1", h.areas), t("Mining speed: %1", shownText(h, "factor")),
    h.respawn[0] < 0 ? t("does not come back") : t("comes back after %1 min", shownText(h, "respawn").slice(0, -1)), ...(h.bare ? [t("no field holds it")] : [])].join(", ")})`).join("");
  // a new cluster's sky: the nearest one's, until another is chosen
  const nearest = (at: Point) => {
    const c = [...galaxy.clusters].filter((x) => !x.own).sort((a, b) => {
      const d = (x: Cluster) => Math.hypot(places.get(x.connection)!.x - at.x, places.get(x.connection)!.y - at.y);
      return d(a) - d(b);
    })[0];
    return { id: c.macro, name: c.name };
  };
  const words = folded(query).split(/\s+/).filter(Boolean);
  const hit = (p: Placed) => {
    const text = folded(`${p.sector.name} ${p.cluster.name} ${p.sector.macro} ${factions.get(p.sector.owner)?.name ?? ""}`);
    return words.every((w) => text.includes(w));
  };
  const hits = words.length ? [...placed.values()].filter(hit) : [];
  const show = (p: Placed) => {
    setSelected(p.sector.macro);
    look({ x: p.at.x, y: p.at.y, scale: Math.max(now().scale, 7) });
    head(p.at);
  };

  const buildGate = async (from: string, to: string) => {
    const highway = placed.get(from)?.cluster === placed.get(to)?.cluster;
    const built = (a: string, b: string) => (highway ? t("Superhighway built: %1 - %2", a, b) : t("Gate built: %1 - %2", a, b));
    setTool("");
    await change(highway ? "map.addWay" : "map.addGate", { from, to }, built(placed.get(from)?.sector.name ?? from, placed.get(to)?.sector.name ?? to));
  };
  const label = (c: Cluster) => c.sectors[0]?.name ?? c.name;  // (the clusters of a system share their name)
  const join = async (cluster: Cluster, to: Cluster) => {
    if (cluster.system && cluster.system === to.system) return void toast(t("These two are one system already."), { severity: "warning" });
    setTool("");
    await change("map.system", { cluster: cluster.macro, with: to.macro }, t("%1 is part of the system %2 now", label(cluster), to.name));
  };
  const down = (e: ReactPointerEvent) => {
    if (e.button !== 0) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    const id = (e.target as Element).closest("[data-cluster]")?.getAttribute("data-cluster");
    const cluster = moving ? galaxy.clusters.find((c) => c.connection === id) : undefined;
    press.current = { x: e.clientX, y: e.clientY, view: now(), cluster, from: cluster && places.get(cluster.connection), moved: false };
  };
  const cellFree = (at: Point, but = "") => ![...places].some(([id, other]) => id !== but && sameCell(other, at));
  const mapPoint = (e: { clientX: number; clientY: number }): Point => {
    const r = box.current!.getBoundingClientRect();
    const v = now();
    return { x: v.x + (e.clientX - r.left - size.w / 2) / v.scale, y: v.y + (e.clientY - r.top - size.h / 2) / v.scale };
  };
  const move = (e: ReactPointerEvent) => {
    const p = press.current;
    if (tool === "cluster") {
      const at = snap(mapPoint(e));
      if (!ghost || !sameCell(ghost, at)) setGhost(at);
    }
    if (!p) return;
    const dx = e.clientX - p.x, dy = e.clientY - p.y;
    if (!p.moved && Math.hypot(dx, dy) < 4) return;
    p.moved = true;
    if (p.cluster && p.from) {
      const at = snap({ x: p.from.x + dx / p.view.scale, y: p.from.y + dy / p.view.scale });
      if (drag && sameCell(drag.at, at)) return;
      const free = cellFree(at, p.cluster.connection);
      setDrag({ cluster: p.cluster.connection, at, free });
    } else goto({ ...p.view, x: p.view.x - dx / p.view.scale, y: p.view.y - dy / p.view.scale });
  };
  const choose = (macro: string) => {
    if (tool === "gate" && selected) {
      if (macro && macro !== selected) void buildGate(selected, macro);
    } else if (tool === "system" && placed.get(selected)) {
      const to = placed.get(selected)!.cluster, other = macro && placed.get(macro)?.cluster;
      if (other && other !== to) void join(other, to);
    } else setSelected(macro);
  };
  // its page in 3D: a cluster's shows how its sectors lie, one sector alone has that itself
  const openIn3d = (macro: string) => {
    const p = placed.get(macro);
    if (!p || tool !== "") return;
    const [kind, id] = p.cluster.sectors.length > 1 ? ["cluster", p.cluster.macro] : ["sector", macro];
    askSolid(id);
    openDocument(entityDoc(kind, id));
  };
  const up = (e: ReactPointerEvent) => {
    const p = press.current;
    press.current = null;
    if (live.current) look(live.current);
    if (p && !p.moved) {
      // (the capture sends the event to the box: what lies under the pointer is asked for)
      const macro = document.elementFromPoint(e.clientX, e.clientY)?.closest("[data-sector]")?.getAttribute("data-sector");
      if (tool === "cluster") {
        const at = snap(mapPoint(e));
        if (cellFree(at)) setCreating({ at });
        else toast(t("There is a cluster already."), { severity: "warning" });
      } else choose(macro ?? "");
    }
    if (p?.cluster && drag) {
      if (drag.free) {
        const to = toGame(drag.at), doc = positionDoc(p.cluster);
        // (one step for both: undo puts the cluster back)
        const was = { x: textValue(String(p.cluster.x)), z: textValue(String(p.cluster.z)), ...justSaved(doc) };
        setTableField(kMap, doc, [{ key: "x", value: textValue(String(to.x)), saved: was.x }, { key: "z", value: textValue(String(to.z)), saved: was.z }]);
      } else toast(t("There is a cluster already."), { severity: "warning" });
    }
    setDrag(null);
  };
  const wheel = (e: ReactWheelEvent) => {
    const r = box.current!.getBoundingClientRect();
    const dx = e.clientX - r.left - size.w / 2, dy = e.clientY - r.top - size.h / 2;
    const v = now(), scale = Math.min(60, Math.max(whole().scale * 0.8, v.scale * Math.exp(-e.deltaY / 500)));
    // the point under the pointer stays there
    goto({ x: v.x + dx / v.scale - dx / scale, y: v.y + dy / v.scale - dy / scale, scale });
  };

  const moved = movedClusters(), steps = tableSteps(kMap);
  const current = placed.get(selected);
  const clashes = galaxy.clashes ?? [];
  // (one lies under the other: the name on top speaks for both)
  const bothNames = new Map(clashes.flatMap((c) => [c.a, c.b].map((s) => [s.connection, c.a.name === c.b.name ? c.a.name : `${c.a.name} / ${c.b.name}`] as const)));
  const here = current && clashes.filter((c) => c.a.connection === current.cluster.connection || c.b.connection === current.cluster.connection);
  const names = v.scale >= 6.5, wide = { w: size.w * (1 + 2 * kMargin), h: size.h * (1 + 2 * kMargin) };
  const systems = new Map<number, Cluster[]>();
  for (const c of galaxy.clusters) if (c.system) systems.set(c.system, [...(systems.get(c.system) ?? []), c]);
  for (const [n, members] of systems) if (members.length < 2) systems.delete(n);
  // a gate's place on the map
  const gateAt = (p: Placed, at: { x: number; z: number }) => {
    const k = (p.radius * 0.66) / (reach.get(p.sector.macro) ?? 200_000);
    return { x: p.at.x + at.x * k, y: p.at.y - at.z * k };
  };
  const seen3d = (): GalaxySeen => {
    const all = [...placed.values()], most = Math.max(...all.map((p) => heightOf(p.sector, height, ware)), 0);
    return {
      cells: [...places.values()],
      borders: [...systems.values()].map((members) => border(members.map((c) => places.get(c.connection)!))),
      columns: all.map((p) => {
        const { color, strength } = paint(p.sector), n = heightOf(p.sector, height, ware);
        return { key: p.sector.macro, name: p.sector.name, at: p.at, radius: p.radius, colour: color, faint: strength < 0.1, dim: (words.length > 0 && !hit(p)) || (only !== null && stepOf(p.sector) !== only), height: most ? n / most : 0, text: heightText(n, height) };
      }),
      bridges: galaxy.links.flatMap((l) => {
        const a = placed.get(l.from), b = placed.get(l.to);
        return a && b ? [{ from: l.from, to: l.to, fromAt: gateAt(a, l.fromAt), toAt: gateAt(b, l.toAt), colour: l.accelerator ? "var(--plan-accelerator)" : l.highway ? "var(--plan-lane)" : "var(--text)" }] : [];
      }),
    };
  };
  const hint = tool !== "" && (
    <div className="map-hint">
      {moving ? t("Drag a cluster to a free place. Its gates stay connected.")
        : tool === "cluster" ? (like ? t("Click a free place for the new cluster like %1.", like.name) : t("Click a free place for the new cluster."))
        : tool === "system" ? t("Click the cluster to add. It should lie beside the others, as in the game's systems.")
        : t("Click the sector it leads to. Within a cluster it is a superhighway.")}
    </div>
  );
  return (
    <div className="map-page">
      <Toolbar label={t("Galaxy map")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={moved.length ? "primary" : "default"} disabled={!moved.length || saving} title={shortcutText("Ctrl+S")} onClick={onSave}>{t("Save")}</Button>
        <Button icon={Glyph.Discard} variant="quiet" disabled={!moved.length || saving} onClick={() => discard(kMap)}>{t("Discard")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!steps.undo} onClick={() => undo(kMap)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!steps.redo} onClick={() => redo(kMap)} />
        {galaxy?.editable !== false && <>
          <Button variant={moving ? "primary" : "quiet"} aria-pressed={moving} onClick={() => setTool(moving ? "" : "move")}>{t("Move clusters")}</Button>
          <Button variant={tool === "cluster" ? "primary" : "quiet"} icon={Glyph.Add} aria-pressed={tool === "cluster"} onClick={() => (setLike(null), setTool(tool === "cluster" ? "" : "cluster"))}>{t("New cluster")}</Button>
        </>}
        <ToolbarSpacer />
        {(galaxy?.galaxies.length ?? 0) > 0 && (
          <SelectField ariaLabel={t("Galaxy")} value={galaxy!.galaxy} onChange={setWanted} className="map-mode"
            options={galaxyOptions(galaxy!.galaxies)} />
        )}
        <SelectField ariaLabel={t("Colour by")} value={mode} onChange={(m) => (setMode(m), setOnly(null))} className="map-mode"
          options={[
            { value: "owner", label: t("Owner") }, { value: "sunlight", label: t("Sunlight") },
            { value: "economy", label: t("Economy") }, { value: "security", label: t("Security") },
            ...resourceWares.map((w) => ({ value: "ware:" + w, label: t("Resource: %1", wareName(w)) })),
          ]} />
        <form className="map-search" onSubmit={(e) => { e.preventDefault(); if (hits[0]) show(hits[0]); }}>
          <SearchField value={query} onChange={setQuery} placeholder={t("Search the map")} />
        </form>
        {!solid && <Button variant="quiet" onClick={() => look(null)}>{t("Whole galaxy")}</Button>}
      </Toolbar>
      <div className="map-body">
        {solid ? (
          <div className="map-box">
            <Suspense fallback={<div className="plan-3d"><Skeleton /></div>}>
              <Galaxy3d seen={seen3d()} selected={selected} height={height} onHeight={setHeight} goTo={goTo} onSelect={choose} onOpen={openIn3d} onBack={() => setIn3d(false)} />
            </Suspense>
            {hint}
          </div>
        ) : <div ref={box} className={cx("map-box", moving && "map-moving", (tool === "cluster" || tool === "gate" || tool === "system") && "map-picking")} onPointerLeave={() => setGhost(null)} onPointerDown={down} onPointerMove={move} onPointerUp={up} onPointerCancel={up} onWheel={wheel}>
          <svg ref={svg} width={wide.w} height={wide.h} style={{ left: -size.w * kMargin, top: -size.h * kMargin }} viewBox={`${v.x - wide.w / 2 / v.scale} ${v.y - wide.h / 2 / v.scale} ${wide.w / v.scale} ${wide.h / v.scale}`} role="img" aria-label={t("Galaxy map")}>
            {galaxy.clusters.map((c) => {
              const at = drag?.cluster === c.connection ? drag.at : places.get(c.connection)!;
              return (
                <polygon key={c.connection} data-cluster={c.connection} points={hexagon(RADIUS * 0.97)} transform={`translate(${at.x} ${at.y})`}
                  className={cx("map-cluster", moved.includes(positionDoc(c)) && "map-cluster-moved", drag?.cluster === c.connection && (drag.free ? "map-cluster-moved" : "map-cluster-blocked"))} />
              );
            })}
            {[...systems].map(([n, members]) => (
              <path key={n} data-system={n} d={border(members.map((c) => (drag?.cluster === c.connection ? drag.at : places.get(c.connection)!)))} className={cx("map-system", current?.cluster.system === n && "map-system-near")} />
            ))}
            {tool === "cluster" && ghost && cellFree(ghost) && <polygon points={hexagon(RADIUS * 0.97)} transform={`translate(${ghost.x} ${ghost.y})`} className="map-ghost" />}
            {[...placed.values()].map((p) => {
              const { color, strength } = paint(p.sector);
              return (
                <g key={p.sector.macro} data-sector={p.sector.macro} data-cluster={p.cluster.connection} transform={`translate(${p.at.x} ${p.at.y})`}
                  className={cx("map-sector", p.sector.macro === selected && "map-sector-selected", ((words.length > 0 && !hit(p)) || (only !== null && stepOf(p.sector) !== only)) && "map-sector-dim")}>
                  <title>{(mode === "owner" ? p.sector.name : `${p.sector.name}: ${ware ? stepName(stepOf(p.sector)) : showShare(amount(p.sector))}`) + (numbers ? heldText(p.sector) : "")}</title>
                  <polygon className="map-sector-back" points={hexagon(p.radius * 0.9)} />
                  <polygon points={hexagon(p.radius * 0.9)} style={{ fill: color, fillOpacity: strength, stroke: color, strokeOpacity: strength < 0.05 ? 0.45 : 1 }} />
                </g>
              );
            })}
            {galaxy.links.map((l, i) => {
              const a = placed.get(l.from), b = placed.get(l.to);
              if (!a || !b) return null;
              const near = selected === l.from || selected === l.to;
              const p = gateAt(a, l.fromAt), q = gateAt(b, l.toAt), dot = Math.min(4 / v.scale, 0.45);
              return (
                <g key={i} className={cx("map-link", l.highway && "map-highway", near && "map-link-near")}>
                  <line x1={p.x} y1={p.y} x2={q.x} y2={q.y} /><circle cx={p.x} cy={p.y} r={dot} /><circle cx={q.x} cy={q.y} r={dot} />
                </g>
              );
            })}
            {stations && [...placed.values()].map((p) => {
              const edge = Math.min(24, Math.max(10, v.scale * 2.4)), dim = (words.length > 0 && !hit(p)) || (only !== null && stepOf(p.sector) !== only);
              return (
                <g key={p.sector.macro} data-sector={p.sector.macro} data-cluster={p.cluster.connection} className={cx("map-stations", dim && "map-sector-dim")} transform={`translate(${p.at.x} ${p.at.y}) scale(${1 / v.scale})`}>
                  {stationSpots(p.sector, reach.get(p.sector.macro) ?? 200_000, p.radius * v.scale, edge).filter((s) => !noStations.includes(s.kind.id)).map((s) => (
                    <g key={s.id} transform={`translate(${s.x} ${s.y})`} opacity={s.sure ? undefined : 0.55}>
                      <title>{`${t(s.kind.label)}: ${factions.get(s.owner)?.name ?? s.owner}${s.sure ? "" : `\n${t("The game chooses its place in the sector.")}`}`}</title>
                      <foreignObject x={-edge / 2} y={-edge / 2} width={edge} height={edge}><EntityIcon kind="startstation" icon={s.kind.icon} size={edge} /></foreignObject>
                    </g>
                  ))}
                </g>
              );
            })}
            {[...placed.values()].map((p) => {
              const dim = (words.length > 0 && !hit(p)) || (only !== null && stepOf(p.sector) !== only);
              const mine = numbers ? (held.get(p.sector.macro) ?? []).filter((h) => !hidden.includes(h.ware)) : [];
              const top = mine.length > 0 || (stations && p.sector.stations.length > 0), radius = p.radius * 0.9 * v.scale, lines = names ? nameLines(bothNames.get(p.cluster.connection) ?? p.sector.name, radius, top) : [];
              return (
                <g key={p.sector.macro} data-numbers={p.sector.macro} transform={`translate(${p.at.x} ${p.at.y})`} className={cx("map-over", dim && "map-sector-dim")}>
                  {mine.length > 0 && <Amounts held={mine} what={numbers} radius={radius} scale={v.scale} from={names ? nameTop(radius) + lines.length * 12.8 + 4 : null} wareName={wareName} />}
                  {names && <SectorName lines={lines} radius={radius} scale={v.scale} top={top} />}
                </g>
              );
            })}
            {clashes.map((c) => {
              const at = places.get(c.a.connection);
              const first = galaxy.clusters.find((x) => x.connection === c.a.connection)?.sectors[0]?.macro;
              return at && (
                <g key={clashKey(c)} className="map-clash" transform={`translate(${at.x} ${at.y})`} data-sector={first} data-clash={clashKey(c)}>
                  <title>{t("Two clusters in one place")}: {c.a.name}, {c.b.name}</title>
                  <polygon points={hexagon(RADIUS * 1.02)} />
                  <g transform={`translate(0 ${-RADIUS * 0.86}) scale(${1 / v.scale})`}><circle r={11} /><text y={5}>!</text></g>
                </g>
              );
            })}
          </svg>
          <div className="map-numbers" onPointerDown={(e) => e.stopPropagation()} onPointerUp={(e) => e.stopPropagation()} onWheel={(e) => e.stopPropagation()}>
              {heldWares.length > 0 && <SelectField ariaLabel={t("Resource numbers")} value={numbers} onChange={(n) => setNumbers(n as Shown)} className="map-mode"
                options={[{ value: "", label: t("No resource numbers") }, { value: "holds", label: t("Resources: amount") }, { value: "factor", label: t("Resources: mining speed") }, { value: "respawn", label: t("Resources: comes back after") }]} />}
              {numbers && heldWares.map((w) => {
                const on = !hidden.includes(w);
                return (
                  <button key={w} type="button" className={cx("map-legend", !on && "map-legend-off")} aria-pressed={on} data-number-ware={w} onClick={() => setHidden(on ? [...hidden, w] : hidden.filter((x) => x !== w))}>
                    <span className="map-step" style={{ background: wareColour(w) }} /><span>{wareName(w)}</span>
                  </button>
                );
              })}
              <span className="map-numbers-break" />
              <Checkbox checked={stations} label={t("Stations at the start")} onChange={setStations} />
              {stations && stationKinds.map((k) => {
                const on = !noStations.includes(k.id);
                return (
                  <button key={k.id} type="button" className={cx("map-legend", !on && "map-legend-off")} aria-pressed={on} data-station-kind={k.id} onClick={() => setNoStations(on ? [...noStations, k.id] : noStations.filter((x) => x !== k.id))}>
                    <EntityIcon kind="startstation" icon={k.icon} size={16} /><span>{t(k.label)}</span>
                  </button>
                );
              })}
          </div>
          <div className="plan-whole" onPointerDown={(e) => e.stopPropagation()} onPointerUp={(e) => e.stopPropagation()}>
            <Button icon={Glyph.Cube} data-3d="on" onClick={() => (setTool(""), setGoTo({ at: null, nth: 0 }), setIn3d(true))}>{t("3D view")}</Button>
          </div>
          {hint}
        </div>}
        <aside className="map-side" inert={working}>
          {mode !== "owner" && (
            <div className="map-scale" role="group" aria-label={modeName(mode)}>
              <div className="section-title">{modeName(mode)}</div>
              {Array.from({ length: STEPS + 1 }, (_, i) => STEPS - i).map((n) => (
                <button key={n} type="button" className={cx("map-legend", only === n && "map-legend-on")} aria-pressed={only === n} onClick={() => setOnly(only === n ? null : n)}>
                  <span className={cx("map-step", n === 0 && "map-step-none")} style={{ background: n ? stepColour(n) : undefined }} />
                  <span>{stepName(n)}</span>
                  <span className="map-count">{[...placed.values()].filter((p) => stepOf(p.sector) === n).length}</span>
                </button>
              ))}
            </div>
          )}
          {(here?.length ? here : !current && mode === "owner" ? clashes : []).map((c) => <ClashCard key={clashKey(c)} clash={c} onMap />)}
          {current ? (
            <SectorSide placed={current} galaxy={galaxy} find={(m) => placed.get(m)} owner={factions.get(current.sector.owner)} wareName={wareName}
              yieldName={(y) => t(yields.find((c) => c.value === y)?.label ?? y)} onShow={show}
              building={tool === "gate"} onGate={() => setTool(tool === "gate" ? "" : "gate")}
              onNoGate={(name, highway) => void change(highway ? "map.arrangeWays" : "entity.remove", highway ? { cluster: current.cluster.macro, gone: [name] } : { kind: "gate", id: name }, t("The connection was taken out"))}
              joining={tool === "system"} onJoin={() => setTool(tool === "system" ? "" : "system")}
              onLeave={(c) => void change("map.system", { cluster: c.macro }, t("%1 is no longer part of the system", label(c)))}
              onRegion={() => setRegionFor(current.sector.macro)}
              onNoRegion={(connection) => void change("map.removeRegion", { cluster: current.cluster.macro, connection }, t("The resources were taken out"))}
              onOwnRegion={(connection) => void change<{ id: string }>("map.ownRegion", { cluster: current.cluster.macro, connection }, t("These resources are this sector's own now")).then((r) => r && openDocument(entityDoc("region", r.id)))}
              onFields={() => void change("map.addFields", { sector: current.sector.macro }, t("The fields are in the sector now"))}
              onSector={() => setCreating({ cluster: current.cluster })}
              onCopy={(macro, name) => {
                setLike({ macro, name });
                setTool("cluster");
              }}
              onDelete={() => setDeleting(current.cluster)}
              onSky={() => setSkyFor(current.cluster)}
              onRemove={(macro) => {
                const kind = macro === current.cluster.macro ? "cluster" : "sector", name = kind === "cluster" ? current.cluster.name : current.sector.name;
                void askRemoval(name, { kind, id: macro }).then((yes) => {
                  if (!yes) return;
                  setSelected("");
                  void change("entity.remove", { kind, id: macro }, t("%1 was removed from your mod", name));
                });
              }} />
          ) : mode !== "owner" ? (
            <>
              <div className="section-title">{t("Where there is most")}</div>
              {[...placed.values()].map((p) => ({ p, step: stepOf(p.sector) })).filter((x) => x.step > 0 && (only === null || x.step === only))
                .sort((a, b) => b.step - a.step || (ware ? 0 : amount(b.p.sector) - amount(a.p.sector)) || a.p.sector.name.localeCompare(b.p.sector.name))
                .map(({ p, step }) => (
                  <button key={p.sector.macro} type="button" className="map-legend" onClick={() => show(p)}>
                    <span className="map-step" style={{ background: stepColour(step) }} />
                    <span>{p.sector.name}</span>
                    <span className="map-count">{ware ? stepName(step) : showShare(amount(p.sector))}</span>
                  </button>
                ))}
            </>
          ) : (
            <>
              <div className="section-title">{t("Who starts where")}</div>
              <p className="map-note">{t("The faction with most of the stations a sector has when the game starts.")}</p>
              {[...factions.values()]
                .map((f) => ({ ...f, count: [...placed.values()].filter((p) => p.sector.owner === f.id).length }))
                .sort((a, b) => b.count - a.count)
                .map((f) => (
                  <button key={f.id} type="button" className="map-legend" onClick={() => setQuery(query === f.name ? "" : f.name)}>
                    <span className="map-swatch" style={{ background: f.css }} />
                    <EntityIcon kind="faction" id={f.id} />
                    <span>{f.name}</span>
                    <span className="map-count">{f.count}</span>
                  </button>
                ))}
            </>
          )}
        </aside>
        {creating && like && "at" in creating && (
          <CopyPlaceDialog macro={like.macro} name={like.name} onClose={() => setCreating(null)}
            onCreate={async (place) => {
              const made = await change<{ sector: string }>("map.copyPlace", { ...place, macro: like.macro, ...toGame(creating.at) }, t("%1 is on the map", place.name));
              if (!made) return;
              setCreating(null);
              setLike(null);
              setTool("");
              setSelected(made.sector);
            }} />
        )}
        {creating && !(like && "at" in creating) && (
          <NewPlaceDialog
            title={"at" in creating ? t("New cluster") : t("New sector in %1", creating.cluster.name)}
            sky={"at" in creating ? nearest(creating.at) : undefined}
            joined={"cluster" in creating && creating.cluster.sectors.length > 0}
            onClose={() => setCreating(null)}
            onCreate={async (place) => {
              const made = "at" in creating
                ? await change<{ id: string }>("map.addCluster", { ...place, ...toGame(creating.at) }, t("%1 is on the map", place.name))
                : await change<{ id: string }>("map.addSector", { ...place, cluster: creating.cluster.macro }, t("%1 is on the map", place.name));
              if (!made) return;
              setCreating(null);
              setTool("");
              setSelected("at" in creating ? made.id.replace(/_macro$/, "_Sector001_macro") : made.id);
            }} />
        )}
        {deleting && (
          <ClusterRemoval cluster={deleting.connection} name={deleting.name} doc={kMap} onClose={() => setDeleting(null)}
            onDone={() => {
              discard(positionDoc(deleting));  // (an unsaved move of it)
              setDeleting(null);
              setSelected("");
            }} />
        )}
        {skyFor && <SkyPicker cluster={skyFor.macro} name={skyFor.name} doc={kMap} onClose={() => setSkyFor(null)} />}
        {regionFor && (
          <EntityPicker kind="region" filter={(r) => !/test/i.test(r.id)} onCancel={() => setRegionFor("")}
            onPick={(region) => {
              setRegionFor("");
              void change("map.addRegion", { sector: regionFor, region }, t("The resources are in the sector now"));
            }} />
        )}
      </div>
    </div>
  );
}

// a name in up to three lines, sized to the screen and not to the map
// the numbers of a sector, below its name
function Amounts({ held, what, radius, scale, from, wareName }: { held: Held[]; what: Shown; radius: number; scale: number; from: number | null; wareName: (id: string) => string }) {
  const texts = held.map((h) => shownText(h, what)), laid = layOut(texts, held.map((h) => wareName(h.ware)), radius, from);
  if (!laid) return null;
  return (
    <g transform={`scale(${1 / scale})`} className="map-amounts" data-how={laid.how}>
      {laid.pills.map((p) => (
        <g key={p.i} transform={`translate(${p.x} ${p.y})`} opacity={held[p.i].bare ? 0.45 : undefined}>
          {laid.how === "dots" ? <circle cx={2.5} r={2.5} style={{ fill: wareColour(held[p.i].ware) }} /> : <>
            <rect y={-(laid.font + 3) / 2} width={p.w} height={laid.font + 3} rx={3} style={{ fill: wareColour(held[p.i].ware) }} />
            <text x={p.w / 2} y={laid.font * 0.36} fontSize={laid.font} className="map-amount">{texts[p.i]}</text>
            {laid.how === "names" && <text x={p.w + 5} y={laid.font * 0.36} fontSize={laid.font}>{wareName(held[p.i].ware)}</text>}
          </>}
        </g>
      ))}
    </g>
  );
}

// a sector's name in lines, screen pixels; at its top it has less room
function nameLines(name: string, radius: number, top: boolean): string[] {
  const fits = Math.max(6, Math.floor((radius * (top ? 1.25 : 1.65)) / 6)), lines: string[] = [];
  for (const word of name.split(/\s+/)) {
    const last = lines[lines.length - 1];
    if (last !== undefined && last.length + word.length < fits) lines[lines.length - 1] = `${last} ${word}`;
    else lines.push(word);
  }
  return lines.slice(0, 3);
}
const nameTop = (radius: number) => 4 - radius * 0.866;
function SectorName({ lines, radius, scale, top }: { lines: string[]; radius: number; scale: number; top: boolean }) {
  const first = top ? nameTop(radius) + 10 : (1 - lines.length) * 6.4 + 4;
  return (
    <g transform={`scale(${1 / scale})`}><text className="map-name">{lines.map((l, i) => <tspan key={i} x={0} y={first + i * 12.8}>{l}</tspan>)}</text></g>
  );
}
