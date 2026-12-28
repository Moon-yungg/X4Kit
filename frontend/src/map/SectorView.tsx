// A sector from above, on top of its page: its gates, stations, asteroid and gas fields. They are dragged, added and taken out here, and
// saved with the page's other values, as part of its draft ("places")
import { lazy, Suspense, useEffect, useMemo, useRef, useState, type KeyboardEvent as ReactKeyboardEvent, type MouseEvent as ReactMouseEvent, type PointerEvent as ReactPointerEvent } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { EntityPicker } from "../entities/EntityPicker";
import { useEntities, type Field, type Row, type Value } from "../entities/model";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askQuestion } from "../shell/questions";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, Checkbox, cx, formatDecimal, IconButton, NumberField, Picker, plainText, SelectField, Skeleton, toast, ValueButton } from "../ui";
import { beyond, deletePoint, extendWay, insertPoint, isSmooth, mostPoints, movePoint, nearestOn, pathOf, pullHandle, shortBelt, smoothWay, type WayPoint } from "./course";
import { LookFields } from "./LookFields";
import { highwayName, useAskedToShow, useLooks } from "./looks";
import { usePlanBox } from "./planBox";
import type { Seen } from "./sector3dScene";
import { useSolid } from "./solid";
import { SectorResources, startRow, type Values } from "./SectorResources";
import { addItem, among, bringBack, chooseModel, copyField, depositsOf, fillField, grid, isAccelerator, itemsOf, limitOf, freePlace, goneFields, inCluster, leadsTo, leadTo, mainFirst, moveItem, parseChanges, rowsFor, takeOut, toMiddle, turnGate, view as viewOf, wayPlace, within, writeChanges, type Added, type Changes, type Extent, type Item, type Place, type Plan, type PlanField } from "./plan";
import { stationType } from "./SectorSide";

const Sector3d = lazy(() => import("./Sector3d"));

const colour = (ware: string) => ["ice", "hydrogen", "helium", "methane"].includes(ware) ? ware : ware.startsWith("raw") ? "rawscrap" : "rock";
const tint = (wares: string[]) => `var(--field-${new Set(wares.map(colour)).size > 1 ? "mixed" : colour(wares[0] ?? "")})`;  // no one ware's colour for a field of several

// a way out of the sector, on the plan and in the list: a dot for a gate, a diamond for an accelerator, a ring for a superhighway
const WayMark = ({ accelerator, highway }: { accelerator?: boolean; highway?: boolean }) => (highway ? <circle r={5} /> : accelerator ? <path className="plan-dot" d="M0 -8L8 0L0 8L-8 0Z" /> : <circle className="plan-dot" r={6} />);

// at the end of a road, pointing on
const laneEnd = (way: WayPoint[], km: number) => {
  const p = way[way.length - 1];
  return `translate(${p.x} ${-p.z}) scale(${km}) rotate(${(Math.atan2(p.tx, p.tz) * 180) / Math.PI})`;
};
// which way a gate stands: its frame across, an arrow where ships come out and go in, before its front
const GateFront = ({ yaw }: { yaw: number }) => <path className="plan-front" transform={`rotate(${yaw})`} d="M-13 0H13M0 -9V-22M-4 -17L0 -22L4 -17" />;

// undefined: not known yet; null: a sector that is on no map
export function useSectorPlan(sector: string | null): Plan | null | undefined {
  const generation = useGeneration();
  const [plan, setPlan] = useState<Plan | null | undefined>(sector ? undefined : null);
  useEffect(() => {
    if (!sector) return setPlan(null);
    let live = true;
    request<Plan>("map.sectorPlan", { sector, lang: gameLanguage() }).then((p) => {
      for (const f of [...p.fields, ...p.gone, ...p.ready]) f.wares = mainFirst(f.wares);
      for (const s of p.spots) s.name = plainText(s.name);
      if (live) setPlan({ ...p, clusterName: plainText(p.clusterName) });
    }, () => live && setPlan(null));
    return () => {
      live = false;
    };
  }, [sector, generation]);
  return plan;
}

