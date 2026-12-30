// One figure of a card: its name, the number to type, its place among the others to drag, and the values behind it
import { useMemo, useRef, useState, type KeyboardEvent, type PointerEvent, type ReactNode } from "react";
import { t } from "../i18n";
import { cx, formatDecimal, NumberField } from "../ui";
import { beats, figureAt, middle, placeOn, type Line } from "./scale";
import "./figures.css";

export interface Named { name: string; figure: number }

function Track({ line, others, now, was, label, says, onSlide, onDone }: {
  line: Line; others: Named[]; now: number; was: number | null; label: string; says: (v: number) => string;
  onSlide: (figure: number) => void; onDone: () => void;
}) {
  const box = useRef<HTMLDivElement>(null), held = useRef(false);
  const at = placeOn(line, now), before = was === null ? at : placeOn(line, was);
  const dots = useMemo(() => others.map((o, i) => <i key={i} style={{ left: `${placeOn(line, o.figure) * 100}%` }} title={`${o.name}: ${says(o.figure)}`} />), [others, line]);
  const to = (e: PointerEvent) => {
    const r = box.current!.getBoundingClientRect();
    onSlide(figureAt(line, (e.clientX - r.left) / r.width));
  };
  const end = () => {
    if (!held.current) return;
    held.current = false;
    onDone();
  };
  return (
    <div ref={box} className="flight-track"
      onPointerDown={(e) => {
        if (e.button) return;
        held.current = true;
        e.currentTarget.setPointerCapture(e.pointerId);
        to(e);
      }}
      onPointerMove={(e) => held.current && to(e)} onPointerUp={end} onPointerCancel={end} onLostPointerCapture={end}>
      {others.length > 0 && <span className="flight-middle" style={{ left: `${placeOn(line, middle(others.map((o) => o.figure))) * 100}%` }} title={t("The middle of all")} />}
      {dots}
      {was !== null && Math.abs(at - before) > 0.004 && <>
        <span className="flight-way" style={{ left: `${Math.min(at, before) * 100}%`, width: `${Math.abs(at - before) * 100}%` }} />
        <span className="flight-was" style={{ left: `${before * 100}%` }} title={t("In the game: %1", says(was))} />
      </>}
      <span className="flight-now" role="slider" tabIndex={0} aria-label={label} aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(at * 100)} aria-valuetext={says(now)} style={{ left: `${at * 100}%` }}
        onKeyDown={(e: KeyboardEvent) => {
          const by = ({ ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 } as Record<string, number>)[e.key];
          if (!by) return;
          e.preventDefault();
          onSlide(figureAt(line, at + by / 100));
        }}
        onKeyUp={onDone} onBlur={onDone} />
    </div>
  );
}

export function FigureRow({ id, label, help, unit, digits, step, more, ends, never, figure, was, line, others, values, onType, onSlide, onDone }: {
  id: string; label: string; help?: string; unit: string; digits: number; step?: number;
  more: boolean; ends: [string, string];
  never?: string;  // instead of a figure without end
  figure: number; was: number | null;  // was: in the game; null: nothing to compare with
  line: Line; others: Named[]; values?: ReactNode;
  onType: (figure: number) => void; onSlide: (figure: number) => void; onDone: () => void;
}) {
  const says = (v: number) => (v === Infinity ? never ?? "" : `${formatDecimal(v, digits, undefined, true)} ${unit}`);
  const changed = was !== null && says(was) !== says(figure);
  return (
    <div className={cx("flight-row", changed && "flight-changed")} data-goal={id}>
      <span className="flight-label" title={help}>{label}</span>
      <div className="flight-figure">
        {figure === Infinity ? <span>{never}</span>
          : <span className="rows-cell"><NumberField value={figure} digits={digits} min={0} step={step ?? (digits ? 0.1 : 5)} ariaLabel={label} onCommit={onType} /><span className="form-unit">{unit}</span></span>}
        {changed && <small>{t("In the game: %1", says(was))}</small>}
      </div>
      <div>
        <Track line={line} others={others} now={figure} was={was} label={label} says={says} onSlide={onSlide} onDone={onDone} />
        <div className="flight-ends"><span>{ends[0]}</span><span>{ends[1]}</span></div>
      </div>
      <span className="flight-rank">{others.length > 0 && t("better than %1 %", Math.round(beats({ more }, others.map((o) => o.figure), figure) * 100))}</span>
      <div className="flight-values">{values}</div>
    </div>
  );
}

// a value as the form shows it, and what it was in the game
export function ValueNote({ label, now, was, text = plain }: { label: string; now: number; was?: number; text?: (v: number) => string }) {
  return <span>{label} {was !== undefined && was !== now && <>{text(was)} {"\u2192"} </>}{text(now)}</span>;
}
export const plain = (v: number) => formatDecimal(Number(v.toPrecision(6)));

// What is being dragged: shown at once, taken over when it is let go
export function useSliding<T>(commit: (to: T) => void): { sliding: T | null; slide: (to: T | null) => void; done: () => void } {
  const [sliding, set] = useState<T | null>(null);
  const last = useRef<T | null>(null);  // (letting go may come before the last move is drawn)
  const slide = (to: T | null) => {
    last.current = to;
    set(to);
  };
  return { sliding, slide, done: () => {
    const to = last.current;
    if (to === null) return;
    slide(null);
    commit(to);
  } };
}
