// A small window at the thing it edits: under its anchor, above it when there is no room below, kept inside the window.
// Escape, a click outside or its close button close it (a dialog or context menu opened from inside does not count as
// outside). Registered as an overlay while open, so it shows above the native 3D views.
import { useEffect, useLayoutEffect, useRef, useState, type ReactNode } from 'react';
import { t, useCatalog } from '../services/i18n';
import { Glyph } from '../icons';
import { useOverlay } from '../useOverlay';
import { kBackdrops } from '../useEscape';
import { IconButton } from './Button';
import { cx } from './cx';

const kMargin = 8;

export function Popover({ anchor, title, onClose, children, showHeader = true, wide, className }: {
  anchor: DOMRect;  // viewport coordinates (getBoundingClientRect of the word or button it belongs to)
  title: string;  // the header text and the accessible name
  onClose: () => void;
  children: ReactNode;
  showHeader?: boolean;
  wide?: boolean;
  className?: string;
}) {
  useCatalog();
  const box = useRef<HTMLDivElement>(null);
  const [at, setAt] = useState<{ left: number; top: number } | null>(null);
  const registered = useOverlay(box, at !== null);
  useLayoutEffect(() => {
    const el = box.current;
    if (!el) return;
    const put = () => {
      const w = el.offsetWidth, h = el.offsetHeight;
      const left = Math.max(kMargin, Math.min(anchor.left, window.innerWidth - w - kMargin));
      let top = anchor.bottom + 4;
      if (top + h > window.innerHeight - kMargin) top = Math.max(kMargin, Math.min(anchor.top - h - 4, window.innerHeight - h - kMargin));
      setAt((now) => (now?.left === left && now.top === top ? now : { left, top }));
    };
    put();
    const grown = new ResizeObserver(put);  // what it shows may still have to load
    grown.observe(el);
    return () => grown.disconnect();
  }, [anchor]);
  useEffect(() => {
    const down = (e: MouseEvent) => {
      const target = e.target as Element;
      if (box.current && !box.current.contains(target) && !target.closest?.(`${kBackdrops}, .context-menu, .dropdown`)) onClose();
    };
    const key = (e: KeyboardEvent) => {
      if (e.key !== 'Escape' || e.defaultPrevented || document.querySelector(kBackdrops)) return;  // (a dialog above answers first)
      e.preventDefault();
      onClose();
    };
    document.addEventListener('mousedown', down, true);
    window.addEventListener('keydown', key);
    return () => {
      document.removeEventListener('mousedown', down, true);
      window.removeEventListener('keydown', key);
    };
  }, [onClose]);
  const shown = at !== null && registered;
  return (
    <div
      ref={box}
      className={cx('ui-popover', wide && 'ui-popover-wide', className)}
      role="dialog"
      aria-label={title}
      style={{ left: at?.left ?? 0, top: at?.top ?? 0, visibility: shown ? undefined : 'hidden' }}
    >
      {showHeader && (
        <div className="ui-popover-head">
          <span className="ui-popover-title">{title}</span>
          <IconButton icon={Glyph.Cancel} label={t('Close')} onClick={onClose} />
        </div>
      )}
      <div className="ui-popover-body">{children}</div>
    </div>
  );
}
