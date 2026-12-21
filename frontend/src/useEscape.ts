// Escape closes an in-page dialog wherever the keyboard is (an onKeyDown on the dialog only hears it while a control in
// it has the focus, and most dialogs open without one); only the topmost dialog answers, a key a control already
// handled (a picker's own Escape) is left alone.
import { useEffect, useRef, type RefObject } from 'react';

// (every dialog backdrop: the ui Dialog's and the older panels' own)
export const kBackdrops = '.ui-dialog-backdrop, .modal-backdrop, .q-dialog-backdrop';

// `onEscape` null: the dialog is closed (or must not close now, e.g. while it works)
export function useEscape(dialog: RefObject<HTMLElement | null>, onEscape: (() => void) | null) {
  const handler = useRef(onEscape);
  handler.current = onEscape;
  const active = onEscape !== null;
  useEffect(() => {
    if (!active) return;
    const key = (event: KeyboardEvent) => {
      if (event.key !== 'Escape' || event.defaultPrevented || !handler.current) return;
      const own = dialog.current?.closest(kBackdrops);
      const all = document.querySelectorAll(kBackdrops);
      if (!own || all[all.length - 1] !== own) return;  // (another dialog over this one answers first)
      event.preventDefault();
      handler.current();
    };
    window.addEventListener('keydown', key);
    return () => window.removeEventListener('keydown', key);
  }, [active, dialog]);
}
