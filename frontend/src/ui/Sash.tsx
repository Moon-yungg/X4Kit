// A vertical divider that resizes the pane beside it: dragged, or moved with the arrow keys (16 px a step). `side` says
// where that pane lies, so dragging towards the other side grows it. onChange follows the drag; onCommit comes once
// at its end (and on a key step), for the caller to store the width without a write per mouse move.
import { useRef } from 'react';
import { t, useCatalog } from '../services/i18n';
import { cx } from './cx';

export function Sash({ value, onChange, onCommit, min, max, side = 'left', className }: {
  value: number;  // the pane's width in px
  onChange: (width: number) => void;
  onCommit?: (width: number) => void;
  min: number;
  max: number;
  side?: 'left' | 'right';
  className?: string;
}) {
  useCatalog();
  const latest = useRef(value);
  latest.current = value;
  const clamp = (w: number) => Math.round(Math.max(min, Math.min(max, w)));
  const sign = side === 'left' ? 1 : -1;
  const drag = (e: React.PointerEvent<HTMLDivElement>) => {
    if (e.button !== 0) return;
    e.preventDefault();
    const handle = e.currentTarget;
    const startX = e.clientX, start = value;
    handle.setPointerCapture(e.pointerId);
    const move = (m: PointerEvent) => {
      latest.current = clamp(start + sign * (m.clientX - startX));
      onChange(latest.current);
    };
    const up = () => {
      handle.removeEventListener('pointermove', move);
      handle.removeEventListener('pointerup', up);
      handle.removeEventListener('pointercancel', up);
      onCommit?.(latest.current);
    };
    handle.addEventListener('pointermove', move);
    handle.addEventListener('pointerup', up);
    handle.addEventListener('pointercancel', up);
  };
  return (
    <div
      className={cx('ui-sash', className)}
      role="separator"
      aria-orientation="vertical"
      aria-label={t('Resize')}
      aria-valuenow={value}
      aria-valuemin={min}
      aria-valuemax={max}
      tabIndex={0}
      onPointerDown={drag}
      onKeyDown={(e) => {
        if (e.key !== 'ArrowLeft' && e.key !== 'ArrowRight') return;
        e.preventDefault();
        const next = clamp(value + sign * (e.key === 'ArrowLeft' ? -16 : 16));
        onChange(next);
        onCommit?.(next);
      }}
    />
  );
}
