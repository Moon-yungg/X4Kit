// A searchable choice in a dialog (the Qt editor's small picker dialogs: search line, list, OK / Cancel): Enter takes
// the highlighted entry, Escape cancels, the arrow keys / Page Up / Page Down / Home / End move (also while typing in
// the search line), a double click takes one. Virtualised: the skill table has thousands of rows. An optional preview
// shows the highlighted entry beside the list.
import { useEffect, useId, useMemo, useRef, useState, type ReactNode } from 'react';
import { useVirtualizer } from '@tanstack/react-virtual';
import { t, useCatalog } from '../services/i18n';
import { Glyph } from '../icons';
import { Button } from './Button';
import { cx } from './cx';
import { Dialog } from './Dialog';
import { useRowHeight } from './rowHeight';
import { folded } from '../folded';

export interface PickerEntry {
  key: string;
  label: string;
  hint?: string;
  icon?: ReactNode;  // before the label (a file entry's system icon: <FileIcon>)
}

export interface PickerProps<E extends PickerEntry = PickerEntry> {
  title: string;
  placeholder: string;
  entries: E[] | null;  // null: still reading
  current?: string;  // highlighted first
  onPick: (key: string) => void;
  multiple?: boolean;
  initialSelected?: string[];  // initial checked keys for a multi-choice picker opened more than once
  onPickMany?: (keys: string[]) => void;
  onCancel: () => void;
  loading?: string;  // the text while entries is null
  error?: string;  // the entries could not be read (translated): shown instead of "Reading..."
  preview?: (entry: E) => ReactNode;  // beside the list for the highlighted entry
  renderLabel?: (entry: E) => ReactNode;  // display-only label; virtual rows mount only while visible
  matches?: (entry: E, words: string[]) => boolean;  // default: every word in label, key or hint
  // ordering of a typed search (higher first, ties keep the given order); pickerScore ranks label hits over key / hint
  // hits, a host's ranked search passes its own score; omitted: the given order
  score?: (entry: E, words: string[]) => number;
  okLabel?: string;
  hint?: ReactNode;  // above the search line (what is chosen for; an error of the action the pick runs)
  empty?: string;  // instead of "Nothing found" while nothing is typed (an empty source: "No blueprints yet")
  // the host searches: every typed text goes here and `entries` are its (already matching) hits, not filtered again
  onFilter?: (text: string) => void;
  busy?: boolean;  // the pick is running: OK off, Enter / double click ignored
  action?: { label: string; on?: boolean; onClick: (highlighted: string | undefined) => void };  // beside the search line: make a new one
  aside?: ReactNode;  // in the place of the preview: a small form of that action
}

const defaultMatch = (e: PickerEntry, words: string[]) => {
  const text = folded(`${e.label} ${e.key} ${e.hint ?? ''}`);
  return words.every((w) => text.includes(w));
};

// the word found where a word of the text starts (after a space, "_", "(" ...)
function startsWord(text: string, word: string): boolean {
  for (let at = text.indexOf(word); at >= 0; at = text.indexOf(word, at + 1)) if (at === 0 || !/[\p{L}\p{N}]/u.test(text[at - 1])) return true;
  return false;
}

// how well an entry fits the typed words: the whole label, a label start, a word start in the label, inside the label,
// then the key and the hint (pure, unit-tested; the Picker's usual `score`)
export function pickerScore(e: PickerEntry, words: string[]): number {
  if (!words.length) return 0;
  const label = folded(e.label), key = folded(e.key), hint = folded(e.hint ?? '');
  const whole = words.join(' ');
  let score = label === whole || key === whole ? 1000 : label.startsWith(whole) ? 500 : key.startsWith(whole) ? 300 : 0;
  for (const w of words) {
    if (label.startsWith(w)) score += 40;
    else if (startsWord(label, w)) score += 30;
    else if (label.includes(w)) score += 20;
    else if (key.includes(w)) score += 10;
    else if (hint.includes(w)) score += 5;
  }
  // (a shorter label is the closer hit among equals)
  return score - Math.min(label.length, 99) / 100;
}

