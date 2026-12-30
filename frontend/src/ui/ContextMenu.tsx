// The menu of a right click: at the pointer, kept inside the window. Arrow keys, Enter and Escape work; a click beside it,
// scrolling or leaving the window closes it.
import { Fragment, useEffect, useLayoutEffect, useRef, useState } from 'react';
import { createPortal } from 'react-dom';

export interface MenuItem { id: string; label: string; keys?: string; disabled?: boolean; line?: boolean; run: () => void }  // line: one above it

export function ContextMenu({ at, label, items, onClose }: { at: { x: number; y: number }; label: string; items: MenuItem[]; onClose: () => void }) {
  const box = useRef<HTMLDivElement>(null);
  const [place, setPlace] = useState<{ left: number; top: number } | null>(null);
  const close = useRef(onClose);
  close.current = onClose;
  useLayoutEffect(() => {
    const el = box.current!;
    setPlace({ left: Math.max(4, Math.min(at.x, window.innerWidth - el.offsetWidth - 4)), top: Math.max(4, Math.min(at.y, window.innerHeight - el.offsetHeight - 4)) });
  }, [at]);
  useEffect(() => {
    const before = document.activeElement;
    box.current?.focus({ preventScroll: true });
    const out = (e: Event) => !(e.target instanceof Node && box.current?.contains(e.target)) && close.current();
    const gone = () => close.current();
    document.addEventListener('pointerdown', out, true);
    document.addEventListener('wheel', out, true);
    window.addEventListener('blur', gone);
    window.addEventListener('resize', gone);
    return () => {
      document.removeEventListener('pointerdown', out, true);
      document.removeEventListener('wheel', out, true);
      window.removeEventListener('blur', gone);
      window.removeEventListener('resize', gone);
      if (document.activeElement === document.body && before instanceof HTMLElement && before.isConnected) before.focus({ preventScroll: true });
    };
  }, []);
  const step = (by: 1 | -1) => {
    const all = [...box.current!.querySelectorAll<HTMLButtonElement>('button:not(:disabled)')];
    const now = all.indexOf(document.activeElement as HTMLButtonElement);
    all[now < 0 ? (by > 0 ? 0 : all.length - 1) : (now + by + all.length) % all.length]?.focus();
  };
  return createPortal(
    <div ref={box} className="context-menu" role="menu" aria-label={label} tabIndex={-1} style={{ left: place?.left ?? 0, top: place?.top ?? 0, visibility: place ? undefined : 'hidden' }}
      onContextMenu={(e) => e.preventDefault()}
      onKeyDown={(e) => {
        e.stopPropagation();
        if (e.key === 'ArrowDown' || e.key === 'ArrowUp') step(e.key === 'ArrowDown' ? 1 : -1);
        else if (e.key === 'Escape' || e.key === 'Tab') onClose();
        else return;
        e.preventDefault();
      }}>
      {items.map((i) => (
        <Fragment key={i.id}>
          {i.line && <div className="context-menu-line" role="separator" />}
          <button type="button" role="menuitem" data-menu={i.id} disabled={i.disabled} onPointerEnter={(e) => e.currentTarget.focus({ preventScroll: true })} onClick={() => (onClose(), i.run())}>
            <span>{i.label}</span>{i.keys && <kbd>{i.keys}</kbd>}
          </button>
        </Fragment>
      ))}
    </div>,
    document.body,
  );
}
