// A virtualised tree (role tree): only the visible rows exist, so a game folder with 100 000 entries scrolls smoothly.
// The caller owns the expanded set and the selection. Keys: Up / Down move, Right opens (or goes to the first child),
// Left closes (or goes to the parent), Home / End, Enter activates, typed letters jump to the next row whose label
// starts with them (ui/listKeys type-ahead); a double click activates too. Row icons are the
// caller's (files and folders get OS icons from fileIcons.tsx, never the icon font). With `onSelectionChange` it is a
// multi-select tree (docs/UI_DESIGN.md "List keys"): `selected` is the cursor, `selectedSet` the selection; Shift+click
// or Shift+arrows select from the anchor, Ctrl+click and Ctrl+Space toggle a row, Ctrl+arrows move the cursor alone,
// Ctrl+A selects every row in sight; `onSelect` and `onRowClick` then hear only plain clicks and moves.
import { useEffect, useId, useImperativeHandle, useMemo, useRef, type ReactNode, type Ref } from 'react';
import { useVirtualizer } from '@tanstack/react-virtual';
import { Glyph, glyph } from '../icons';
import { cx } from './cx';
import { useRowHeight } from './rowHeight';
import { kTypeAheadReset, typeAheadMatch } from './listKeys';

export interface TreeNode {
  id: string;
  label: string;
  icon?: ReactNode;
  hint?: string;  // dim text after the label
  children?: TreeNode[];
  hasChildren?: boolean;  // children not read yet (opened lazily by onToggle)
  dim?: boolean;
}

interface Row {
  node: TreeNode;
  depth: number;
  parent: number;  // index of the parent row, -1 at the top
  open: boolean;
  branch: boolean;
}

// the visible rows: the roots and the children of every expanded node, depth first
export function flattenTree(roots: TreeNode[], expanded: ReadonlySet<string>): Row[] {
  const rows: Row[] = [];
  const walk = (nodes: TreeNode[], depth: number, parent: number) => {
    for (const node of nodes) {
      const branch = !!node.children?.length || !!node.hasChildren;
      const open = branch && expanded.has(node.id);
      const at = rows.length;
      rows.push({ node, depth, parent, open, branch });
      if (open && node.children) walk(node.children, depth + 1, at);
    }
  };
  walk(roots, 0, -1);
  return rows;
}

// how a click or key changes a multi-select tree's selection
export type TreePick = 'plain' | 'range' | 'rangeAdd' | 'toggle' | 'cursor';

// the selection after a pick at row `to` (pure, tested): `anchor` is the row ranges run from (-1: none yet, then the
// row itself); rows that are not `selectable` (group headings, folders) take the cursor but are never selected
export function pickRows(ids: readonly string[], selectable: (i: number) => boolean, selection: ReadonlySet<string>, anchor: number, to: number, how: TreePick): { selection: Set<string>; anchor: number } {
  if (how === 'cursor') return { selection: new Set(selection), anchor };
  if (how === 'range' || how === 'rangeAdd') {
    const from = anchor >= 0 ? anchor : to;
    const run: string[] = [];
    for (let i = Math.min(from, to); i <= Math.max(from, to); i++) if (selectable(i)) run.push(ids[i]);
    return { selection: new Set(how === 'rangeAdd' ? [...selection, ...run] : run), anchor: from };
  }
  if (how === 'toggle') {
    const next = new Set(selection);
    if (selectable(to) && !next.delete(ids[to])) next.add(ids[to]);
    return { selection: next, anchor: to };
  }
  return { selection: new Set(selectable(to) ? [ids[to]] : []), anchor: to };
}
// Shift: a range (with Ctrl added to the selection); Ctrl alone: `ctrlAlone` (a click toggles, a key moves the cursor)
const pickOf = (e: { shiftKey: boolean; ctrlKey: boolean; metaKey?: boolean }, ctrlAlone: TreePick): TreePick => {
  const ctrl = e.ctrlKey || !!e.metaKey;
  return e.shiftKey ? (ctrl ? 'rangeAdd' : 'range') : ctrl ? ctrlAlone : 'plain';
};

