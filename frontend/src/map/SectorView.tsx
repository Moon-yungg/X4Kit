// A sector from above, on top of its page: its gates, stations, asteroid and gas fields. They are dragged, added and taken out here, and
// saved with the page's other values, as part of its draft ("places"). The game's own fields and superhighways are shown to steer by.
import { useEffect, useMemo, useRef, useState, type KeyboardEvent as ReactKeyboardEvent, type MouseEvent as ReactMouseEvent, type PointerEvent as ReactPointerEvent } from "react";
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
import { Button, Checkbox, cx, formatDecimal, IconButton, NumberField, Picker, plainText, toast } from "../ui";
import { beyond, deletePoint, extendWay, insertPoint, isSmooth, mostPoints, movePoint, nearestOn, pathOf, pullHandle, shortBelt, smoothWay, type WayPoint } from "./course";
import { SectorResources, startRow, type Values } from "./SectorResources";
import { addItem, bringBack, copyField, depositsOf, fillField, grid, itemsOf, limitOf, freePlace, goneFields, mainFirst, moveItem, parseChanges, rowsFor, takeOut, view as viewOf, within, writeChanges, type Added, type Changes, type Extent, type Item, type Place, type Plan, type PlanField, type PlanSpot } from "./plan";
import { stationType } from "./SectorSide";

const colour = (ware: string) => ["ice", "hydrogen", "helium", "methane"].includes(ware) ? ware : ware.startsWith("raw") ? "rawscrap" : "rock";
const tint = (wares: string[]) => `var(--field-${new Set(wares.map(colour)).size > 1 ? "mixed" : colour(wares[0] ?? "")})`;  // no one ware's colour for a field of several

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

