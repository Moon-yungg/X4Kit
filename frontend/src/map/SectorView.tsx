// A sector from above, on top of its page: its gates, stations, asteroid and gas fields. They are dragged, added and taken out here, and
// saved with the page's other values, as part of its draft ("places"). The game's own fields and superhighways are shown to steer by.
import { useEffect, useMemo, useRef, useState, type KeyboardEvent as ReactKeyboardEvent, type PointerEvent as ReactPointerEvent } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { EntityPicker } from "../entities/EntityPicker";
import { useEntities } from "../entities/model";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askQuestion } from "../shell/questions";
import { untilReloaded } from "../shell/reload";
import { openDocument } from "../shell/workbench";
import { Button, cx, IconButton, NumberField, Picker, plainText, SelectField, toast } from "../ui";
import { addItem, grid, itemsOf, mainFirst, moveItem, parseChanges, takeOut, view as viewOf, within, writeChanges, type Added, type Extent, type Item, type Place, type Plan, type PlanSpot } from "./plan";
import { stationType } from "./SectorSide";

const tint = (wares: string[]) => `var(--field-${["ice", "hydrogen", "helium", "methane"].includes(wares[0]) ? wares[0] : wares[0]?.startsWith("raw") ? "rawscrap" : "rock"})`;

// null: not known yet, or a sector that is on no map
export function useSectorPlan(sector: string | null): Plan | null {
  const generation = useGeneration();
  const [plan, setPlan] = useState<Plan | null>(null);
  useEffect(() => {
    if (!sector) return setPlan(null);
    let live = true;
    request<Plan>("map.sectorPlan", { sector, lang: gameLanguage() }).then((p) => {
      for (const f of [...p.fields, ...p.ready]) f.wares = mainFirst(f.wares);
      for (const s of p.spots) s.name = plainText(s.name);
      if (live) setPlan({ ...p, clusterName: plainText(p.clusterName) });
    }, () => live && setPlan(null));
    return () => {
      live = false;
    };
  }, [sector, generation]);
  return plan;
}

