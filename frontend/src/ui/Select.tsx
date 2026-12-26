// A design-system combo box. The native select remains as a visually hidden value source so form events and the
// editor's UI automation can still set a value; the trigger and popup are drawn by the page.
import { Children, Fragment, isValidElement, useEffect, useId, useLayoutEffect, useMemo, useRef, useState, type ChangeEventHandler, type FocusEventHandler, type KeyboardEventHandler, type ReactNode, type SelectHTMLAttributes } from 'react';
import { createPortal } from 'react-dom';
import { Glyph, glyph } from '../icons';
import { useOverlay } from '../useOverlay';
import { cx } from './cx';
import { folded } from '../folded';

type Choice = { kind: 'option'; value: string; label: string; disabled: boolean; title?: string } | { kind: 'group'; label: string };

function textOf(node: ReactNode): string {
  if (node == null || typeof node === 'boolean') return '';
  if (typeof node === 'string' || typeof node === 'number') return String(node);
  if (Array.isArray(node)) return node.map(textOf).join('');
  if (isValidElement<{ children?: ReactNode }>(node)) return textOf(node.props.children);
  return '';
}

function choicesOf(nodes: ReactNode): Choice[] {
  return Children.toArray(nodes).flatMap((node) => {
    if (!isValidElement<{ children?: ReactNode; value?: string | number; label?: string; disabled?: boolean; title?: string }>(node)) return [];
    if (node.type === Fragment) return choicesOf(node.props.children);
    if (node.type === 'option') {
      const label = node.props.label ?? textOf(node.props.children);
      return [{ kind: 'option' as const, value: String(node.props.value ?? label), label, disabled: !!node.props.disabled, title: node.props.title }];
    }
    if (node.type === 'optgroup') {
      const items = choicesOf(node.props.children);
      return items.length ? [{ kind: 'group' as const, label: node.props.label ?? '' }, ...items] : [];
    }
    return choicesOf(node.props.children);
  });
}

export type SelectProps = Omit<SelectHTMLAttributes<HTMLSelectElement>, 'onChange' | 'onFocus' | 'onBlur' | 'onKeyDown' | 'value' | 'defaultValue' | 'children'> & {
  value?: string | number;
  defaultValue?: string | number;
  children: ReactNode;
  onChange?: ChangeEventHandler<HTMLSelectElement>;
  onFocus?: FocusEventHandler<HTMLButtonElement>;
  onBlur?: FocusEventHandler<HTMLButtonElement>;
  onKeyDown?: KeyboardEventHandler<HTMLButtonElement>;
};