export function Picker<E extends PickerEntry>({ title, placeholder, entries, current, onPick: pick, multiple, initialSelected, onPickMany, onCancel, loading, error, preview, renderLabel, matches = defaultMatch, score, okLabel, hint, empty, onFilter, busy, action, aside }: PickerProps<E>) {
  useCatalog();
  const [filter, setFilter] = useState('');
  const [selectedKeys, setSelectedKeys] = useState<Set<string>>(() => new Set(initialSelected));
  const onPick = (key: string) => !busy && pick(key);
  const toggle = (key: string) => setSelectedKeys((selected) => {
    const next = new Set(selected);
    if (!next.delete(key)) next.add(key);
    return next;
  });
  const shown = useMemo(() => {
    const words = folded(filter).split(/\s+/).filter(Boolean);
    const hits = onFilter ? (entries ?? []) : (entries ?? []).filter((e) => matches(e, words));
    if (!score || !words.length) return hits;
    return hits
      .map((e, i) => ({ e, i, s: score(e, words) }))
      .sort((a, b) => b.s - a.s || a.i - b.i)
      .map((r) => r.e);
  }, [entries, filter, matches, score, onFilter]);
  const [index, setIndex] = useState(-1);
  // (the current choice highlighted once the entries are there, else the first match; keyed by the shown keys, not the
  // array: a parent passing a new but equal list on every render does not reset the highlight)
  const shownKeys = shown.map((e) => e.key).join('\u0001');
  useEffect(() => {
    const at = current ? shown.findIndex((e) => e.key === current) : -1;
    setIndex(at >= 0 ? at : shown.length ? 0 : -1);
  }, [shownKeys, current]);  // eslint-disable-line react-hooks/exhaustive-deps
  const row = useRowHeight() + 2;
  const list = useRef<HTMLDivElement>(null);
  const virtual = useVirtualizer({ count: shown.length, getScrollElement: () => list.current, estimateSize: () => row, overscan: 12 });
  useEffect(() => virtual.measure(), [row]);  // eslint-disable-line react-hooks/exhaustive-deps
  useEffect(() => {
    if (index >= 0) virtual.scrollToIndex(index, { align: 'auto' });
  }, [index]);  // eslint-disable-line react-hooks/exhaustive-deps
  const take = () => {
    if (busy) return;
    if (multiple) {
      const keys = selectedKeys.size ? [...selectedKeys] : index >= 0 && shown[index] ? [shown[index].key] : [];
      if (keys.length) onPickMany?.(keys);
    } else if (index >= 0 && shown[index]) onPick(shown[index].key);
  };
  const keys = (e: React.KeyboardEvent) => {
    const page = Math.max(1, Math.floor((list.current?.clientHeight ?? 240) / row) - 1);
    const move = (to: number) => {
      e.preventDefault();
      setIndex(Math.max(0, Math.min(shown.length - 1, to)));
    };
    if (multiple && (e.target as HTMLElement).tagName !== 'INPUT' && (e.key === ' ' || (e.ctrlKey && e.key.toLowerCase() === 'a'))) {
      e.preventDefault();
      if (e.ctrlKey && e.key.toLowerCase() === 'a') setSelectedKeys((selected) => new Set([...selected, ...shown.map((entry) => entry.key)]));
      else if (index >= 0 && shown[index]) toggle(shown[index].key);
    } else if (e.key === 'Enter') {
      e.preventDefault();
      take();
    } else if (e.key === 'ArrowDown') move(index + 1);
    else if (e.key === 'ArrowUp') move(index - 1);
    else if (e.key === 'PageDown') move(index + page);
    else if (e.key === 'PageUp') move(index - page);
    // (Home / End move in the list only from the list: in the search line they move the caret)
    else if ((e.key === 'Home' || e.key === 'End') && (e.target as HTMLElement).tagName !== 'INPUT') move(e.key === 'Home' ? 0 : shown.length - 1);
  };
  const highlighted = index >= 0 ? shown[index] : undefined;
  const base = useId();
  const optionId = (i: number) => `${base}-option-${i}`;
  return (
    <Dialog
      title={title}
      onClose={onCancel}
      className={cx('ui-picker', !!(preview || aside) && 'ui-picker-with-preview')}
      onKeyDown={keys}
      footer={
        <>
          <Button variant="primary" disabled={(multiple ? !selectedKeys.size : index < 0) || busy} onClick={take}>
            {multiple ? t('Add selected items') : okLabel ?? t('OK')}
          </Button>
          <Button onClick={onCancel}>{t('Cancel')}</Button>
        </>
      }
    >
      {hint && <div className="ui-picker-note-line">{hint}</div>}
      {multiple && <div className="ui-picker-note-line">{t('%1 items selected', selectedKeys.size)}</div>}
      <div className="ui-picker-search"><input
        className="ui-input"
        autoFocus
        spellCheck={false}
        placeholder={placeholder}
        aria-label={placeholder}
        aria-controls={`${base}-list`}
        aria-activedescendant={index >= 0 ? optionId(index) : undefined}
        value={filter}
        onChange={(e) => {
          setFilter(e.target.value);
          onFilter?.(e.target.value);
        }}
      />
      {action && <Button icon={Glyph.Add} aria-pressed={action.on} data-picker-action onClick={() => action.onClick(index >= 0 ? shown[index]?.key : undefined)}>{action.label}</Button>}
      </div>
      <div className="ui-picker-body">
        {/* (a listbox holds options only: while it shows a note instead - reading, an error, nothing found - it is a group) */}
        <div ref={list} id={`${base}-list`} className="ui-picker-list" role={shown.length ? 'listbox' : 'group'} aria-label={title} aria-multiselectable={multiple || undefined} tabIndex={0}>
          {entries === null && error && <div className="ui-picker-note ui-picker-error" role="alert">{error}</div>}
          {entries === null && !error && <div className="ui-picker-note">{loading ?? t('Reading...')}</div>}
          {entries !== null && shown.length === 0 && <div className="ui-picker-note" role="status">{empty && !filter ? empty : t('Nothing found')}</div>}
          <div style={{ height: virtual.getTotalSize(), position: 'relative' }}>
            {virtual.getVirtualItems().map((v) => {
              const e = shown[v.index];
              return (
                <div
                  key={e.key}
                  id={optionId(v.index)}
                  role="option"
                  aria-selected={multiple ? selectedKeys.has(e.key) : v.index === index}
                  className={cx('ui-picker-row', v.index === index && 'ui-selected', multiple && selectedKeys.has(e.key) && 'ui-picker-row-checked')}
                  style={{ top: v.start, height: row }}
                  title={e.hint ? `${e.label}\n${e.hint}` : e.label}
                  onClick={() => (setIndex(v.index), multiple && toggle(e.key))}
                  onDoubleClick={() => {
                    if (!multiple) onPick(e.key);
                    else {
                      const next = new Set(selectedKeys);
                      next.add(e.key);
                      onPickMany?.([...next]);
                    }
                  }}
                >
                  {multiple && <span className={cx('ui-picker-check', selectedKeys.has(e.key) && 'checked')} aria-hidden="true" />}
                  {e.icon}
                  <span className="ui-picker-label">{renderLabel ? renderLabel(e) : e.label}</span>
                  {e.hint && <span className="ui-picker-hint">{e.hint}</span>}
                </div>
              );
            })}
          </div>
        </div>
        {/* (Enter in the form is the form's, not the list's) */}
        {aside ? <div className="ui-picker-preview" onKeyDown={(e) => e.key !== 'Escape' && e.key !== 'Tab' && e.stopPropagation()}>{aside}</div>
          : preview && <div className="ui-picker-preview">{highlighted && preview(highlighted)}</div>}
      </div>
    </Dialog>
  );
}
