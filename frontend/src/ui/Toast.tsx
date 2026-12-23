// Short feedback that needs no answer ("Saved" with Undo, "Copied"): toast() from anywhere, shown bottom right by the
// one <ToastHost /> (App), three at a time, the rest queued; each leaves after 5 s (its timer starts when it is
// shown) unless dismissed first. Those that stay until dismissed (errors) never hold back one that passes ("Saved"). The host registers as an overlay, so toasts stay above the native 3D views.
import { useRef, useSyncExternalStore } from 'react';
import { t, useCatalog } from '../services/i18n';
import { Glyph } from '../icons';
import { useOverlay } from '../useOverlay';
import { Button, IconButton } from './Button';
import { cx } from './cx';
import type { Severity } from './Banner';

export interface ToastOptions {
  severity?: Severity;
  action?: { label: string; run: () => void };  // one action (Undo); taking it dismisses the toast
  duration?: number;  // ms; 0: until dismissed
}
export interface ToastItem {
  id: number;
  message: string;
  severity: Severity;
  duration: number;
  action?: ToastOptions['action'];
}

export const kToastDuration = 5000;
export const kMaxToasts = 3;

let items: ToastItem[] = [];
let nextId = 1;
const timers = new Map<number, ReturnType<typeof setTimeout>>();
const listeners = new Set<() => void>();

// on screen: the first three, and at least one that leaves by itself beside three that stay
export function visibleToasts(all: ToastItem[]): ToastItem[] {
  const stay = all.filter((item) => item.duration <= 0).slice(0, kMaxToasts);
  const pass = all.filter((item) => item.duration > 0).slice(0, Math.max(1, kMaxToasts - stay.length));
  return all.filter((item) => stay.includes(item) || pass.includes(item));
}

function changed() {
  // (a toast's time runs from when it is shown: a queued one starts when one before it leaves)
  for (const item of visibleToasts(items))
    if (item.duration > 0 && !timers.has(item.id)) timers.set(item.id, setTimeout(() => dismissToast(item.id), item.duration));
  listeners.forEach((listener) => listener());
}

export function toast(message: string, options: ToastOptions = {}): number {
  const id = nextId++;
  items = [...items, { id, message, severity: options.severity ?? 'info', duration: options.duration ?? kToastDuration, action: options.action }];
  changed();
  return id;
}

export function dismissToast(id: number) {
  clearTimeout(timers.get(id));
  timers.delete(id);
  if (!items.some((item) => item.id === id)) return;
  items = items.filter((item) => item.id !== id);
  changed();
}

// the toasts on screen and how many wait
export function toastState(): { shown: ToastItem[]; queued: number } {
  const shown = visibleToasts(items);
  return { shown, queued: items.length - shown.length };
}

// (tests: back to no toasts and no timers)
export function resetToasts() {
  timers.forEach(clearTimeout);
  timers.clear();
  items = [];
  changed();
}

function subscribe(listener: () => void) {
  listeners.add(listener);
  return () => listeners.delete(listener);
}

export function ToastHost() {
  useCatalog();
  const all = useSyncExternalStore(subscribe, () => items);
  const shown = visibleToasts(all);
  const box = useRef<HTMLDivElement>(null);
  const registered = useOverlay(box, shown.length > 0);
  if (!shown.length) return null;
  return (
    <div ref={box} className="ui-toasts" role="region" aria-label={t('Notifications')} style={registered ? undefined : { visibility: 'hidden' }}>
      {shown.map((item) => (
        <div key={item.id} className={cx('ui-toast', `ui-toast-${item.severity}`)} role={item.severity === 'danger' ? 'alert' : 'status'}>
          <span className="ui-toast-text">{item.message}</span>
          {item.action && (
            <Button
              variant="quiet"
              onClick={() => {
                item.action?.run();
                dismissToast(item.id);
              }}
            >
              {item.action.label}
            </Button>
          )}
          <IconButton icon={Glyph.Cancel} label={t('Dismiss')} onClick={() => dismissToast(item.id)} />
        </div>
      ))}
    </div>
  );
}
