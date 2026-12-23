// The keys every list shares (docs/UI_DESIGN.md "Keyboard"): Up / Down, Page Up / Page Down, Home / End move the
// cursor, Enter activates it, Shift extends from the anchor, Ctrl moves the cursor alone and Ctrl+Space toggles its row
// (multi-select lists), a typed letter jumps to the next row whose label starts with what was typed. Index based, so
// virtualised lists work as well as plain ones; the caller owns the rows and the selection.
import { useRef } from 'react';
import { folded } from '../folded';

// the row a navigation key moves to from `at` (-1: none yet) in `count` rows, null for any other key (pure, tested)
export function listKeyTarget(key: string, at: number, count: number, page: number): number | null {
  if (!count) return null;
  const clamp = (i: number) => Math.max(0, Math.min(count - 1, i));
  switch (key) {
    case 'ArrowDown': return clamp(at + 1);
    case 'ArrowUp': return at < 0 ? 0 : clamp(at - 1);
    case 'PageDown': return clamp(at + Math.max(1, page));
    case 'PageUp': return clamp(at < 0 ? 0 : at - Math.max(1, page));
    case 'Home': return 0;
    case 'End': return count - 1;
    default: return null;
  }
}

export const kTypeAheadReset = 700;  // ms without a key that start a new type-ahead word (as Windows lists)

// the row type-ahead lands on: the first row after `at` (wrapping) whose label starts with `typed`; a repeated single
// letter ("ss") cycles through the rows starting with it; -1 for none (pure, tested)
export function typeAheadMatch(count: number, labelOf: (i: number) => string, at: number, typed: string): number {
  if (!count || !typed) return -1;
  const word = folded(typed);
  const cycle = word.length > 1 && [...word].every((c) => c === word[0]);
  const needle = cycle ? word[0] : word;
  // (a longer word may still fit the current row; a fresh letter or a cycle starts after it)
  const start = word.length > 1 && !cycle ? Math.max(0, at) : at + 1;
  for (let n = 0; n < count; n++) {
    const i = (start + n + count) % count;
    if (folded(labelOf(i).trim()).startsWith(needle)) return i;
  }
  return -1;
}

export interface ListMove {
  extend: boolean;  // Shift: select from the anchor to the row
  cursorOnly: boolean;  // Ctrl: only the cursor moves (a multi-select list keeps its selection)
}

export interface ListKeysOptions {
  count: number;
  cursor: number;  // the row the keys move from (the selected / current one), -1 for none
  onMove: (index: number, move: ListMove) => void;
  onActivate?: (index: number) => void;  // Enter
  onToggle?: (index: number) => void;  // Ctrl+Space (or Space in a multi-select list)
  labelOf?: (index: number) => string;  // enables type-ahead
  page?: () => number;  // rows in a page (default 10)
  multi?: boolean;  // Shift / Ctrl reach onMove as they are; a single-select list gets them false
}

// the list's onKeyDown (true when the key was taken); keys from a field inside the list are left to the field
export function useListKeys({ count, cursor, onMove, onActivate, onToggle, labelOf, page, multi }: ListKeysOptions) {
  const typed = useRef({ text: '', at: 0 });
  return (e: React.KeyboardEvent): boolean => {
    const target = e.target as HTMLElement;
    if (e.target !== e.currentTarget && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA' || target.tagName === 'SELECT' || target.isContentEditable)) return false;
    if (e.altKey) return false;
    const to = listKeyTarget(e.key, cursor, count, page?.() ?? 10);
    if (to !== null) {
      e.preventDefault();
      onMove(to, { extend: !!multi && e.shiftKey, cursorOnly: !!multi && e.ctrlKey && !e.shiftKey });
      return true;
    }
    if (e.key === 'Enter' && cursor >= 0 && cursor < count && onActivate) {
      e.preventDefault();
      onActivate(cursor);
      return true;
    }
    if (e.key === ' ' && (e.ctrlKey || multi) && onToggle && cursor >= 0) {
      e.preventDefault();
      onToggle(cursor);
      return true;
    }
    if (labelOf && !e.ctrlKey && !e.metaKey && e.key.length === 1 && (e.key !== ' ' || typed.current.text)) {
      const now = e.timeStamp || Date.now();
      const t = typed.current;
      t.text = now - t.at > kTypeAheadReset ? e.key : t.text + e.key;
      t.at = now;
      const hit = typeAheadMatch(count, labelOf, cursor, t.text);
      if (hit >= 0) onMove(hit, { extend: false, cursorOnly: false });
      e.preventDefault();
      return true;
    }
    return false;
  };
}

// the rows of a page in a scrolling box of fixed-height rows
export const pageRows = (box: HTMLElement | null | undefined, row: number) => Math.max(1, Math.floor((box?.clientHeight ?? 240) / row) - 1);

// a row index kept in sight in a box of fixed-height rows (lists that are not virtualised by @tanstack)
export function scrollRowIntoView(box: HTMLElement | null | undefined, index: number, row: number) {
  if (!box || index < 0) return;
  const top = index * row;
  if (top < box.scrollTop) box.scrollTop = top;
  else if (top + row > box.scrollTop + box.clientHeight) box.scrollTop = top + row - box.clientHeight;
}

// the rows a hand-virtualised list of fixed-height rows draws: the scroll offset is clamped to the content, so a
// stale offset (a long list replaced by a short one, the box remounted at the top) still draws the rows in sight
export function visibleRowRange(scroll: number, height: number, row: number, count: number, overscan = 5): { first: number; last: number } {
  if (count <= 0 || row <= 0) return { first: 0, last: 0 };
  const top = Math.min(Math.max(0, scroll), Math.max(0, count * row - height));
  return { first: Math.max(0, Math.floor(top / row) - overscan), last: Math.min(count, Math.ceil((top + Math.max(0, height)) / row) + overscan) };
}