export function SectorView({ sector, name, doc, plan, values, original, columns, onValues, dirty }: {
  sector: string;
  name: string;
  doc: string;
  plan: Plan;
  values: Values;  // the draft's: places (plan.ts Changes), resourceareas, bounds_..., centre_...
  original?: Row[];  // the game's resources, where the mod has others
  columns: Field[] | null;  // of a deposit; null: this version of the game has none
  onValues: (values: Record<string, Value>) => void;
  dirty: boolean;
}) {
  const wares = useEntities("ware").rows, factions = useEntities("faction").rows, sectors = useEntities("sector").rows;
  const [selected, setSelected] = useState("");
  const [dragged, setDragged] = useState<{ key: string; x: number; z: number } | null>(null);
  const [point, setPoint] = useState(-1);  // of the belt selected
  const [bent, setBent] = useState<WayPoint[] | null>(null);  // its course while one drags
  const [adding, setAdding] = useState<"" | "way" | "station" | "other">("");  // (other: the chosen connection's other end)
  const [ware, setWare] = useState("");  // its fields are lit
  const value = values("places").text, onChange = (text: string) => onValues({ places: { text } });
  const press = useRef<{ x: number; y: number; view: Extent; item?: Item; on?: Item; bend?: { way: WayPoint[]; i: number; side?: "before" | "after"; fresh?: boolean }; turn?: Item; road?: string; moved: boolean } | null>(null);

  const changes = useMemo(() => parseChanges(value), [value]);
  const items = useMemo(() => itemsOf(plan, changes), [plan, changes]);
  const whole = useMemo(() => viewOf(plan), [plan]);
  const { box, size, v, scale, setShown, under, viewBox } = usePlanBox(whole, 40_000, 4_000_000);
  const current = items.find((i) => i.key === selected);
  // the roads for the fast way through the sector: they cannot be moved here, but have a look to choose
  const looks = useLooks(sector), roads = looks?.highways.filter((h) => !h.super) ?? [];
  const road = roads.find((h) => `road:${h.id}` === selected);
  const superLook = current?.kind === "highway" && current.spot && !changes.to[current.key] ? looks?.highways.find((h) => h.super && [h.sector, h.to].some((s) => s?.toLowerCase() === current.spot!.to?.toLowerCase())) : undefined;
  const setLook = (look: Changes["look"]) => onChange(writeChanges({ ...changes, look }));
  useAskedToShow(doc, setSelected);
  const [solid, setSolid] = useSolid(sector);  // seen in 3D
  const [turning, setTurning] = useState<number | null>(null);  // the gate chosen, while one drags its handle
  const yaw = turning ?? current?.yaw ?? 0;
  const belt = current?.field && current.field.way.length > 1 ? (bent ?? current.field.way) : null;
  const chosen = belt && point >= 0 && point < belt.length ? belt[point] : null;
  useEffect(() => setPoint(-1), [selected]);

  const place = (item: Item, to: Partial<Place>) => {
    const next = { x: item.x, y: item.y, z: item.z, ...to };
    onChange(writeChanges(moveItem(plan, changes, item.key, { ...next, ...within(next.x, next.z, plan.reach) })));
  };
  // where one looks, and not right on what was added before; a field where there is room for it
  const n = changes.added.filter((a) => Math.hypot(a.x - v.x, a.z - v.z) < 80_000).length;
  const looked = within(Math.round(v.x + 12_000 * n), Math.round(v.z - 12_000 * n), plan.reach);
  const spare = () => freePlace([...items, ...plan.spots], v, plan.reach);
  const add = (kind: Added["kind"], what: string) => {
    const next = addItem(changes, { kind, what, y: 0, ...(kind === "highway" ? wayPlace(plan, sector, what) : looked) });
    onChange(writeChanges(next));
    setSelected(next.added[next.added.length - 1].key);
    setAdding("");
  };
  // other fields, or other things in them: the amounts of the sector follow
  const kept = useRef(new Map<string, { at: number; row: Row }[]>());
  const wareName = (id: string) => wares?.find((w) => w.id.toLowerCase() === id)?.name ?? id;
  const change = (next: Changes) => {
    const held = (all: Item[]) => all.flatMap((i) => i.field?.wares ?? []), rows = values("resourceareas").rows ?? [];
    const then = columns ? rowsFor(rows, held(items), held(itemsOf(plan, next)), plan.everywhere, kept.current, (w) => startRow(columns, w, wareName(w))) : rows;
    onValues({ places: { text: writeChanges(next) }, ...(then !== rows && { resourceareas: { text: "", rows: then } }) });
  };
  const offered = [...new Set(plan.ready.flatMap((r) => r.wares))];
  const addField = () => {
    // for a ware that is to be mined here and has no field yet, else for ore
    const without = depositsOf(values("resourceareas").rows ?? []).map((d) => d.ware).find((w) => offered.includes(w) && !plan.everywhere.includes(w) && !items.some((i) => i.field?.wares.includes(w)));
    const first = without ?? "ore", ready = plan.ready.find((r) => r.wares.includes(first)) ?? plan.ready[0];
    if (!ready) return;
    const next = addItem(changes, { kind: "field", what: ready.region, y: 0, ...spare() }), key = next.added[next.added.length - 1].key;
    change(ready.wares.includes(first) ? fillField(plan, next, key, { wares: [first] }) : next);
    setSelected(key);
  };
  const duplicate = (i: Item) => {
    const next = copyField(changes, i, spare());
    change(next);
    setSelected(next.added[next.added.length - 1].key);
  };
  const wide = (i: Item) => !!i.field && (i.field.way.length > 1 || 2 * i.field.radius * scale > 0.5 * Math.min(size.w, size.h));
  const course = (way: WayPoint[], more?: { radius: number }) => current && change(fillField(plan, changes, current.key, { way, ...more }));
  // a point of the belt, given from the sector's middle: it stays in the sector
  const bendTo = (way: WayPoint[], i: number, x: number, y: number, z: number) => {
    const w = way[i], stays = Math.hypot(current!.x + w.x - x, current!.z + w.z - z) < 1;  // (one of the game may lie farther out)
    const p = stays ? { x, z } : within(Math.round(x), Math.round(z), plan.reach);
    return movePoint(way, i, { x: p.x - current!.x, y: y - current!.y, z: p.z - current!.z });
  };
  // where a belt can go on, a little past its ends
  const further = (end: 0 | 1) => {
    const [x, y, z] = beyond(belt!, end, current!.field!.radius + 26 / scale), p = within(Math.round(current!.x + x), Math.round(current!.z + z), plan.reach);
    return [p.x - current!.x, y, p.z - current!.z] as [number, number, number];
  };
  const ends = belt && !bent && belt.length < mostPoints
    ? ([0, 1] as const).map((end) => ({ end, from: belt[end ? belt.length - 1 : 0], to: further(end) })).filter(({ from, to }) => Math.hypot(to[0] - from.x, to[2] - from.z) > 1000) : [];
  const loseGrip = () => {
    if (!belt || belt.length <= 2) return;
    course(deletePoint(belt, point));
    setPoint(-1);
  };
  const addPoint = (e: ReactMouseEvent) => {
    if (!belt || !current) return;
    const from = under(e), x = from.x - current.x, z = from.z - current.z;
    const hit = nearestOn(belt, x, z);
    if (hit.far > Math.max(current.field!.radius, 12 / scale) || belt.some((p) => Math.hypot(p.x - x, p.z - z) < 14 / scale)) return;
    const next = insertPoint(belt, hit.after, hit.point);
    if (next === belt) return;
    course(next);
    setPoint(hit.after + 1);
  };
  const removable = (i: Item) => i.kind !== "gate" || !i.spot || !!i.spot.linked;
  const remove = () => {
    if (!current || !removable(current)) return;
    change(takeOut(plan, changes, current.key));
    setSelected("");
  };
  const anew = async () => {
    if (!(await askQuestion({ title: t("Let X4Kit place the fields?"), text: t("The fields you placed or moved in this sector go, and X4Kit puts new ones where the resources need them."), choices: [{ id: "yes", label: t("Place anew"), variant: "primary" }] }))) return;
    setSelected("");
    void untilReloaded(doc, () => request("map.arrange", { sector, anew: true })).then(() => toast(t("The fields are placed"), { severity: "success" }), (e: Error) => fail(e));
  };

  const down = (e: ReactPointerEvent) => {
    if (e.button !== 0) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    const more = ends.find((o) => String(o.end) === (e.target as Element).closest("[data-extend]")?.getAttribute("data-extend"));
    if (more && belt) {
      const way = extendWay(belt, more.end, more.to), i = more.end ? way.length - 1 : 0;
      setPoint(i);
      setBent(way);
      press.current = { x: e.clientX, y: e.clientY, view: v, bend: { way, i, fresh: true }, moved: false };
      return;
    }
    const grip = (e.target as Element).closest("[data-point]");
    if (grip && belt) {
      const i = Number(grip.getAttribute("data-point")), side = (grip.getAttribute("data-side") ?? undefined) as "before" | "after" | undefined;
      setPoint(i);
      press.current = { x: e.clientX, y: e.clientY, view: v, bend: { way: belt, i, side }, moved: false };
      return;
    }
    if ((e.target as Element).closest("[data-turn]") && current) {
      press.current = { x: e.clientX, y: e.clientY, view: v, turn: current, moved: false };
      return;
    }
    const key = (e.target as Element).closest("[data-item]")?.getAttribute("data-item");
    const on = items.find((i) => i.key === key);
    // a field that fills the view is chosen by a click first: until then dragging on it moves the view
    const item = on && (!wide(on) || on.key === selected) ? on : undefined;
    if (item) setSelected(item.key);
    press.current = { x: e.clientX, y: e.clientY, view: v, item, on, road: (e.target as Element).closest("[data-road]")?.getAttribute("data-road") ?? undefined, moved: false };
  };
  const at = (e: ReactPointerEvent, p: { x: number; y: number }, i: Item) => within(Math.round(i.x + (e.clientX - p.x) / scale), Math.round(i.z - (e.clientY - p.y) / scale), plan.reach);
  const bend = (e: ReactPointerEvent, p: { x: number; y: number }, b: { way: WayPoint[]; i: number; side?: "before" | "after" }) => {
    const w = b.way[b.i], dx = (e.clientX - p.x) / scale, dz = -(e.clientY - p.y) / scale;
    if (!b.side) return bendTo(b.way, b.i, current!.x + w.x + dx, current!.y + w.y, current!.z + w.z + dz);
    const sign = b.side === "after" ? 1 : -1;
    return pullHandle(b.way, b.i, b.side, sign * w.tx * w[b.side] + dx, sign * w.tz * w[b.side] + dz);
  };
  // (in steps of 5 degrees; with Shift to one)
  const aimed = (e: ReactPointerEvent, i: Item) => {
    const to = under(e), step = e.shiftKey ? 1 : 5;
    return Math.round((Math.atan2(to.x - i.x, to.z - i.z) * 180) / Math.PI / step) * step;
  };
  const move = (e: ReactPointerEvent) => {
    const p = press.current;
    if (!p) return;
    const dx = e.clientX - p.x, dy = e.clientY - p.y;
    if (!p.moved && Math.hypot(dx, dy) < 4) return;
    p.moved = true;
    if (p.bend) setBent(bend(e, p, p.bend));
    else if (p.turn) setTurning(aimed(e, p.turn));
    else if (p.item) setDragged({ key: p.item.key, ...at(e, p, p.item) });
    else setShown({ ...p.view, x: p.view.x - dx / scale, z: p.view.z + dy / scale });
  };
  const up = (e: ReactPointerEvent) => {
    const p = press.current;
    press.current = null;
    setDragged(null);
    setBent(null);
    setTurning(null);
    if (!p) return;
    if (p.turn) return p.moved && e.type !== "pointercancel" ? void change(turnGate(plan, changes, p.turn.key, aimed(e, p.turn))) : undefined;
    if (p.bend) return (p.moved || p.bend.fresh) && e.type !== "pointercancel" ? void course(bend(e, p, p.bend)) : undefined;
    if (!p.moved) setPoint(-1);
    if (p.item && p.moved && e.type !== "pointercancel") place(p.item, at(e, p, p.item));
    else if (!p.item && !p.moved) setSelected(p.on?.key ?? (p.road ? `road:${p.road}` : ""));
  };
  const key = (e: ReactKeyboardEvent) => {
    const way = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key];
    if (!current) return;
    const by = e.shiftKey ? 10_000 : 1000;
    if (way && belt && chosen) course(bendTo(belt, point, current.x + chosen.x + way[0] * by, current.y + chosen.y, current.z + chosen.z + way[1] * by));
    else if (e.key === "Delete" && chosen) loseGrip();
    else if (way) place(current, { x: current.x + way[0] * by, z: current.z + way[1] * by });
    else if (e.key === "Delete") remove();
    else return;
    e.preventDefault();
  };

  const factionName = (id: string) => factions?.find((f) => f.id === id)?.name ?? id;
  const sectorName = (id: string) => sectors?.find((s) => s.id.toLowerCase() === id.toLowerCase())?.name ?? id;
  const fieldName = (f: { wares: string[] }) => f.wares.map(wareName).join(", ");
  const isWay = (i: Item) => i.kind === "gate" || i.kind === "highway";
  const wayKind = (i: Item) => (i.kind === "highway" ? t("Superhighway") : isAccelerator(plan, i) ? t("Accelerator") : t("Gate"));
  const wayLabel = (i: Item) => (!i.to ? t("leads nowhere") : i.spot && i.to === i.spot.to ? i.spot.name : sectorName(i.to));
  const designName = (d: Plan["designs"][number]) => [stationType(d.type), factionName(d.owner)].join(", ");
  const itemName = (i: Item) => {
    if (i.field) return fieldName(i.field);
    if (isWay(i)) return `${wayKind(i)}: ${wayLabel(i)}`;
    if (i.spot) return [stationType(i.spot.name), factionName(i.spot.owner)].join(", ");
    const design = plan.designs.find((d) => d.station === i.what);
    return design ? designName(design) : i.what!;
  };
  // (a superhighway once, though each direction has its end here)
  const order = (i: Item) => (i.kind === "highway" ? 2 : isAccelerator(plan, i) ? 1 : 0);
  const connections = items.filter((i) => isWay(i) && (i.kind === "gate" || !i.spot || i.spot.away || !items.some((o) => o.kind === "highway" && o.to === i.to && o.spot?.away)))
    .sort((a, b) => order(a) - order(b) || wayLabel(a).localeCompare(wayLabel(b)));
  const taken = leadsTo(items, sector);
  const automatic = current?.kind === "gate" ? (among(plan.inSystem, current.to ?? "") ? t("Automatic: accelerator") : t("Automatic: gate")) : "";
  const km = 1 / scale, step = grid(v.across);
  const placed = (i: Item) => (dragged?.key === i.key ? dragged : i);
  // low in a wide circle, or at the lower edge of the view where the circle goes on below it
  const label = (f: NonNullable<Item["field"]>, p: { x: number; z: number }) => {
    const r = f.radius * scale, name = fieldName(f), edge = (p.z - v.z) * scale + size.h / 2 - 14, big = r > 150, cut = big && edge < 0.8 * r;
    const x = cut ? (v.x - p.x) * scale : 0, y = cut ? edge : big ? 0.8 * r : 4;
    return f.way.length < 2 && r > (f.own ? 14 : 2.5 * name.length) && Math.hypot(x, y) < r && <text transform={`scale(${km})`} x={x} y={y}>{name}</text>;
  };
  const field = (f: NonNullable<Item["field"]>, p: { x: number; z: number }, i: Item) => (
    <g key={i.key} data-item={i.key} transform={`translate(${p.x} ${-p.z})`} style={{ color: tint(ware && f.wares.includes(ware) ? [ware] : f.wares) }}
      className={cx("plan-field", ware && (f.wares.includes(ware) ? "plan-field-lit" : "plan-field-dim"), f.own && "plan-field-own", (!wide(i) || i.key === selected) && "plan-field-loose", i.key === selected && "plan-field-selected")}>
      <title>{fieldName(f)}</title>
      {f.way.length > 1 ? <path d={pathOf(i.key === selected && belt ? belt : f.way)} style={{ strokeWidth: Math.max(2 * f.radius, 6 * km) }} /> : <circle r={Math.max(f.radius, 7 * km)} />}
      {label(f, p)}
    </g>
  );
  const across = (f: { way: unknown[]; radius: number }) => t(f.way.length > 1 ? "%1 km thick" : "%1 km across", formatDecimal(Math.round(f.radius / 50) / 10, undefined, undefined, true));
  const thick = current?.field && current.field.way.length > 1 ? t("Thickness") : t("Diameter");
  // the shape a field of the game has without the mod, or has as long as a change is not saved
  const saved = current?.field && !current.field.own ? [...plan.fields, ...plan.gone].find((f) => `field:${f.id}` === current.key) : undefined;
  const made = current && changes.made[current.key];
  const first = saved?.shape ?? (saved && (made?.way || made?.radius !== undefined) ? { way: saved.way, radius: saved.radius } : undefined);
  const out = goneFields(plan, changes);
  const limit = limitOf(values);
  const missing = columns && current?.field && !current.field.wares.some((w) => depositsOf(values("resourceareas").rows ?? []).some((d) => d.ware === w));
  const largest = (f: PlanField) => Math.max(200, Math.ceil((2 * (plan.fields.find((o) => o.id === f.id)?.radius ?? 0)) / 1000));
  // where the game has it, or where it is as long as the move is not saved
  const was = current && (current.spot?.was ?? current.field?.was ?? (changes.moved[current.key] && (current.spot ?? plan.fields.find((f) => `field:${f.id}` === current.key))));
  // the same in 3D
  const seen = useMemo(() => !solid ? [] : [
    ...items.map((i): Seen => {
      const at = { key: i.key, x: i.x, y: i.y, z: i.z };
      if (i.field) return { ...at, kind: "field", label: fieldName(i.field), colour: tint(i.field.wares), radius: i.field.radius, way: i.field.way, rock: i.field.wares.some((w) => colour(w) === "rock" || colour(w) === "ice" || colour(w) === "rawscrap") };
      if (i.kind === "station") return { ...at, kind: "station", label: i.spot ? stationType(i.spot.name) : itemName(i), colour: "var(--text-dim)" };
      const accelerator = isAccelerator(plan, i), way = i.kind === "highway";
      return { ...at, kind: way ? "highway" : accelerator ? "accelerator" : "gate", label: connections.includes(i) ? wayLabel(i) : "", colour: accelerator ? "var(--plan-accelerator)" : "var(--accent)", ...(way ? { leaves: !i.spot || i.spot.away } : { yaw: i.yaw ?? 0 }) };
    }),
    ...roads.filter((h) => h.way.length > 1).map((h): Seen => ({ key: `road:${h.id}`, kind: "road", x: 0, y: 0, z: 0, way: h.way, label: "", colour: "var(--plan-lane)" })),
  ], [solid, items, looks, wares, factions, sectors]);  // eslint-disable-line react-hooks/exhaustive-deps
  const spotsChanged = Object.keys(changes.to).length > 0 || Object.keys(changes.model).length > 0 || Object.keys(changes.turned).length > 0 || Object.keys(changes.look).length > 0 || changes.added.some((a) => a.kind !== "field") || [...changes.gone, ...Object.keys(changes.moved)].some((k) => !k.startsWith("field:"));
  const fieldsChanged = changes.added.some((a) => a.kind === "field") || [...changes.gone, ...Object.keys(changes.moved)].some((k) => k.startsWith("field:")) || Object.keys(changes.made).length > 0;
  return (
    <div className="plan">
      <div className="plan-view">
      <div ref={box} className="plan-box" tabIndex={0} aria-label={t("%1 from above", name)} onKeyDown={key} onPointerDown={down} onPointerMove={move} onPointerUp={up} onPointerCancel={up} onDoubleClick={addPoint}>
        <svg width={size.w} height={size.h} viewBox={viewBox}>
          {[1, 2, 3, 4, 5, 6, 7, 8].map((n) => (
            <g key={n} className="plan-ring">
              <circle r={n * step} />
              <text transform={`translate(0 ${-n * step - 3 * km}) scale(${km})`}>{Math.round((n * step) / 1000)} km</text>
            </g>
          ))}
          <path className="plan-ring" d={`M${-6 * km} 0H${6 * km}M0 ${-6 * km}V${6 * km}`} />
          {limit && Number.isFinite(limit.wide + limit.deep) && (
            <rect className="plan-bounds" x={limit.x - limit.wide} y={-limit.z - limit.deep} width={2 * limit.wide} height={2 * limit.deep}><title>{t("The deposits stay in this box")}</title></rect>
          )}
          {/* (the small ones on top of the wide ones) */}
          {items.filter((i) => i.field).sort((a, b) => b.field!.radius - a.field!.radius).map((i) => field(i.field!, placed(i), i))}
          {roads.map((h) => h.way.length > 1 && (
            <g key={h.id} data-road={h.id} className={cx("plan-road plan-lane", h === road && "plan-road-selected")}>
              <title>{highwayName(h)}</title>
              <path className="plan-grip" d={pathOf(h.way)} /><path d={pathOf(h.way)} />
              <path className="plan-lane-end" transform={laneEnd(h.way, km)} d="M-5 4L0 -5L5 4Z" />
            </g>
          ))}
          {items.filter((i) => i.kind !== "field").map((i) => {
            const p = placed(i);
            return (
              <g key={i.key} data-item={i.key} className={cx("plan-spot", `plan-${i.kind}`, isAccelerator(plan, i) && "plan-accelerator", i.key === selected && "plan-spot-selected")} transform={`translate(${p.x} ${-p.z}) scale(${km})`}>
                <title>{itemName(i)}</title>
                <circle className="plan-grip" r={11} />
                {i.kind === "gate" && <GateFront yaw={i.key === selected ? yaw : (i.yaw ?? 0)} />}
                {i.kind === "gate" && i.key === selected && <g data-turn transform={`rotate(${yaw})`} className="plan-turn"><title>{t("Turn the gate")}</title><path d="M0 -24V-37" /><circle cy={-43} r={6} /></g>}
                {i.kind === "station" ? <rect x={-5} y={-5} width={10} height={10} /> : <WayMark highway={i.kind === "highway"} accelerator={isAccelerator(plan, i)} />}
                {connections.includes(i) && <text y={i.kind === "highway" ? 21 : -13}>{wayLabel(i)}</text>}
              </g>
            );
          })}
          {belt && current && (
            <g className="plan-course" transform={`translate(${placed(current).x} ${-placed(current).z})`}>
              <path d={pathOf(belt)} />
              {chosen && (["before", "after"] as const).filter((s) => chosen[s] > 0).map((side) => {
                const far = (side === "after" ? 1 : -1) * chosen[side], x = chosen.x + far * chosen.tx, z = chosen.z + far * chosen.tz;
                return <g key={side}><path className="plan-course-arm" d={`M${chosen.x},${-chosen.z}L${x},${-z}`} /><rect data-point={point} data-side={side} transform={`translate(${x} ${-z}) scale(${km})`} x={-5} y={-5} width={10} height={10} /></g>;
              })}
              {ends.map(({ end, from, to }) => (
                <g key={end} data-extend={end} className="plan-course-more">
                  <title>{t("Make the belt longer")}</title>
                  <path d={`M${from.x},${-from.z}L${to[0]},${-to[2]}`} />
                  <g transform={`translate(${to[0]} ${-to[2]}) scale(${km})`}><circle r={9} /><path d="M-4 0H4M0 -4V4" /></g>
                </g>
              ))}
              {belt.map((p, i) => <circle key={i} data-point={i} className={cx(i === point && "plan-course-chosen")} transform={`translate(${p.x} ${-p.z}) scale(${km})`} r={7} />)}
            </g>
          )}
        </svg>
        {/* (the plan takes the pointer for dragging: a button in it would get no click) */}
        <div className="plan-whole" onPointerDown={(e) => e.stopPropagation()}>
          <Button icon={Glyph.Cube} data-3d="on" onClick={() => setSolid(true)}>{t("3D view")}</Button>
          <IconButton icon={Glyph.Map} label={t("Whole sector")} onClick={() => setShown(null)} />
        </div>
      </div>
      {solid && <Suspense fallback={<div className="plan-3d"><Skeleton /></div>}><Sector3d name={name} seen={seen} selected={selected} onSelect={setSelected} onBack={() => setSolid(false)} /></Suspense>}
      </div>
      <div className="plan-side">
        <div className="plan-add">
          <Button icon={Glyph.Add} data-plan="field" disabled={!plan.ready.length} onClick={addField}>{t("Field")}</Button>
          <Button icon={Glyph.Add} data-plan="way" title={t("To another sector. Within a cluster it is a superhighway, within a star system an accelerator, else a gate.")} onClick={() => setAdding("way")}>{t("Connection")}</Button>
          <Button icon={Glyph.Add} data-plan="station" disabled={!plan.designs.length} onClick={() => setAdding("station")}>{t("Station")}</Button>
        </div>
        {current && belt && chosen ? (
          <>
            <div className="section-title">{t("Point %1 of %2", point + 1, belt.length)}</div>
            {([["x", t("East")], ["z", t("North")], ["y", t("Height")]] as const).map(([axis, label]) => (
              <div key={axis} className="form-row"><span className="form-label">{label}</span><div className="form-control">
                <NumberField value={Math.round((current[axis] + chosen[axis]) / 100) / 10} step={1} min={axis === "y" ? -200 : undefined} max={axis === "y" ? 200 : undefined} ariaLabel={label}
                  onCommit={(n) => {
                    const to = { x: current.x + chosen.x, y: current.y + chosen.y, z: current.z + chosen.z, [axis]: Math.round(n * 1000) };
                    course(bendTo(belt, point, to.x, to.y, to.z));
                  }} /><span className="form-unit">km</span>
              </div></div>
            ))}
            {!isSmooth(belt, point) && <Button icon={Glyph.Reset} className="map-add" data-plan="smooth" onClick={() => course(smoothWay(belt, (i) => i === point))}>{t("Smooth automatically")}</Button>}
            {belt.length > 2 && <Button icon={Glyph.Delete} className="map-add" data-plan="no-point" onClick={loseGrip}>{t("Delete the point")}</Button>}
            <Button className="map-add" data-plan="belt" onClick={() => setPoint(-1)}>{t("Whole belt")}</Button>
          </>
        ) : current ? (
          <>
            <div className="section-title">{itemName(current)}</div>
            {current.field && !current.field.round && <p className="map-note">{across(current.field)}</p>}
            {current.field && <>
              <span className="form-label">{t("What is in it")}</span>
              <div className="plan-wares">
                {[...new Set([...offered, ...current.field.wares])].map((w) => {
                  const on = current.field!.wares.includes(w), last = on && current.field!.wares.length === 1;
                  return <Checkbox key={w} checked={on} disabled={last} label={wareName(w)} title={last ? t("A field holds one resource at least.") : undefined}
                    onChange={(yes) => change(fillField(plan, changes, current.key, { wares: yes ? [...current.field!.wares, w] : current.field!.wares.filter((o) => o !== w) }))} />;
                })}
              </div>
            </>}
            {missing && <p className="form-warning">{t("No deposits of this kind are set: there is nothing to mine here. Add the resource below.")}</p>}
            {current.field?.round && (
              <div className="form-row"><span className="form-label">{thick}</span><div className="form-control">
                <NumberField value={Math.round(current.field.radius / 50) / 10} step={5} min={5} max={largest(current.field)} ariaLabel={thick} onCommit={(n) => change(fillField(plan, changes, current.key, { radius: n * 500 }))} /><span className="form-unit">km</span>
              </div></div>
            )}
            {([["x", t("East")], ["z", t("North")], ["y", t("Height")]] as const).map(([axis, label]) => (
              <div key={axis} className="form-row"><span className="form-label">{label}</span><div className="form-control">
                <NumberField value={Math.round(current[axis] / 100) / 10} step={1} min={axis === "y" ? -200 : undefined} max={axis === "y" ? 200 : undefined} ariaLabel={label} onCommit={(n) => place(current, { [axis]: Math.round(n * 1000) })} /><span className="form-unit">km</span>
              </div></div>
            ))}
            {current.kind === "gate" && <>
              <div className="form-row"><span className="form-label" title={t("Where its front looks from above: 0 is north, 90 east. Ships come out there.")}>{t("Direction")}</span><div className="form-control">
                <NumberField value={Math.round(yaw * 10) / 10} step={5} min={-180} max={360} ariaLabel={t("Direction")} onCommit={(n) => change(turnGate(plan, changes, current.key, n))} /><span className="form-unit">{"\u00B0"}</span>
              </div></div>
              {Math.abs(Math.round(toMiddle(current)) - Math.round(yaw)) > 1 && <Button className="map-add" data-plan="to-middle" onClick={() => change(turnGate(plan, changes, current.key, toMiddle(current)))}>{t("Turn to the sector's middle")}</Button>}
              {(current.spot?.wasYaw !== undefined || changes.turned[current.key] !== undefined) && current.spot && Math.abs((current.spot.wasYaw ?? current.spot.yaw ?? 0) - yaw) > 0.1 && <Button icon={Glyph.Reset} className="map-add" data-plan="yaw" onClick={() => change(turnGate(plan, changes, current.key, current.spot!.wasYaw ?? current.spot!.yaw ?? 0))}>{t("Original direction")}</Button>}
            </>}
            {isWay(current) && (
              <div className="form-row"><span className="form-label">{t("Leads to")}</span><div className="form-control">
                {current.kind === "gate" || plan.beside.some((b) => !taken(b.macro)) ? <ValueButton aria-label={t("Leads to")} data-plan="lead" onClick={() => setAdding("other")}>{wayLabel(current)}</ValueButton> : wayLabel(current)}
              </div></div>
            )}
            {current.kind === "gate" && (
              <div className="form-row"><span className="form-label">{t("Model")}</span><div className="form-control">
                <SelectField ariaLabel={t("Model")} value={(current.model ?? "").toLowerCase()} onChange={(m) => change(chooseModel(plan, changes, current.key, m))}
                  options={[{ value: "", label: automatic }, ...plan.models.map((m) => ({ value: m.macro.toLowerCase(), label: t(m.label) })),
                    ...(current.model && !plan.models.some((m) => m.macro.toLowerCase() === current.model!.toLowerCase()) ? [{ value: current.model.toLowerCase(), label: current.model }] : [])]} />
              </div></div>
            )}
            {current.kind === "highway" && <>
              <p className="map-note">{!current.spot ? t("Both directions begin and end here, side by side.") : current.spot.away ? t("Ships leave the sector here.") : t("Ships arrive in the sector here.")}</p>
              <Button icon={Glyph.Open} className="map-add" data-plan="course" onClick={() => openDocument(entityDoc("cluster", plan.cluster))}>{t("Course in the cluster")}</Button>
              {looks && superLook && <LookFields looks={looks} highway={superLook} choices={changes.look} all={looks.highways.filter((h) => h.super)} onChange={setLook} />}
            </>}
            {belt && <p className="map-note">{t("Drag the points to bend the belt. A double-click on its line adds one.")}</p>}
            {first && <Button icon={Glyph.Reset} className="map-add" data-plan="shape" onClick={() => change(fillField(plan, changes, current.key, first))}>{t("Original shape")}</Button>}
            {current.field?.round && !belt && <Button className="map-add" data-plan="to-belt" onClick={() => course(shortBelt(), { radius: Math.min(8000, current.field!.radius) })}>{t("Turn into a belt")}</Button>}
            {belt && current.field!.own && <Button className="map-add" data-plan="to-round" onClick={() => course([], { radius: 25_000 })}>{t("Turn into a round field")}</Button>}
            {current.spot?.kind === "station" && <Button icon={Glyph.Open} className="map-add" onClick={() => openDocument(entityDoc("startstation", current.spot!.id))}>{t("Open the station")}</Button>}
            {was && <Button icon={Glyph.Reset} className="map-add" data-plan="original" onClick={() => place(current, was)}>{t("Original place")}</Button>}
            {current.field && <Button icon={Glyph.Duplicate} className="map-add" data-plan="duplicate" onClick={() => duplicate(current)}>{t("Duplicate")}</Button>}
            {removable(current) && <Button icon={Glyph.Delete} className="map-add" data-plan="remove" onClick={remove}>{t("Take out")}</Button>}
          </>
        ) : road && looks ? (
          <>
            <div className="section-title">{highwayName(road)}</div>
            <LookFields looks={looks} highway={road} choices={changes.look} all={roads} onChange={setLook} />
            <Button className="map-add" data-plan="no-road" onClick={() => setSelected("")}>{t("Whole sector")}</Button>
          </>
        ) : <p className="map-note">{t("Drag connections, stations and fields to move them. Click a wide field first.")}</p>}
        {!current && !road && connections.length > 0 && <>
          <div className="section-title">{t("Connections")}</div>
          <div>
            {connections.map((i) => {
              const accelerator = isAccelerator(plan, i);
              return (
                <button key={i.key} type="button" className="deposit-head" data-way={accelerator ? "accelerator" : i.kind} onClick={() => setSelected(i.key)}>
                  <svg className={cx("plan-way", `plan-${i.kind}`, accelerator && "plan-accelerator")} viewBox="-9 -9 18 18" aria-hidden><WayMark highway={i.kind === "highway"} accelerator={accelerator} /></svg>
                  <span className="deposit-name">{wayLabel(i)}</span><span className="map-count">{wayKind(i)}</span>
                </button>
              );
            })}
          </div>
        </>}
        {!current && !road && roads.length > 0 && <>
          <div className="section-title">{t("Highways")}</div>
          <div>{roads.map((h) => (
            <button key={h.id} type="button" className="deposit-head" data-list={`road:${h.id}`} onClick={() => setSelected(`road:${h.id}`)}>
              <svg className="plan-way plan-road plan-lane" viewBox="-9 -9 18 18" aria-hidden><path d="M-8 4C-3 -6 3 6 8 -4" /></svg><span className="deposit-name">{highwayName(h)}</span>
            </button>
          ))}</div>
        </>}
        {!current && !road && items.some((i) => i.field) && <>
          <div className="section-title">{t("Fields")}</div>
          <div>{items.filter((i) => i.field).map((i) => (
            <button key={i.key} type="button" className="deposit-head" data-list={i.key} onClick={() => setSelected(i.key)}>
              <span className="deposit-dot" style={{ background: tint(i.field!.wares) }} /><span className="deposit-name">{fieldName(i.field!)}</span><span className="map-count">{across(i.field!)}</span>
            </button>
          ))}</div>
        </>}
        {columns && (
          <SectorResources plan={plan} items={items} columns={columns} value={values} original={original} onChange={onValues} selected={current?.field}
            ware={ware} onWare={setWare} wareName={wareName} tint={tint} />
        )}
        {out.length > 0 && !current && <>
          <div className="section-title">{t("Fields taken out")}</div>
          {out.map((i) => (
            <div key={i.key} className="plan-gone"><span>{fieldName(i.field!)}</span><IconButton icon={Glyph.Undo} label={t("Put back")} onClick={() => { change(bringBack(changes, i)); setSelected(i.key); }} /></div>
          ))}
        </>}
        {plan.loose > 0 && !current && <p className="map-note">{t("Stations the game finds a place for: %1", plan.loose)}</p>}
        {spotsChanged && <p className="map-note">{t("Look at changed connections and stations in a new game: a saved game may keep the old ones.")}</p>}
        {plan.automatic && fieldsChanged && <p className="map-note">{t("Once saved, the fields stay where you put them, also when you change the resources.")}</p>}
        {plan.canPlace && plan.fields.some((f) => f.own) && !current && (
          <Button variant="quiet" className="map-add" data-plan="anew" disabled={dirty} title={dirty ? t("Save or discard your changes first.") : t("Takes out the fields you placed and lets X4Kit place them again.")} onClick={() => void anew()}>{t("Place fields automatically")}</Button>
        )}
      </div>
      {adding === "way" && <EntityPicker kind="sector" title={t("Sector it leads to")} filter={(r) => !taken(r.id)} onCancel={() => setAdding("")} onPick={(id) => add(inCluster(plan, id) ? "highway" : "gate", id)} />}
      {adding === "other" && current && (
        <EntityPicker kind="sector" title={t("Sector it leads to")} filter={(r) => !taken(r.id) && inCluster(plan, r.id) === (current.kind === "highway")} onCancel={() => setAdding("")}
          onPick={(id) => { change(leadTo(plan, changes, current.key, id)); setAdding(""); }} />
      )}
      {adding === "station" && (
        <Picker title={t("Choose: %1", t("Station"))} placeholder={t("Search by name")} onCancel={() => setAdding("")} onPick={(id) => add("station", id)}
          entries={plan.designs.map((d) => ({ key: d.station, label: designName(d) })).sort((a, b) => a.label.localeCompare(b.label))} />
      )}
    </div>
  );
}
