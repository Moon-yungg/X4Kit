// Each ship or part as a point: what it costs beside one of its values. The game's stand back, the mod's own stand out.
// The table under it holds the same numbers
import { useEffect, useMemo, useRef, useState } from "react";
import { entityDoc } from "../entities/drafts";
import { t } from "../i18n";
import { openDocument } from "../shell/workbench";
import { axisOf, cellText, placeOn, shortNumber, type Column, type Row } from "./model";

const kHigh = 240, kLeft = 64, kRight = 16, kTop = 12, kLow = 40;

export function BalanceChart({ x, y, columns, rows, marked, onMark }: { x: number; y: number; columns: Column[]; rows: Row[]; marked: string; onMark: (id: string) => void }) {
  const box = useRef<HTMLDivElement>(null);
  const [width, setWidth] = useState(800);
  useEffect(() => {
    if (!box.current) return;
    const watch = new ResizeObserver(([e]) => setWidth(Math.max(280, e.contentRect.width)));
    watch.observe(box.current);
    return () => watch.disconnect();
  }, []);
  // (the mod's own last: above the others)
  const points = useMemo(() => rows.filter((r) => r.cells[x].number !== undefined && r.cells[y].number !== undefined).sort((a, b) => Number(!!a.mine) - Number(!!b.mine)), [rows, x, y]);
  const ax = useMemo(() => axisOf(points.map((r) => r.cells[x].number!)), [points, x]);
  const ay = useMemo(() => axisOf(points.map((r) => r.cells[y].number!)), [points, y]);
  const w = width - kLeft - kRight, h = kHigh - kTop - kLow;
  const at = (r: Row) => ({ x: kLeft + placeOn(ax, r.cells[x].number!) * w, y: kTop + (1 - placeOn(ay, r.cells[y].number!)) * h });
  const name = (c: Column) => t(c.label) + (c.unit ? ` (${t(c.unit)})` : "");
  const near = (e: { clientX: number; clientY: number }) => {
    const b = box.current!.getBoundingClientRect(), px = e.clientX - b.left, py = e.clientY - b.top;
    let best: Row | undefined, far = 20;
    for (const r of points) {
      const p = at(r), d = Math.hypot(p.x - px, p.y - py) - (r.mine ? 3 : 0);
      if (d < far) best = r, far = d;
    }
    return best;
  };
  const shown = points.find((r) => r.id === marked), tip = shown && at(shown);
  if (!points.length) return <p className="form-note report-nochart">{t("Nothing here has both values.")}</p>;
  return (
    <div ref={box} className="report-chart" onPointerMove={(e) => onMark(near(e)?.id ?? "")} onPointerLeave={() => onMark("")}
      onClick={(e) => { const r = near(e), c = r?.cells[0]; if (c?.kind && c.id) openDocument(entityDoc(c.kind, c.id)); }}>
      <svg width={width} height={kHigh} role="img" aria-label={t("%1 by %2", name(columns[y]), name(columns[x]))}>
        {ay.marks.map((m) => {
          const top = kTop + (1 - placeOn(ay, m)) * h;
          return <g key={m}><line className="report-grid" x1={kLeft} x2={kLeft + w} y1={top} y2={top} /><text className="report-tick" x={kLeft - 8} y={top + 4} textAnchor="end">{shortNumber(m)}</text></g>;
        })}
        {ax.marks.map((m, i) => <text key={m} className="report-tick" x={kLeft + placeOn(ax, m) * w} y={kTop + h + 16} textAnchor={i === ax.marks.length - 1 ? "end" : "middle"}>{shortNumber(m)}</text>)}
        <text className="report-axis" x={kLeft + w} y={kHigh - 6} textAnchor="end">{name(columns[x])}</text>
        {points.map((r) => {
          const p = at(r);
          return <circle key={r.id} cx={p.x} cy={p.y} r={r.mine ? 6 : 4} className={r.mine ? "report-point report-point-mine" : "report-point"} />;
        })}
        {tip && <circle cx={tip.x} cy={tip.y} r={9} className="report-ring" />}
      </svg>
      {shown && tip && (
        <div className="report-tip" style={{ left: Math.min(tip.x + 14, width - 230), top: Math.max(4, Math.min(tip.y - 20, kHigh - 74)) }}>
          <div>{cellText(shown.cells[0])}</div>
          {[y, x].map((c) => <div key={c} className="report-tip-row"><span>{t(columns[c].label)}</span><span>{shortNumber(shown.cells[c].number!)} {columns[c].unit && t(columns[c].unit!)}</span></div>)}
        </div>
      )}
      <div className="report-legend">
        <span><i className="report-dot" />{t("The game")}</span>
        <span><i className="report-dot report-dot-mine" />{t("Your mod")}</span>
      </div>
    </div>
  );
}