export function Select({ value, defaultValue, children, onChange, onFocus, onBlur, onKeyDown, className, id, title, disabled, autoFocus, style, tabIndex, ...attrs }: SelectProps) {
  const choices = useMemo(() => choicesOf(children), [children]);
  const firstEnabled = choices.find((choice) => choice.kind === 'option' && !choice.disabled);
  const firstValue = firstEnabled?.kind === 'option' ? firstEnabled.value : '';
  const [ownValue, setOwnValue] = useState(String(defaultValue ?? firstValue));
  const selected = value === undefined ? ownValue : String(value);
  const selectedIndex = choices.findIndex((choice) => choice.kind === 'option' && choice.value === selected);
  const selectedAt = selectedIndex >= 0 ? choices[selectedIndex] : undefined;
  const selectedChoice = selectedAt?.kind === 'option' ? selectedAt : undefined;
  const [open, setOpen] = useState(false);
  const [activeIndex, setActiveIndex] = useState(-1);
  const [position, setPosition] = useState<{ top: number; left: number; width: number; maxHeight: number } | null>(null);
  const trigger = useRef<HTMLButtonElement>(null);
  const native = useRef<HTMLSelectElement>(null);
  const popup = useRef<HTMLDivElement>(null);
  const popupShown = useOverlay(popup, open && position !== null);
  const optionRefs = useRef(new Map<number, HTMLDivElement>());
  const typeahead = useRef('');
  const typeaheadTimer = useRef<number | undefined>(undefined);
  const base = useId();
  const listId = `${base}-list`;
  const enabledIndexes = useMemo(() => choices.flatMap((choice, index) => choice.kind === 'option' && !choice.disabled ? [index] : []), [choices]);
  const activeOptionId = open && activeIndex >= 0 ? `${base}-option-${activeIndex}` : undefined;

  const firstEnabledFrom = (from: number, direction: 1 | -1) => {
    if (!enabledIndexes.length) return -1;
    const ordered = direction > 0 ? enabledIndexes : [...enabledIndexes].reverse();
    const found = ordered.find((index) => direction > 0 ? index >= from : index <= from);
    return found ?? (direction > 0 ? enabledIndexes[0] : enabledIndexes[enabledIndexes.length - 1]);
  };
  const openMenu = (at = selectedIndex) => {
    if (disabled || !enabledIndexes.length) return;
    setActiveIndex(choices[at]?.kind === 'option' && !choices[at].disabled ? at : firstEnabledFrom(at < 0 ? 0 : at, 1));
    setOpen(true);
  };
  const closeMenu = () => setOpen(false);
  const choose = (index: number) => {
    const choice = choices[index];
    if (!choice || choice.kind !== 'option' || choice.disabled) return;
    if (value === undefined) setOwnValue(choice.value);
    const element = native.current;
    if (element && element.value !== choice.value) {
      Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'value')?.set?.call(element, choice.value);
      element.dispatchEvent(new Event('input', { bubbles: true }));
      element.dispatchEvent(new Event('change', { bubbles: true }));
    }
    closeMenu();
    trigger.current?.focus();
  };

  useLayoutEffect(() => {
    if (!open || !trigger.current) return;
    const place = () => {
      const rect = trigger.current!.getBoundingClientRect();
      const pad = 8;
      const maxHeight = Math.max(96, Math.min(320, window.innerHeight - pad * 2));
      const menuHeight = Math.min(maxHeight, Math.max(30, choices.length * 26 + 8));
      const below = window.innerHeight - rect.bottom - pad;
      const above = rect.top - pad;
      const top = below >= Math.min(menuHeight, 150) || below >= above
        ? Math.min(rect.bottom + 3, window.innerHeight - pad)
        : Math.max(pad, rect.top - menuHeight - 3);
      // (the names of groups are longer than what a narrow list has to choose from: S, M, L)
      const width = choices.some((choice) => choice.kind === 'group') ? Math.min(Math.max(rect.width, 220), window.innerWidth - pad * 2) : rect.width;
      const left = Math.max(pad, Math.min(rect.left, window.innerWidth - width - pad));
      setPosition({ top, left, width, maxHeight: top < rect.top ? Math.min(menuHeight, above - 3) : Math.min(maxHeight, window.innerHeight - top - pad) });
    };
    place();
    const outside = (event: PointerEvent) => {
      const target = event.target as Node;
      if (!trigger.current?.contains(target) && !popup.current?.contains(target)) closeMenu();
    };
    document.addEventListener('pointerdown', outside, true);
    window.addEventListener('resize', place);
    document.addEventListener('scroll', place, true);
    return () => {
      document.removeEventListener('pointerdown', outside, true);
      window.removeEventListener('resize', place);
      document.removeEventListener('scroll', place, true);
    };
  }, [open, choices]);

  useEffect(() => {
    if (open && activeIndex >= 0) optionRefs.current.get(activeIndex)?.scrollIntoView({ block: 'nearest' });
  }, [activeIndex, open]);
  useEffect(() => {
    if (autoFocus) trigger.current?.focus();
  }, [autoFocus]);
  useEffect(() => () => window.clearTimeout(typeaheadTimer.current), []);

  const handleKeyDown: KeyboardEventHandler<HTMLButtonElement> = (event) => {
    onKeyDown?.(event);
    if (event.defaultPrevented) return;
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
      event.preventDefault();
      if (!open) openMenu();
      else setActiveIndex(firstEnabledFrom(activeIndex + (event.key === 'ArrowDown' ? 1 : -1), event.key === 'ArrowDown' ? 1 : -1));
    } else if (event.key === 'Home') {
      event.preventDefault();
      if (open) setActiveIndex(enabledIndexes[0] ?? -1);
      else choose(enabledIndexes[0] ?? -1);
    } else if (event.key === 'End') {
      event.preventDefault();
      if (open) setActiveIndex(enabledIndexes[enabledIndexes.length - 1] ?? -1);
      else choose(enabledIndexes[enabledIndexes.length - 1] ?? -1);
    } else if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault();
      if (open) choose(activeIndex);
      else openMenu();
    } else if (event.key === 'Escape' && open) {
      event.preventDefault();
      closeMenu();
    } else if (event.key === 'Tab' && open) closeMenu();
    else if (!event.ctrlKey && !event.altKey && !event.metaKey && event.key.length === 1) {
      typeahead.current += folded(event.key);
      window.clearTimeout(typeaheadTimer.current);
      typeaheadTimer.current = window.setTimeout(() => { typeahead.current = ''; }, 700);
      const match = enabledIndexes.find((index) => folded((choices[index] as Extract<Choice, { kind: 'option' }>).label).startsWith(typeahead.current));
      if (match !== undefined) {
        event.preventDefault();
        if (open) setActiveIndex(match);
        else choose(match);
      }
    }
  };

  const dataAndAria = Object.fromEntries(Object.entries(attrs).filter(([key]) => key.startsWith('aria-') || key.startsWith('data-')));
  const nativeAttrs = Object.fromEntries(Object.entries(attrs).filter(([key]) => !key.startsWith('aria-') && !key.startsWith('data-') && !['onFocus', 'onBlur', 'onKeyDown', 'onKeyUp', 'onClick', 'onChange', 'onInput'].includes(key)));

  return (
    <span className="ui-combo">
      <button
        {...dataAndAria}
        ref={trigger}
        id={id}
        type="button"
        className={cx('ui-combo-trigger', className)}
        role="combobox"
        aria-label={typeof attrs['aria-label'] === 'string' ? attrs['aria-label'] : selectedChoice?.label}
        aria-haspopup="listbox"
        aria-expanded={open}
        aria-controls={listId}
        aria-activedescendant={activeOptionId}
        title={title}
        disabled={disabled}
        style={style}
        tabIndex={tabIndex}
        autoFocus={autoFocus}
        onFocus={onFocus}
        onBlur={onBlur}
        onKeyDown={handleKeyDown}
        onClick={() => open ? closeMenu() : openMenu()}
      >
        <span className="ui-combo-value">{selectedChoice?.label ?? ''}</span>
        <span className="ui-glyph ui-combo-chevron" aria-hidden="true">{glyph(open ? Glyph.ChevronUp : Glyph.ChevronDown)}</span>
      </button>
      <select ref={native} {...nativeAttrs} className="ui-combo-native" value={selected} onChange={onChange} aria-hidden="true" tabIndex={-1}>
        {children}
      </select>
      {open && position && createPortal(
        <div ref={popup} className="ui-combo-popup" id={listId} role="listbox" style={{ top: position.top, left: position.left, width: position.width, maxHeight: position.maxHeight, visibility: popupShown ? undefined : 'hidden' }}>
          {choices.map((choice, index) => choice.kind === 'group' ? (
            <div key={`${base}-group-${index}`} className="ui-combo-group" role="presentation">{choice.label}</div>
          ) : (
            <div
              key={`${base}-option-${index}`}
              ref={(node) => {
                if (node) optionRefs.current.set(index, node);
                else optionRefs.current.delete(index);
              }}
              id={`${base}-option-${index}`}
              className={cx('ui-combo-option', index === activeIndex && 'ui-active', choice.value === selected && 'ui-current', choice.disabled && 'ui-disabled')}
              role="option"
              aria-selected={choice.value === selected}
              aria-disabled={choice.disabled || undefined}
              title={choice.title}
              onPointerDown={(event) => event.preventDefault()}
              onPointerMove={() => !choice.disabled && setActiveIndex(index)}
              onClick={() => choose(index)}
            >
              {choice.label}
            </div>
          ))}
        </div>,
        document.body,
      )}
    </span>
  );
}
