// A border one can drag, in a bar. The look follows at once, the form when it is let go
import { useRef } from "react";
import "./figures.css";

export function Border({ place, label, title, onStart, onMove, onKey, onDone }: { place: number; label: string; title: string; onStart?: () => void; onMove: (place: number) => void; onKey: (by: 1 | -1) => void; onDone: () => void }) {
  const held = useRef(false);
  const end = () => {
    if (!held.current) return;
    held.current = false;
    onDone();
  };
  return (
    <span className="outcome-border" style={{ left: `${place * 100}%` }} role="slider" tabIndex={0} aria-label={label} title={title} aria-valuemin={0} aria-valuemax={100} aria-valuenow={Math.round(place * 100)}
      onPointerDown={(e) => {
        if (e.button) return;
        held.current = true;
        onStart?.();
        e.currentTarget.setPointerCapture(e.pointerId);
      }}
      onPointerMove={(e) => {
        const bar = e.currentTarget.parentElement!.getBoundingClientRect();
        if (held.current) onMove((e.clientX - bar.left) / bar.width);
      }}
      onPointerUp={end} onPointerCancel={end} onLostPointerCapture={end}
      onKeyDown={(e) => {
        const by = ({ ArrowRight: 1, ArrowUp: 1, ArrowLeft: -1, ArrowDown: -1 } as const)[e.key];
        if (!by) return;
        e.preventDefault();
        onKey(by);
      }}
      onKeyUp={onDone} onBlur={onDone} />
  );
}
