// The one search line of a panel (docs/UI_DESIGN.md "Search fields"): what is typed reaches onChange after one shared
// debounce (Enter, the clear button and Escape at once), a clear button while it holds text, Escape clears it (a second
// Escape goes on to the dialog / panel), Arrow Down moves into the list below it. Ctrl+F focuses the search line of
// the panel in front (focusPanelSearch, App.tsx's key handler).
import { forwardRef, useEffect, useImperativeHandle, useRef, useState, type CSSProperties, type RefObject } from 'react';
import { glyph, Glyph } from '../icons';
import { t } from '../services/i18n';
import { cx } from './cx';

export const kSearchDebounce = 150;  // ms: the panels' former 0 / 150 / 250 ms in one value

export interface SearchFieldProps {
  value: string;
  onChange: (value: string) => void;  // debounced; '' at once on clear
  placeholder: string;  // translated; also the accessible name unless ariaLabel is given
  ariaLabel?: string;
  list?: RefObject<HTMLElement | null>;  // Arrow Down focuses it
  onArrowDown?: () => void;  // instead of focusing `list` (a list that also selects its first row)
  onEnter?: (value: string) => void;
  debounce?: number;  // 0: every keystroke at once (a field whose value drives nothing expensive)
  autoFocus?: boolean;
  id?: string;
  title?: string;
  className?: string;  // on the wrapper (its flex sizing in a toolbar)
  inputClassName?: string;
  style?: CSSProperties;
  disabled?: boolean;
}

export const SearchField = forwardRef<HTMLInputElement, SearchFieldProps>(function SearchField(
  { value, onChange, placeholder, ariaLabel, list, onArrowDown, onEnter, debounce = kSearchDebounce, autoFocus, id, title, className, inputClassName, style, disabled },
  ref,
) {
  const [draft, setDraft] = useState(value);
  const input = useRef<HTMLInputElement>(null);
  useImperativeHandle(ref, () => input.current!, []);
  const timer = useRef(0);
  const sent = useRef(value);
  const latest = useRef(onChange);
  latest.current = onChange;
  // (a value set from outside - a command, a reset - replaces the draft; our own debounced value coming back does not)
  useEffect(() => {
    if (value !== sent.current) {
      sent.current = value;
      window.clearTimeout(timer.current);
      setDraft(value);
    }
  }, [value]);
  useEffect(() => () => window.clearTimeout(timer.current), []);
  const send = (text: string) => {
    window.clearTimeout(timer.current);
    if (text === sent.current) return;
    sent.current = text;
    latest.current(text);
  };
  const type = (text: string) => {
    setDraft(text);
    window.clearTimeout(timer.current);
    if (debounce <= 0) send(text);
    else timer.current = window.setTimeout(() => send(text), debounce);
  };
  const clear = () => {
    setDraft('');
    send('');
  };
  const keys = (e: React.KeyboardEvent<HTMLInputElement>) => {
    if (e.key === 'Escape' && draft) {
      e.preventDefault();
      e.stopPropagation();  // (the text goes; a second Escape closes the dialog)
      clear();
    } else if (e.key === 'Enter') {
      send(draft);
      onEnter?.(draft);
    } else if (e.key === 'ArrowDown' && !e.altKey && (onArrowDown || list)) {
      e.preventDefault();
      send(draft);
      if (onArrowDown) onArrowDown();
      else list?.current?.focus();
    }
  };
  return (
    <span className={cx('ui-search', className)} style={style}>
      <span className="ui-glyph ui-search-glyph" aria-hidden="true">{glyph(Glyph.Search)}</span>
      <input
        ref={input}
        id={id}
        type="text"
        className={cx('ui-input', 'ui-search-input', inputClassName)}
        data-search-field=""
        spellCheck={false}
        autoComplete="off"
        autoFocus={autoFocus}
        disabled={disabled}
        placeholder={placeholder}
        aria-label={ariaLabel ?? placeholder}
        title={title}
        value={draft}
        onChange={(e) => type(e.target.value)}
        onKeyDown={keys}
      />
      {draft && !disabled && (
        <button
          type="button"
          className="ui-search-clear"
          tabIndex={-1}
          title={t('Clear search (Esc)')}
          aria-label={t('Clear search')}
          onMouseDown={(e) => e.preventDefault()}  // (the field keeps the focus)
          onClick={() => {
            clear();
            input.current?.focus();
          }}
        >
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Cancel)}</span>
        </button>
      )}
    </span>
  );
});

const visible = (el: Element) => (el as HTMLElement).getClientRects().length > 0;

// Ctrl+F outside a text view: the search line nearest the focus (its panel / section), else the one in the dock group
// in front (not behind a dialog: `inGroups` false); selects its text. False when there is none (the key does nothing).
export function focusPanelSearch(from: Element | null = document.activeElement, inGroups = true): boolean {
  const pick = (root: Element | null | undefined): HTMLInputElement | null => {
    if (!root) return null;
    for (const el of root.querySelectorAll('input[data-search-field]')) if (visible(el) && !(el as HTMLInputElement).disabled) return el as HTMLInputElement;
    return null;
  };
  let found: HTMLInputElement | null = null;
  for (let at = from instanceof HTMLElement && from !== document.body ? from : null; at && at !== document.body && !found; at = at.parentElement) {
    if (at.matches('input[data-search-field]')) found = at as HTMLInputElement;
    else found = pick(at);
    if (at.classList.contains('dv-groupview')) break;  // (not into a neighbouring group)
  }
  if (!found && inGroups) found = pick(document.querySelector('.dv-groupview.dv-active-group .dv-content-container'));
  if (!found) return false;
  found.focus();
  found.select();
  return true;
}
