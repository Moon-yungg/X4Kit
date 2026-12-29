// A cluster from above, on top of its page: its sectors and the superhighways between them. A superhighway is added and taken out here and
// its course is drawn, saved with the page's other values as part of its draft ("places")
import { lazy, Suspense, useEffect, useMemo, useRef, useState, type KeyboardEvent as ReactKeyboardEvent, type MouseEvent as ReactMouseEvent, type PointerEvent as ReactPointerEvent } from "react";
import { request } from "../bridge";
import { entityDoc } from "../entities/drafts";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument } from "../shell/workbench";
import { Button, cx, EntityLink, IconButton, NumberField, Picker, plainText, Skeleton } from "../ui";
import { deletePoint, insertPoint, movePoint, nearestOn, pathOf, type WayPoint } from "./course";
import type { Extent } from "./plan";
import { LookFields } from "./LookFields";
import { useLooks } from "./looks";
import { usePlanBox } from "./planBox";
import { useSolid } from "./solid";
import { addWay, bendWay, clusterView, freePairs, parseWays, takeOutWay, waysOf, writeWays, type ClusterPlan, type Way } from "./ways";

const Cluster3d = lazy(() => import("./Cluster3d"));

// null: not known (yet), or no cluster
export function useClusterPlan(cluster: string | null): ClusterPlan | null {
  const generation = useGeneration();
  const [plan, setPlan] = useState<ClusterPlan | null>(null);
  useEffect(() => {
    if (!cluster) return setPlan(null);
    let live = true;
    request<ClusterPlan>("map.clusterPlan", { cluster, lang: gameLanguage() }).then((p) => live && setPlan({ ...p, sectors: p.sectors.map((s) => ({ ...s, name: plainText(s.name) })) }), () => live && setPlan(null));
    return () => {
      live = false;
    };
  }, [cluster, generation]);
  return plan;
}

// (drawn in km)
const inKm = (way: WayPoint[]) => way.map((p) => ({ ...p, x: p.x / 1000, y: p.y / 1000, z: p.z / 1000, before: p.before / 1000, after: p.after / 1000 }));
const kFar = 2_000_000_000;  // metres from the cluster's middle (core map_edit.cpp, kFarthest)

