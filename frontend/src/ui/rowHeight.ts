// The list row height of the current density (--height-row in tokens.css) for virtual lists, which place rows in
// script: re-read when data-density changes on the root element.
import { useSyncExternalStore } from 'react';

const kFallback = 22;

function read(): number {
  const n = Number.parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--height-row'));
  return Number.isFinite(n) && n > 0 ? n : kFallback;
}

function subscribe(notify: () => void): () => void {
  const observer = new MutationObserver(notify);
  observer.observe(document.documentElement, { attributes: true, attributeFilter: ['data-density', 'data-theme'] });
  return () => observer.disconnect();
}

export function useRowHeight(): number {
  return useSyncExternalStore(subscribe, read, () => kFallback);
}