export function Tree({ roots, expanded, onToggle, selected, onSelect, selectedSet, onSelectionChange, selectable, onRowClick, onActivate, onContextMenu, label, renderLabel, renderAction, dragData, className, treeRef }: {
  roots: TreeNode[];
  expanded: ReadonlySet<string>;
  onToggle: (id: string, open: boolean) => void;
  selected?: string | null;  // the selected row; in a multi-select tree the cursor
  onSelect: (id: string) => void;
  selectedSet?: ReadonlySet<string>;  // multi-select: the selected rows (the caller's)
  onSelectionChange?: (selection: Set<string>, cursor: string) => void;  // makes it a multi-select tree
  selectable?: (node: TreeNode) => boolean;  // multi-select: the rows that can be selected (default all)
  onRowClick?: (id: string) => void;  // a click on a row (after onSelect), not the keys (a navigator's preview tab)
  onActivate?: (id: string) => void;  // Enter or a double click (open it as a tab)
  onContextMenu?: (id: string, x: number, y: number) => void;  // (multi-select: a row of the selection keeps it)
  label: string;  // the accessible name
  renderLabel?: (node: TreeNode) => ReactNode;
  renderAction?: (node: TreeNode) => ReactNode;
  dragData?: (node: TreeNode) => Record<string, string> | null;  // a row dragged elsewhere (MIME type -> data); null: not draggable
  className?: string;
  treeRef?: Ref<HTMLDivElement>;  // the focusable tree (a search line's Arrow Down moves here)
}) {
  const rows = useMemo(() => flattenTree(roots, expanded), [roots, expanded]);
  const row = useRowHeight();
  const box = useRef<HTMLDivElement>(null);
  useImperativeHandle(treeRef, () => box.current as HTMLDivElement, []);
  const typed = useRef({ text: '', at: 0 });
  const anchor = useRef<string | null>(null);  // multi-select: the row Shift ranges run from
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => row, overscan: 20 });
  useEffect(() => virtual.measure(), [row]);  // eslint-disable-line react-hooks/exhaustive-deps
  const index = rows.findIndex((r) => r.node.id === selected);
  useEffect(() => {
    if (index >= 0) virtual.scrollToIndex(index, { align: 'auto' });
  }, [index]);  // eslint-disable-line react-hooks/exhaustive-deps
  const base = useId();
  const rowId = (i: number) => `${base}-row-${i}`;
  const multi = !!onSelectionChange;
  const chosen = selectedSet ?? kNone;
  const canSelect = (i: number) => !selectable || selectable(rows[i].node);
  // a row picked by a click or key (single select: selected, as always); true for a plain pick
  const pick = (to: number, how: TreePick): boolean => {
    const r = rows[to];
    if (!r) return false;
    if (!onSelectionChange) {
      onSelect(r.node.id);
      return true;
    }
    // (no anchor in sight: ranges run from the cursor)
    const at = anchor.current === null ? -1 : rows.findIndex((x) => x.node.id === anchor.current);
    const next = pickRows(rows.map((x) => x.node.id), canSelect, chosen, at >= 0 ? at : index, to, how);
    anchor.current = rows[next.anchor]?.node.id ?? null;
    onSelectionChange(next.selection, r.node.id);
    if (how === 'plain') onSelect(r.node.id);
    return how === 'plain';
  };
  const keys = (e: React.KeyboardEvent) => {
    if (e.altKey) return;
    const go = (i: number) => {
      e.preventDefault();
      pick(Math.max(0, Math.min(rows.length - 1, i)), multi ? pickOf(e, 'cursor') : 'plain');
    };
    const current = rows[index];
    const ctrl = e.ctrlKey || e.metaKey;
    if (e.key === 'ArrowDown') go(index + 1);
    else if (e.key === 'ArrowUp') go(index < 0 ? 0 : index - 1);
    else if (e.key === 'Home') go(0);
    else if (e.key === 'End') go(rows.length - 1);
    else if (e.key === 'PageDown' || e.key === 'PageUp') {
      const page = Math.max(1, Math.floor((box.current?.clientHeight ?? 240) / row) - 1);
      go(index + (e.key === 'PageDown' ? page : -page));
    } else if (e.key === 'ArrowRight' && current) {
      e.preventDefault();
      if (current.branch && !current.open) onToggle(current.node.id, true);
      else if (current.open && rows[index + 1]?.parent === index) go(index + 1);
    } else if (e.key === 'ArrowLeft' && current) {
      e.preventDefault();
      if (current.open) onToggle(current.node.id, false);
      else if (current.parent >= 0) go(current.parent);
    } else if (e.key === 'Enter' && current) {
      e.preventDefault();
      onActivate?.(current.node.id);
    } else if (onSelectionChange && ctrl && !e.shiftKey && e.key.toLowerCase() === 'a') {
      // (every row in sight that can be selected; the cursor stays)
      e.preventDefault();
      if (rows.length) onSelectionChange(new Set(rows.filter((_, i) => canSelect(i)).map((r) => r.node.id)), rows[Math.max(0, index)].node.id);
    } else if (multi && e.key === ' ' && current && (ctrl || (e.timeStamp || Date.now()) - typed.current.at > kTypeAheadReset)) {
      // (Ctrl+Space, or Space outside a typed word, toggles the cursor's row)
      e.preventDefault();
      pick(index, 'toggle');
    } else if (e.key.length === 1 && !ctrl && (e.key !== ' ' || typed.current.text)) {
      e.preventDefault();
      const now = e.timeStamp || Date.now();
      typed.current.text = now - typed.current.at > kTypeAheadReset ? e.key : typed.current.text + e.key;
      typed.current.at = now;
      const hit = typeAheadMatch(rows.length, (i) => rows[i].node.label, index, typed.current.text);
      if (hit >= 0) pick(hit, 'plain');
    }
  };
  return (
    <div
      ref={box}
      className={cx('ui-tree', multi && 'ui-tree-multi', className)}
      role="tree"
      aria-label={label}
      aria-multiselectable={multi || undefined}
      tabIndex={0}
      aria-activedescendant={index >= 0 ? rowId(index) : undefined}
      onKeyDown={keys}
    >
      <div style={{ height: virtual.getTotalSize(), position: 'relative' }}>
        {virtual.getVirtualItems().map((v) => {
          const r = rows[v.index];
          const on = multi ? chosen.has(r.node.id) : r.node.id === selected;
          const action = renderAction?.(r.node);
          const drag = dragData?.(r.node) ?? null;
          return (
            <div
              key={r.node.id}
              id={rowId(v.index)}
              role="treeitem"
              aria-level={r.depth + 1}
              aria-expanded={r.branch ? r.open : undefined}
              aria-selected={on}
              className={cx('ui-tree-row', on && 'ui-selected', multi && v.index === index && 'ui-list-cursor', r.node.dim && 'ui-dim')}
              style={{ top: v.start, height: row, paddingLeft: 4 + r.depth * 16 }}
              title={r.node.hint ? `${r.node.label}\n${r.node.hint}` : r.node.label}
              draggable={drag ? true : undefined}
              onDragStart={drag ? (e) => {
                for (const [type, data] of Object.entries(drag)) e.dataTransfer.setData(type, data);
                e.dataTransfer.effectAllowed = 'copy';
              } : undefined}
              // (Shift+click selects rows, not the page's text)
              onMouseDown={multi ? (e) => e.shiftKey && e.preventDefault() : undefined}
              onClick={(e) => pick(v.index, multi ? pickOf(e, 'toggle') : 'plain') && onRowClick?.(r.node.id)}
              onDoubleClick={(e) => {
                if (multi && (e.shiftKey || e.ctrlKey || e.metaKey)) return;
                if (onActivate) onActivate(r.node.id);
                else if (r.branch) onToggle(r.node.id, !r.open);
              }}
              onContextMenu={
                onContextMenu &&
                ((e) => {
                  e.preventDefault();
                  pick(v.index, multi && chosen.has(r.node.id) ? 'cursor' : 'plain');
                  onContextMenu(r.node.id, e.clientX, e.clientY);
                })
              }
            >
              {r.branch && (
                <span
                  className="ui-tree-twisty ui-glyph"
                  aria-hidden="true"
                  onClick={(e) => {
                    e.stopPropagation();
                    onToggle(r.node.id, !r.open);
                  }}
                >
                  {glyph(r.open ? Glyph.ChevronDown : Glyph.ChevronRight)}
                </span>
              )}
              {r.node.icon && <span className="ui-tree-icon">{r.node.icon}</span>}
              <span className="ui-tree-label">{renderLabel ? renderLabel(r.node) : r.node.label}</span>
              {r.node.hint && <span className="ui-tree-hint">{r.node.hint}</span>}
              {action && (
                <span className="ui-tree-actions" onMouseDown={(e) => e.stopPropagation()} onClick={(e) => e.stopPropagation()} onDoubleClick={(e) => e.stopPropagation()}>
                  {action}
                </span>
              )}
            </div>
          );
        })}
      </div>
    </div>
  );
}
const kNone: ReadonlySet<string> = new Set();