export function ClusterView({ name, plan, value, onChange }: { name: string; plan: ClusterPlan; value: string; onChange: (text: string) => void }) {
  const [selected, setSelected] = useState("");
  const [solid, setSolid] = useSolid(plan.cluster);  // seen in 3D
  const [point, setPoint] = useState(-1);
  const [bent, setBent] = useState<WayPoint[] | null>(null);  // the course while one drags
  const [adding, setAdding] = useState(false);
  const whole = useMemo(() => clusterView(plan), [plan]);
  const { box, size, v, scale, setShown, under, viewBox } = usePlanBox(whole, 1_000_000, 4 * whole.across, 1000);
  const press = useRef<{ x: number; y: number; view: Extent; way?: WayPoint[]; i?: number; on?: string; moved: boolean } | null>(null);
  const changes = useMemo(() => parseWays(value), [value]);
  const ways = useMemo(() => waysOf(plan, changes), [plan, changes]);
  const current = ways.find((w) => w.key === selected);
  const line = current ? (bent ?? current.way) : null;
  const inner = (i: number) => !!line && i > 0 && i < line.length - 1;  // the ends stand in their sectors, where they are moved
  const chosen = line && inner(point) ? line[point] : null;
  useEffect(() => setPoint(-1), [selected]);

  const looks = useLooks(plan.cluster), supers = looks?.highways.filter((h) => h.super) ?? [];
  const joins = (h: { sector: string; to?: string }, a: string, b: string) => h.sector.toLowerCase() === a.toLowerCase() && h.to?.toLowerCase() === b.toLowerCase();
  const look = current?.saved && supers.find((h) => joins(h, current.from, current.to) || joins(h, current.to, current.from));
  const free = freePairs(plan, ways), km = 1 / scale;
  const sector = (macro: string) => plan.sectors.find((s) => s.macro.toLowerCase() === macro.toLowerCase());
  const title = (w: Way) => `${sector(w.from)?.name ?? w.from} \u2013 ${sector(w.to)?.name ?? w.to}`;
  const straight = t("The map in the game draws only a simple bow from entrance to exit. The bends show when you fly through.");
  const course = (way: WayPoint[]) => current && onChange(writeWays(bendWay(plan, changes, current.key, way)));
  const clamp = (n: number) => Math.round(Math.max(-kFar, Math.min(kFar, n)));
  const movedTo = (way: WayPoint[], i: number, to: Partial<Record<"x" | "y" | "z", number>>) => {
    const p = { ...way[i], ...to };
    return movePoint(way, i, { x: clamp(p.x), y: clamp(p.y), z: clamp(p.z) });
  };
  const add = (key: string) => {
    const [a, b] = free[Number(key)], next = addWay(changes, a.macro, b.macro);
    onChange(writeWays(next));
    setSelected(next.added[next.added.length - 1].key);
    setAdding(false);
  };
  const remove = () => {
    if (!current) return;
    onChange(writeWays(takeOutWay(changes, current.key)));
    setSelected("");
  };
  const losePoint = () => {
    if (!line || !chosen) return;
    course(deletePoint(line, point));
    setPoint(-1);
  };

  const down = (e: ReactPointerEvent) => {
    if (e.button !== 0) return;
    e.currentTarget.setPointerCapture(e.pointerId);
    const grip = (e.target as Element).closest("[data-point]");
    if (grip && line) {
      const i = Number(grip.getAttribute("data-point"));
      setPoint(i);
      press.current = { x: e.clientX, y: e.clientY, view: v, way: line, i, moved: false };
    } else press.current = { x: e.clientX, y: e.clientY, view: v, on: (e.target as Element).closest("[data-way]")?.getAttribute("data-way") ?? "", moved: false };
  };
  const dragged = (e: ReactPointerEvent, p: { x: number; y: number; way?: WayPoint[]; i?: number }) =>
    movedTo(p.way!, p.i!, { x: p.way![p.i!].x + (e.clientX - p.x) / scale, z: p.way![p.i!].z - (e.clientY - p.y) / scale });
  const move = (e: ReactPointerEvent) => {
    const p = press.current;
    if (!p || (!p.moved && Math.hypot(e.clientX - p.x, e.clientY - p.y) < 4)) return;
    p.moved = true;
    if (p.way) setBent(dragged(e, p));
    else setShown({ ...p.view, x: p.view.x - (e.clientX - p.x) / scale, z: p.view.z + (e.clientY - p.y) / scale });
  };
  const up = (e: ReactPointerEvent) => {
    const p = press.current;
    press.current = null;
    setBent(null);
    if (!p) return;
    if (p.way) return p.moved && e.type !== "pointercancel" ? void course(dragged(e, p)) : undefined;
    if (p.moved) return;
    setPoint(-1);
    setSelected(p.on ?? "");
  };
  const addPoint = (e: ReactMouseEvent) => {
    if (!line) return;
    const { x, z } = under(e), hit = nearestOn(line, x, z);
    if (hit.far > 12 * km || line.some((p) => Math.hypot(p.x - x, p.z - z) < 14 * km)) return;
    const next = insertPoint(line, hit.after, hit.point);
    if (next === line) return;
    course(next);
    setPoint(hit.after + 1);
  };
  const key = (e: ReactKeyboardEvent) => {
    const way = { ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, 1], ArrowDown: [0, -1] }[e.key];
    if (!current) return;
    const by = (e.shiftKey ? 20 : 4) * km;
    if (way && line && chosen) course(movedTo(line, point, { x: chosen.x + way[0] * by, z: chosen.z + way[1] * by }));
    else if (e.key === "Delete" && chosen) losePoint();
    else if (e.key === "Delete") remove();
    else return;
    e.preventDefault();
  };

  return (
    <div className="plan">
      <div className="plan-view">
      <div ref={box} className="plan-box" tabIndex={0} aria-label={t("%1 from above", name)} onKeyDown={key} onPointerDown={down} onPointerMove={move} onPointerUp={up} onPointerCancel={up} onDoubleClick={addPoint}>
        <svg width={size.w} height={size.h} viewBox={viewBox}>
          {ways.map((w) => {
            const d = pathOf(inKm(w.key === selected && line ? line : w.way));
            return (
              <g key={w.key} data-way={w.key} className={cx("plan-road", w.key === selected && "plan-road-selected")}>
                <title>{title(w)}</title>
                <path className="plan-grip" d={d} /><path d={d} />
              </g>
            );
          })}
          {plan.sectors.map((s) => (
            <g key={s.macro} className="plan-sector" transform={`translate(${s.x / 1000} ${-s.z / 1000}) scale(${km / 1000})`}><circle r={16} /><text y={32}>{s.name}</text></g>
          ))}
          {line && <g className="plan-course">{line.map((p, i) => inner(i) && <circle key={i} data-point={i} className={cx(i === point && "plan-course-chosen")} transform={`translate(${p.x / 1000} ${-p.z / 1000}) scale(${km / 1000})`} r={7} />)}</g>}
        </svg>
        <div className="plan-whole" onPointerDown={(e) => e.stopPropagation()}>
          <Button icon={Glyph.Cube} data-3d="on" onClick={() => setSolid(true)}>{t("3D view")}</Button>
          <IconButton icon={Glyph.Map} label={t("Whole cluster")} onClick={() => setShown(null)} />
        </div>
      </div>
      {solid && <Suspense fallback={<div className="plan-3d"><Skeleton /></div>}><Cluster3d name={name} plan={plan} ways={ways} selected={selected} onSelect={setSelected} onBack={() => setSolid(false)} /></Suspense>}
      </div>
      <div className="plan-side">
        <Button icon={Glyph.Add} data-plan="way" disabled={!free.length} title={free.length ? undefined : t("All sectors are joined already.")} onClick={() => (free.length === 1 ? add("0") : setAdding(true))}>{t("Superhighway")}</Button>
        {current ? (
          <>
            <div className="section-title">{line && chosen ? t("Point %1 of %2", point, line.length - 2) : title(current)}</div>
            {line && chosen ? <>
              {([["x", t("East")], ["z", t("North")], ["y", t("Height")]] as const).map(([axis, label]) => (
                <div key={axis} className="form-row"><span className="form-label">{label}</span><div className="form-control">
                  <NumberField value={Math.round(chosen[axis] / 1000)} step={1000} min={-kFar / 1000} max={kFar / 1000} ariaLabel={label} onCommit={(n) => course(movedTo(line, point, { [axis]: n * 1000 }))} /><span className="form-unit">km</span>
                </div></div>
              ))}
              {line.length > 3 && <Button icon={Glyph.Delete} className="map-add" data-plan="no-point" onClick={losePoint}>{t("Delete the point")}</Button>}
            </> : <>
              <p className="map-note">{t("Drag the points to bend it; both directions follow. A double-click on its line adds one.")} <span className="ui-glyph fold-help" role="img" aria-label={straight} title={straight}>{glyph(Glyph.Info)}</span></p>
              {!current.straight && <Button icon={Glyph.Reset} className="map-add" data-plan="straight" onClick={() => course([])}>{t("Automatic course")}</Button>}
              {current.saved?.was && <Button icon={Glyph.Reset} className="map-add" data-plan="shape" onClick={() => course(current.saved!.was!.straight ? [] : current.saved!.was!.way)}>{t("Original shape")}</Button>}
              {looks && look && <LookFields looks={looks} highway={look} choices={changes.look} all={supers} onChange={(next) => onChange(writeWays({ ...changes, look: next }))} />}
              <Button icon={Glyph.Delete} className="map-add" data-plan="remove" onClick={remove}>{t("Take out")}</Button>
              <p className="map-note">{t("Where it begins and ends is moved in the sectors:")} <EntityLink onClick={() => openDocument(entityDoc("sector", current.from))}>{sector(current.from)?.name ?? current.from}</EntityLink>, <EntityLink onClick={() => openDocument(entityDoc("sector", current.to))}>{sector(current.to)?.name ?? current.to}</EntityLink></p>
            </>}
          </>
        ) : <>
          <div className="section-title">{t("Superhighways")}</div>
          {ways.length ? <div>{ways.map((w) => (
            <button key={w.key} type="button" className="deposit-head" data-list={w.key} onClick={() => setSelected(w.key)}>
              <svg className="plan-way plan-highway" viewBox="-9 -9 18 18" aria-hidden><circle r={5} /></svg><span className="deposit-name">{title(w)}</span>
            </button>
          ))}</div> : <p className="map-note">{t("Nothing joins these sectors.")}</p>}
          <div className="section-title">{t("Sectors")}</div>
          {plan.sectors.map((s) => <div key={s.macro} className="map-row"><EntityLink onClick={() => openDocument(entityDoc("sector", s.macro))}>{s.name}</EntityLink></div>)}
        </>}
      </div>
      {adding && (
        <Picker title={t("Sectors to join")} placeholder={t("Search by name")} onCancel={() => setAdding(false)} onPick={add}
          entries={free.map(([a, b], i) => ({ key: String(i), label: `${a.name} \u2013 ${b.name}` }))} />
      )}
    </div>
  );
}
