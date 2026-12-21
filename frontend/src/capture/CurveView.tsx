// Curves per shape over time: click to place the time, drag to choose a part, double-click a curve to pull it to that
// height. Drawn on canvases (hundreds of points a row, redrawn while playing only where the line of time is)
import { useEffect, useRef, type MutableRefObject } from "react";
import { t } from "../i18n";
import { cx } from "../ui";
import { fps, type Curves } from "./timeline.ts";

export interface TimelineRow { key: string; label: string }
export interface Selection { keys: string[]; from: number; to: number }  // moments

const css = (name: string) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

export function CurveView({ rows, curves, original, selection, onSelect, onSeek, onPull, playhead }: {
  rows: TimelineRow[];
  curves: Curves;
  original?: Curves | null;
  selection: Selection;
  onSelect: (s: Selection) => void;
  onSeek: (seconds: number) => void;
  onPull: (key: string, at: number, value: number) => void;
  playhead: MutableRefObject<((seconds: number) => void) | null>;
}) {
  const box = useRef<HTMLDivElement>(null);
  const line = useRef<HTMLDivElement>(null);
  const drag = useRef<{ x: number; from: number } | null>(null);
  const length = Math.max(2, curves.length);
  useEffect(() => {
    playhead.current = (s) => {
      if (line.current) line.current.style.left = `${Math.min(100, (s * fps * 100) / (length - 1))}%`;
    };
    return () => void (playhead.current = null);
  }, [length, playhead]);
  useEffect(() => {
    const colour = css("--accent"), other = css("--text-dim"), grid = css("--border");
    box.current?.querySelectorAll<HTMLCanvasElement>("canvas[data-key]").forEach((c) => {
      const key = c.dataset.key!, w = (c.width = c.clientWidth * devicePixelRatio), h = (c.height = c.clientHeight * devicePixelRatio), g = c.getContext("2d")!;
      g.clearRect(0, 0, w, h);
      g.strokeStyle = grid;
      g.beginPath();
      g.moveTo(0, h - 0.5);
      g.lineTo(w, h - 0.5);
      g.stroke();
      const draw = (v: Float32Array | undefined, stroke: string) => {
        if (!v) return;
        g.strokeStyle = stroke;
        g.lineWidth = devicePixelRatio;
        g.beginPath();
        v.forEach((y, i) => g.lineTo((i / (length - 1)) * w, h - 2 - y * (h - 4)));
        g.stroke();
      };
      draw(original?.values[key], other);
      draw(curves.values[key], colour);
    });
  }, [rows, curves, original, length]);

  const at = (e: React.MouseEvent) => {
    const r = e.currentTarget.getBoundingClientRect();
    return Math.max(0, Math.min(length - 1, ((e.clientX - r.left) / r.width) * (length - 1)));
  };
  const chosen = new Set(selection.keys);
  const shade = selection.to > selection.from;
  return (
    <div className="capture-timeline" ref={box}>
      {rows.map((r) => (
        <div key={r.key} className={cx("capture-row", chosen.has(r.key) && "capture-row-chosen")} data-row={r.key}>
          <button type="button" className="capture-row-name" title={t("Choose this curve; with Ctrl several")}
            onClick={(e) => onSelect({ ...selection, keys: e.ctrlKey ? (chosen.has(r.key) ? selection.keys.filter((k) => k !== r.key) : [...selection.keys, r.key]) : chosen.has(r.key) && selection.keys.length === 1 ? [] : [r.key] })}>
            {r.label}
          </button>
          <div className="capture-row-curve"
            onMouseDown={(e) => {
              drag.current = { x: e.clientX, from: at(e) };
            }}
            onMouseMove={(e) => {
              if (!drag.current || e.buttons !== 1 || Math.abs(e.clientX - drag.current.x) < 4) return;
              const b = at(e);
              onSelect({ ...selection, from: Math.min(drag.current.from, b), to: Math.max(drag.current.from, b) });
            }}
            onMouseUp={(e) => {
              if (drag.current && Math.abs(e.clientX - drag.current.x) < 4) {
                onSeek(at(e) / fps);
                if (shade) onSelect({ ...selection, from: 0, to: 0 });
              }
              drag.current = null;
            }}
            onDoubleClick={(e) => {
              const box = e.currentTarget.getBoundingClientRect();
              onPull(r.key, Math.round(at(e)), Math.max(0, Math.min(1, 1 - (e.clientY - box.top) / box.height)));
            }}>
            <canvas data-key={r.key} />
            {shade && <span className="capture-span" style={{ left: `${(selection.from * 100) / (length - 1)}%`, width: `${((selection.to - selection.from) * 100) / (length - 1)}%` }} />}
          </div>
        </div>
      ))}
      <div className="capture-playhead-lane"><div ref={line} className="capture-playhead" /></div>
    </div>
  );
}