export function SectorView({ sector, name, doc, plan, values, original, columns, onValues, editable, dirty }: {
  sector: string;
  name: string;
  doc: string;
  plan: Plan;
  values: Values;  // the draft's: places (plan.ts Changes), resourceareas, bounds_..., centre_...
  original?: Row[];  // the game's resources, where the mod has others
  columns: Field[] | null;  // of a deposit; null: this version of the game has none
  onValues: (values: Record<string, Value>) => void;
  editable: boolean;  // a mod is open
  dirty: boolean;
}) {
  const wares = useEntities("ware").rows, factions = useEntities("faction").rows, sectors = useEntities("sector").rows;
  const [selected, setSelected] = useState("");
  const [dragged, setDragged] = useState<{ key: string; x: number; z: number } | null>(null);
  const [point, setPoint] = useState(-1);  // of the belt selected
  const [bent, setBent] = useState<WayPoint[] | null>(null);  // its course while one drags
  const [shown, setShown] = useState<Extent | null>(null);
  const [size, setSize] = useState({ w: 1, h: 1 });
  const [adding, setAdding] = useState<"" | "gate" | "station">("");
  const [ware, setWare] = useState("");  // its fields are lit
  const box = useRef<HTMLDivElement>(null);
  const value = values("places").text, onChange = (text: string) => onValues({ places: { text } });
  const press = useRef<{ x: number; y: number; view: Extent; item?: Item; on?: Item; bend?: { way: WayPoint[]; i: number; side?: "before" | "after"; fresh?: boolean }; moved: boolean } | null>(null);

  const changes = useMemo(() => parseChanges(value), [value]);
  const items = useMemo(() => itemsOf(plan, changes), [plan, changes]);
  const whole = useMemo(() => viewOf(plan), [plan]);
  const v = shown ?? whole, scale = Math.min(size.w, size.h) / v.across;  // pixels per metre
  const current = items.find((i) => i.key === selected);
  const belt = editable && current?.field && current.field.way.length > 1 ? (bent ?? current.field.way) : null;
  const chosen = belt && point >= 0 && point < belt.length ? belt[point] : null;
  useEffect(() => setPoint(-1), [selected]);

  const wheel = useRef<(e: WheelEvent) => void>(() => {});
  wheel.current = (e) => {
    e.preventDefault();  // (else the page scrolls along)
    const r = box.current!.getBoundingClientRect();
    const dx = e.clientX - r.left - size.w / 2, dy = e.clientY - r.top - size.h / 2;
    const across = Math.min(4_000_000, Math.max(40_000, v.across * Math.exp(e.deltaY / 500))), next = Math.min(size.w, size.h) / across;
    // the point under the pointer stays there
    setShown({ x: v.x + dx / scale - dx / next, z: v.z - dy / scale + dy / next, across });
  };
  useEffect(() => {
    const at = box.current!;
    const watch = new ResizeObserver(([e]) => setSize({ w: Math.max(1, e.contentRect.width), h: Math.max(1, e.contentRect.height) }));
    const turned = (e: WheelEvent) => wheel.current(e);
    watch.observe(at);
    at.addEventListener("wheel", turned, { passive: false });
    return () => {
      watch.disconnect();
      at.removeEventListener("wheel", turned);
    };
  }, []);

  const place = (item: Item, to: Partial<Place>) => {
    const next = { x: item.x, y: item.y, z: item.z, ...to };
    onChange(writeChanges(moveItem(plan, changes, item.key, { ...next, ...within(next.x, next.z, plan.reach) })));
  };
  // where one looks, and not right on what was added before; a field where there is room for it
  const n = changes.added.filter((a) => Math.hypot(a.x - v.x, a.z - v.z) < 80_000).length;
  const looked = within(Math.round(v.x + 12_000 * n), Math.round(v.z - 12_000 * n), plan.reach);
  const spare = () => freePlace([...items, ...plan.spots], v, plan.reach);
  const add = (kind: Added["kind"], what: string) => {
    const next = addItem(changes, { kind, what, y: 0, ...(kind === "field" ? spare() : looked) });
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
    const r = box.current!.getBoundingClientRect(), x = v.x + (e.clientX - r.left - size.w / 2) / scale - current.x, z = v.z - (e.clientY - r.top - size.h / 2) / scale - current.z;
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
    change(takeOut(changes, current.key));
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
    const key = (e.target as Element).closest("[data-item]")?.getAttribute("data-item");
    const on = items.find((i) => i.key === key);
    // a field that fills the view is chosen by a click first: until then dragging on it moves the view
    const item = on && (!wide(on) || on.key === selected) ? on : undefined;
    if (item) setSelected(item.key);
    press.current = { x: e.clientX, y: e.clientY, view: v, item, on, moved: false };
  };
  const at = (e: ReactPointerEvent, p: { x: number; y: number }, i: Item) => within(Math.round(i.x + (e.clientX - p.x) / scale), Math.round(i.z - (e.clientY - p.y) / scale), plan.reach);
  const bend = (e: ReactPointerEvent, p: { x: number; y: number }, b: { way: WayPoint[]; i: number; side?: "before" | "after" }) => {
    const w = b.way[b.i], dx = (e.clientX - p.x) / scale, dz = -(e.clientY - p.y) / scale;
    if (!b.side) return bendTo(b.way, b.i, current!.x + w.x + dx, current!.y + w.y, current!.z + w.z + dz);
    const sign = b.side === "after" ? 1 : -1;
    return pullHandle(b.way, b.i, b.side, sign * w.tx * w[b.side] + dx, sign * w.tz * w[b.side] + dz);
  };
  const move = (e: ReactPointerEvent) => {
    const p = press.current;
    if (!p) return;
    const dx = e.clientX - p.x, dy = e.clientY - p.y;
    if (!p.moved && Math.hypot(dx, dy) < 4) return;
    p.moved = true;
    if (p.bend) setBent(bend(e, p, p.bend));
    else if (p.item && editable) setDragged({ key: p.item.key, ...at(e, p, p.item) });
    else setShown({ ...p.view, x: p.view.x - dx / scale, z: p.view.z + dy / scale });
  };
  const up = (e: ReactPointerEvent) => {
    const p = press.current;
    press.current = null;
    setDragged(null);
    setBent(null);
    if (!p) return;
    if (p.bend) return (p.moved || p.bend.fresh) && e.type !== "pointercancel" ? void course(bend(e, p, p.bend)) : undefined;
    if (!p.moved) setPoint(-1);
    if (p.item && p.moved && editable && e.type !== "pointercancel") place(p.item, at(e, p, p.item));
    else if (!p.item && !p.moved) setSelected(p.on?.key ?? "");
  };
  const key = (e: ReactKeyboardEvent) => {
    const way = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key];
    if (!current || !editable) return;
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
  const spotName = (s: PlanSpot) =>
    s.kind === "station" ? [stationType(s.name), factionName(s.owner)].join(", ") : `${s.kind === "gate" ? t("Gate") : t("Superhighway")}: ${s.name || t("leads nowhere")}`;
  const designName = (d: Plan["designs"][number]) => [stationType(d.type), factionName(d.owner)].join(", ");
  const itemName = (i: Item) => {
    if (i.field) return fieldName(i.field);
    if (i.spot) return spotName(i.spot);
    if (i.kind === "gate") return `${t("Gate")}: ${sectorName(i.what!)}`;
    const design = plan.designs.find((d) => d.station === i.what);
    return design ? designName(design) : i.what!;
  };
  const gateLabel = (i: Item) => i.spot ? i.spot.name || t("leads nowhere") : sectorName(i.what!);
  const w = size.w / scale, h = size.h / scale, km = 1 / scale, step = grid(v.across);
  const placed = (i: Item) => (dragged?.key === i.key ? dragged : i);
  // low in a wide circle, or at the lower edge of the view where the circle goes on below it
  const label = (f: NonNullable<Item["field"]>, p: { x: number; z: number }) => {
    const r = f.radius * scale, name = fieldName(f), edge = (p.z - v.z) * scale + size.h / 2 - 14, big = r > 150, cut = big && edge < 0.8 * r;
    const x = cut ? (v.x - p.x) * scale : 0, y = cut ? edge : big ? 0.8 * r : 4;
    return f.way.length < 2 && r > (f.own ? 14 : 2.5 * name.length) && Math.hypot(x, y) < r && <text transform={`scale(${km})`} x={x} y={y}>{name}</text>;
  };
  const field = (f: NonNullable<Item["field"]>, p: { x: number; z: number }, i: Item) => (
    <g key={i.key} data-item={i.key} transform={`translate(${p.x} ${-p.z})`} style={{ color: tint(ware && f.wares.includes(ware) ? [ware] : f.wares) }}
      className={cx("plan-field", ware && (f.wares.includes(ware) ? "plan-field-lit" : "plan-field-dim"), f.own && "plan-field-own", editable && (!wide(i) || i.key === selected) && "plan-field-loose", i.key === selected && "plan-field-selected")}>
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
  const spotsChanged = changes.added.some((a) => a.kind !== "field") || [...changes.gone, ...Object.keys(changes.moved)].some((k) => !k.startsWith("field:"));
  const fieldsChanged = changes.added.some((a) => a.kind === "field") || [...changes.gone, ...Object.keys(changes.moved)].some((k) => k.startsWith("field:")) || Object.keys(changes.made).length > 0;
  return (
    <div className="plan">
      <div ref={box} className="plan-box" tabIndex={0} aria-label={t("%1 from above", name)} onKeyDown={key} onPointerDown={down} onPointerMove={move} onPointerUp={up} onPointerCancel={up} onDoubleClick={addPoint}>
        <svg width={size.w} height={size.h} viewBox={`${v.x - w / 2} ${-v.z - h / 2} ${w} ${h}`}>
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
          {plan.spots.filter((s) => s.kind === "highway").map((s) => (
            <g key={s.id} className="plan-highway" transform={`translate(${s.x} ${-s.z}) scale(${km})`}><title>{spotName(s)}</title><circle r={5} /></g>
          ))}
          {items.filter((i) => i.kind !== "field").map((i) => {
            const p = placed(i);
            return (
              <g key={i.key} data-item={i.key} className={cx("plan-spot", `plan-${i.kind}`, i.key === selected && "plan-spot-selected")} transform={`translate(${p.x} ${-p.z}) scale(${km})`}>
                <title>{itemName(i)}</title>
                <circle className="plan-grip" r={11} />
                {i.kind === "station" ? <rect x={-5} y={-5} width={10} height={10} /> : <circle className="plan-dot" r={6} />}
                {i.kind === "gate" && <text y={-13}>{gateLabel(i)}</text>}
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
        <div className="plan-whole"><IconButton icon={Glyph.Map} label={t("Whole sector")} onClick={() => setShown(null)} /></div>
      </div>
      <div className="plan-side">
        {editable && (
          <div className="plan-add">
            <Button icon={Glyph.Add} data-plan="field" disabled={!plan.ready.length} onClick={addField}>{t("Field")}</Button>
            <Button icon={Glyph.Add} data-plan="gate" onClick={() => setAdding("gate")}>{t("Gate")}</Button>
            <Button icon={Glyph.Add} data-plan="station" disabled={!plan.designs.length} onClick={() => setAdding("station")}>{t("Station")}</Button>
          </div>
        )}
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
            {current.field && !(current.field.round && editable) && <p className="map-note">{across(current.field)}</p>}
            {current.field && editable && <>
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
            {current.field?.round && editable && (
              <div className="form-row"><span className="form-label">{thick}</span><div className="form-control">
                <NumberField value={Math.round(current.field.radius / 50) / 10} step={5} min={5} max={largest(current.field)} ariaLabel={thick} onCommit={(n) => change(fillField(plan, changes, current.key, { radius: n * 500 }))} /><span className="form-unit">km</span>
              </div></div>
            )}
            {([["x", t("East")], ["z", t("North")], ["y", t("Height")]] as const).map(([axis, label]) => (
              <div key={axis} className="form-row"><span className="form-label">{label}</span><div className="form-control">
                <NumberField value={Math.round(current[axis] / 100) / 10} step={1} min={axis === "y" ? -200 : undefined} max={axis === "y" ? 200 : undefined} disabled={!editable} ariaLabel={label} onCommit={(n) => place(current, { [axis]: Math.round(n * 1000) })} /><span className="form-unit">km</span>
              </div></div>
            ))}
            {belt && <p className="map-note">{t("Drag the points to bend the belt. A double-click on its line adds one.")}</p>}
            {editable && first && <Button icon={Glyph.Reset} className="map-add" data-plan="shape" onClick={() => change(fillField(plan, changes, current.key, first))}>{t("Original shape")}</Button>}
            {editable && current.field?.round && !belt && <Button className="map-add" data-plan="to-belt" onClick={() => course(shortBelt(), { radius: Math.min(8000, current.field!.radius) })}>{t("Turn into a belt")}</Button>}
            {belt && current.field!.own && <Button className="map-add" data-plan="to-round" onClick={() => course([], { radius: 25_000 })}>{t("Turn into a round field")}</Button>}
            {current.spot?.kind === "station" && <Button icon={Glyph.Open} className="map-add" onClick={() => openDocument(entityDoc("startstation", current.spot!.id))}>{t("Open the station")}</Button>}
            {editable && was && <Button icon={Glyph.Reset} className="map-add" data-plan="original" onClick={() => place(current, was)}>{t("Original place")}</Button>}
            {editable && current.field && <Button icon={Glyph.Duplicate} className="map-add" data-plan="duplicate" onClick={() => duplicate(current)}>{t("Duplicate")}</Button>}
            {editable && removable(current) && <Button icon={Glyph.Delete} className="map-add" data-plan="remove" onClick={remove}>{t("Take out")}</Button>}
          </>
        ) : <p className="map-note">{editable ? t("Drag gates, stations and fields to move them. Click a wide field first.") : t("Open a mod first: changes are saved into it.")}</p>}
        {!current && items.some((i) => i.field) && <>
          <div className="section-title">{t("Fields")}</div>
          <div>{items.filter((i) => i.field).map((i) => (
            <button key={i.key} type="button" className="deposit-head" data-list={i.key} onClick={() => setSelected(i.key)}>
              <span className="deposit-dot" style={{ background: tint(i.field!.wares) }} /><span className="deposit-name">{fieldName(i.field!)}</span><span className="map-count">{across(i.field!)}</span>
            </button>
          ))}</div>
        </>}
        {columns && (
          <SectorResources plan={plan} items={items} columns={columns} value={values} original={original} onChange={onValues} selected={current?.field}
            ware={ware} onWare={setWare} wareName={wareName} tint={tint} editable={editable} />
        )}
        {out.length > 0 && !current && <>
          <div className="section-title">{t("Fields taken out")}</div>
          {out.map((i) => (
            <div key={i.key} className="plan-gone"><span>{fieldName(i.field!)}</span>{editable && <IconButton icon={Glyph.Undo} label={t("Put back")} onClick={() => { change(bringBack(changes, i)); setSelected(i.key); }} />}</div>
          ))}
        </>}
        {plan.loose > 0 && !current && <p className="map-note">{t("Stations the game finds a place for: %1", plan.loose)}</p>}
        {spotsChanged && <p className="map-note">{t("Look at moved gates and stations in a new game: a saved game may keep the old places.")}</p>}
        {plan.automatic && fieldsChanged && <p className="map-note">{t("Once saved, the fields stay where you put them, also when you change the resources.")}</p>}
        {editable && plan.canPlace && plan.fields.some((f) => f.own) && !current && (
          <Button variant="quiet" className="map-add" data-plan="anew" disabled={dirty} title={dirty ? t("Save or discard your changes first.") : t("Takes out the fields you placed and lets X4Kit place them again.")} onClick={() => void anew()}>{t("Place fields automatically")}</Button>
        )}
      </div>
      {adding === "gate" && <EntityPicker kind="sector" title={t("Sector the gate leads to")} exclude={[sector]} onCancel={() => setAdding("")} onPick={(id) => add("gate", id)} />}
      {adding === "station" && (
        <Picker title={t("Choose: %1", t("Station"))} placeholder={t("Search by name")} onCancel={() => setAdding("")} onPick={(id) => add("station", id)}
          entries={plan.designs.map((d) => ({ key: d.station, label: designName(d) })).sort((a, b) => a.label.localeCompare(b.label))} />
      )}
    </div>
  );
}