export function SectorView({ sector, name, doc, plan, value, onChange, editable, dirty }: {
  sector: string;
  name: string;
  doc: string;
  plan: Plan;
  value: string;  // plan.ts Changes
  onChange: (value: string) => void;
  editable: boolean;  // a mod is open
  dirty: boolean;
}) {
  const wares = useEntities("ware").rows, factions = useEntities("faction").rows, sectors = useEntities("sector").rows;
  const [selected, setSelected] = useState("");
  const [dragged, setDragged] = useState<{ key: string; x: number; z: number } | null>(null);
  const [shown, setShown] = useState<Extent | null>(null);
  const [size, setSize] = useState({ w: 1, h: 1 });
  const [adding, setAdding] = useState<"" | "gate" | "station">("");
  const box = useRef<HTMLDivElement>(null);
  const press = useRef<{ x: number; y: number; view: Extent; item?: Item; moved: boolean } | null>(null);

  const changes = useMemo(() => parseChanges(value), [value]);
  const items = useMemo(() => itemsOf(plan, changes), [plan, changes]);
  const whole = useMemo(() => viewOf(plan), [plan]);
  const v = shown ?? whole, scale = Math.min(size.w, size.h) / v.across;  // pixels per metre
  const current = items.find((i) => i.key === selected);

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
  const add = (kind: Added["kind"], what: string) => {
    // where one looks, and not right on what was added before
    const n = changes.added.filter((a) => Math.hypot(a.x - v.x, a.z - v.z) < 80_000).length;
    const next = addItem(changes, { kind, what, y: 0, ...within(Math.round(v.x + 12_000 * n), Math.round(v.z - 12_000 * n), plan.reach) });
    onChange(writeChanges(next));
    setSelected(next.added[next.added.length - 1].key);
    setAdding("");
  };
  const removable = (i: Item) => i.kind !== "gate" || !i.spot || !!i.spot.linked;
  const remove = () => {
    if (!current || !removable(current)) return;
    onChange(writeChanges(takeOut(changes, current.key)));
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
    const key = (e.target as Element).closest("[data-item]")?.getAttribute("data-item");
    const item = items.find((i) => i.key === key);
    if (item) setSelected(item.key);
    press.current = { x: e.clientX, y: e.clientY, view: v, item, moved: false };
  };
  const at = (e: ReactPointerEvent, p: { x: number; y: number }, i: Item) => within(Math.round(i.x + (e.clientX - p.x) / scale), Math.round(i.z - (e.clientY - p.y) / scale), plan.reach);
  const move = (e: ReactPointerEvent) => {
    const p = press.current;
    if (!p) return;
    const dx = e.clientX - p.x, dy = e.clientY - p.y;
    if (!p.moved && Math.hypot(dx, dy) < 4) return;
    p.moved = true;
    if (p.item && editable) setDragged({ key: p.item.key, ...at(e, p, p.item) });
    else setShown({ ...p.view, x: p.view.x - dx / scale, z: p.view.z + dy / scale });
  };
  const up = (e: ReactPointerEvent) => {
    const p = press.current;
    press.current = null;
    setDragged(null);
    if (!p) return;
    if (p.item && p.moved && editable && e.type !== "pointercancel") place(p.item, at(e, p, p.item));
    else if (!p.item && !p.moved) setSelected("");
  };
  const key = (e: ReactKeyboardEvent) => {
    const way = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key];
    if (!current || !editable) return;
    if (way) place(current, { x: current.x + way[0] * (e.shiftKey ? 10_000 : 1000), z: current.z + way[1] * (e.shiftKey ? 10_000 : 1000) });
    else if (e.key === "Delete") remove();
    else return;
    e.preventDefault();
  };

  const wareName = (id: string) => wares?.find((w) => w.id.toLowerCase() === id)?.name ?? id;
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
  const field = (f: NonNullable<Item["field"]>, p: { x: number; z: number }, itemKey?: string) => (
    <g key={itemKey ?? f.id} data-item={itemKey} transform={`translate(${p.x} ${-p.z})`} style={{ color: tint(f.wares) }} className={cx("plan-field", itemKey && "plan-field-own", itemKey && itemKey === selected && "plan-field-selected")}>
      <title>{itemKey ? fieldName(f) : `${fieldName(f)}\n${t("From the game: it stays where it is.")}`}</title>
      {f.way.length > 1 ? <polyline points={f.way.map(([x, z]) => `${x},${-z}`).join(" ")} style={{ strokeWidth: Math.max(2 * f.radius, 6 * km) }} /> : <circle r={Math.max(f.radius, 7 * km)} />}
      {itemKey && f.radius * scale > 14 && <text transform={`scale(${km})`} y={4}>{wareName(f.wares[0] ?? "")}{f.wares.length > 1 ? " \u2026" : ""}</text>}
    </g>
  );
  // where the game has it, or where it is as long as the move is not saved
  const was = current && (current.spot?.was ?? (changes.moved[current.key] && (current.spot ?? plan.fields.find((f) => `field:${f.id}` === current.key))));
  const spotsChanged = changes.added.some((a) => a.kind !== "field") || [...changes.gone, ...Object.keys(changes.moved)].some((k) => !k.startsWith("field:"));
  const fieldsChanged = changes.added.some((a) => a.kind === "field") || [...changes.gone, ...Object.keys(changes.moved)].some((k) => k.startsWith("field:"));
  return (
    <div className="plan">
      <div ref={box} className="plan-box" tabIndex={0} aria-label={t("%1 from above", name)} onKeyDown={key} onPointerDown={down} onPointerMove={move} onPointerUp={up} onPointerCancel={up}>
        <svg width={size.w} height={size.h} viewBox={`${v.x - w / 2} ${-v.z - h / 2} ${w} ${h}`}>
          {[1, 2, 3, 4, 5, 6, 7, 8].map((n) => (
            <g key={n} className="plan-ring">
              <circle r={n * step} />
              <text transform={`translate(0 ${-n * step - 3 * km}) scale(${km})`}>{Math.round((n * step) / 1000)} km</text>
            </g>
          ))}
          <path className="plan-ring" d={`M${-6 * km} 0H${6 * km}M0 ${-6 * km}V${6 * km}`} />
          {plan.bounds.wide > 0 && plan.bounds.deep > 0 && (
            <rect className="plan-bounds" x={plan.bounds.x - plan.bounds.wide} y={-plan.bounds.z - plan.bounds.deep} width={2 * plan.bounds.wide} height={2 * plan.bounds.deep}><title>{t("Where the resources lie")}</title></rect>
          )}
          {plan.fields.filter((f) => !f.own).map((f) => field(f, f))}
          {items.map((i) => i.field && field(i.field, placed(i), i.key))}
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
        </svg>
        <div className="plan-whole"><IconButton icon={Glyph.Map} label={t("Whole sector")} onClick={() => setShown(null)} /></div>
      </div>
      <div className="plan-side">
        {editable && (
          <div className="plan-add">
            <div className="plan-add-field"><SelectField ariaLabel={t("Add a field")} value="" onChange={(r) => r && add("field", r)} options={[{ value: "", label: t("Add a field") }, ...plan.ready.map((r) => ({ value: r.region, label: fieldName(r) }))]} /></div>
            <Button icon={Glyph.Add} data-plan="gate" onClick={() => setAdding("gate")}>{t("Gate")}</Button>
            <Button icon={Glyph.Add} data-plan="station" disabled={!plan.designs.length} onClick={() => setAdding("station")}>{t("Station")}</Button>
          </div>
        )}
        {current ? (
          <>
            <div className="section-title">{itemName(current)}</div>
            {([["x", t("East")], ["z", t("North")], ["y", t("Height")]] as const).map(([axis, label]) => (
              <div key={axis} className="form-row"><span className="form-label">{label}</span><div className="form-control">
                <NumberField value={Math.round(current[axis] / 100) / 10} step={1} min={axis === "y" ? -200 : undefined} max={axis === "y" ? 200 : undefined} disabled={!editable} ariaLabel={label} onCommit={(n) => place(current, { [axis]: Math.round(n * 1000) })} /><span className="form-unit">km</span>
              </div></div>
            ))}
            {current.spot?.kind === "station" && <Button icon={Glyph.Open} className="map-add" onClick={() => openDocument(entityDoc("startstation", current.spot!.id))}>{t("Open the station")}</Button>}
            {editable && was && <Button icon={Glyph.Reset} className="map-add" data-plan="original" onClick={() => place(current, was)}>{t("Original place")}</Button>}
            {editable && removable(current) && <Button icon={Glyph.Delete} className="map-add" data-plan="remove" onClick={remove}>{t("Take out")}</Button>}
          </>
        ) : <p className="map-note">{editable ? t("Drag gates, stations and your fields to move them.") : t("Open a mod first: changes are saved into it.")}</p>}
        {plan.loose > 0 && !current && <p className="map-note">{t("For %1 more stations the game finds a place itself.", plan.loose)}</p>}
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
