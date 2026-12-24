// The field family: a labelled row (Field) and its controls - text, number (decimal comma, committed on Enter or leaving,
// invalid input keeps the old value), select, switch, checkbox, colour and vector. Validation shows at the field.
import { formatDecimal, parseDecimal } from './numbers';
import { useEffect, useId, useRef, useState, type CSSProperties, type KeyboardEvent, type ReactNode, type Ref } from 'react';
import { t } from '../services/i18n';
import './NumberField.css';
import { cx } from './cx';
import { Select } from './Select';
import { kAccentPalette, useTheme } from '../theme';

// The game field a control edits (docs/UI_DESIGN.md "Onboarding": the internal name only in tooltips): its name or path
// as the tables write it (`_maxStackCount`, `_list`, `_characterInfoOverridableFlags_Origin#1`) and a sentence from the
// format docs (English developer documentation like the name, editors/fieldDocs.ts) when there is one.
export interface GameField {
  name: string;
  doc?: string;
}

// a field tooltip: the control's own help first, then "Game field: <name>" and the docs' sentence on the next line
export function gameFieldTip(field: GameField, help?: string): string {
  const own = t('Game field: %1', field.name) + (field.doc ? '\n' + field.doc : '');
  return help ? help + '\n\n' + own : own;
}

// a labelled row: label left, control right, an error (or a hint) under the control; with a game field the whole row
// carries its tooltip (a control without its own title shows it too)
export function Field({ label, hint, error, children, htmlFor, className, gameField }: { label: string; hint?: string; error?: string; children: ReactNode; htmlFor?: string; className?: string; gameField?: GameField }) {
  const tip = gameField && gameFieldTip(gameField);
  return (
    <div className={cx('ui-field', className)} title={tip}>
      <label className="ui-field-label" htmlFor={htmlFor} title={tip ? label + '\n\n' + tip : label}>
        {label}
      </label>
      <div className="ui-field-control">
        {children}
        {error ? (
          <div className="ui-field-error" role="alert">
            {error}
          </div>
        ) : (
          hint && <div className="ui-field-hint">{hint}</div>
        )}
      </div>
    </div>
  );
}

interface TextFieldProps {
  value: string;
  onChange?: (value: string) => void;  // per keystroke (a controlled field)
  onCommit?: (value: string) => void | boolean;  // on Enter / leaving (false refuses: the old value shows again)
  multiline?: boolean;  // Ctrl+Enter commits
  readOnly?: boolean;
  disabled?: boolean;
  placeholder?: string;
  invalid?: boolean;
  autoFocus?: boolean;
  id?: string;
  ariaLabel?: string;
  title?: string;
  className?: string;
  style?: CSSProperties;
  // (a form's own keys - Enter runs the dialog - before the field's; preventDefault skips the field's handling)
  onKeyDown?: (e: KeyboardEvent<HTMLInputElement | HTMLTextAreaElement>) => void;
  onFocus?: () => void;
  onBlur?: () => void;  // after the commit
  inputRef?: Ref<HTMLInputElement | HTMLTextAreaElement>;
  list?: string;  // a <datalist> id (suggested values)
  inputMode?: 'text' | 'decimal' | 'numeric';
  rows?: number;
  maxLength?: number;
}

type TextFieldExtra = Omit<
  React.InputHTMLAttributes<HTMLInputElement | HTMLTextAreaElement>,
  'value' | 'onChange' | 'readOnly' | 'disabled' | 'placeholder' | 'autoFocus' | 'maxLength' | 'title' | 'style' |
    'spellCheck' | 'aria-label' | 'aria-invalid' | 'id' | 'onFocus' | 'onBlur' | 'onKeyDown'
>;

export function TextField({ value, onChange, onCommit, multiline, readOnly, disabled, placeholder, invalid, autoFocus, id, ariaLabel, title, className, style, onKeyDown, onFocus, onBlur, inputRef, list, inputMode, rows, maxLength, ...rest }: TextFieldProps & TextFieldExtra) {
  const [draft, setDraft] = useState(value);
  useEffect(() => setDraft(value), [value]);
  const shown = onChange ? value : draft;
  const commit = () => {
    if (onChange || !onCommit || draft === value) return;
    // (nothing left in it: most owners keep the old text then, and it shows again; one that takes it hands it in as `value`)
    if (onCommit(draft) === false || !draft.trim()) setDraft(value);
  };
  const keys = (e: KeyboardEvent<HTMLInputElement | HTMLTextAreaElement>) => {
    onKeyDown?.(e);
    if (e.defaultPrevented) return;
    if (e.key === 'Escape' && !onChange && draft !== value) {
      e.stopPropagation();  // (puts the text back; a second Escape closes the dialog)
      setDraft(value);
    } else if (e.key === 'Enter' && (!multiline || e.ctrlKey)) {
      if (multiline) e.preventDefault();
      commit();
    }
  };
  const common = {
    id,
    value: shown,
    readOnly,
    disabled,
    placeholder,
    autoFocus,
    maxLength,
    title,
    style,
    spellCheck: false,
    'aria-label': ariaLabel,
    'aria-invalid': invalid || undefined,
    onChange: (e: React.ChangeEvent<HTMLInputElement | HTMLTextAreaElement>) => (onChange ? onChange(e.target.value) : setDraft(e.target.value)),
    onFocus,
    onBlur: () => {
      commit();
      onBlur?.();
    },
    onKeyDown: keys,
  };
  return multiline ? (
    <textarea rows={rows} ref={inputRef as React.Ref<HTMLTextAreaElement>} className={cx('ui-input', 'ui-textarea', invalid && 'ui-invalid', className)} {...rest} {...common} />
  ) : (
    <input ref={inputRef as React.Ref<HTMLInputElement>} list={list} inputMode={inputMode} className={cx('ui-input', invalid && 'ui-invalid', className)} {...rest} {...common} />
  );
}

export interface NumberFieldProps {
  value: number | null;  // null: none yet
  onCommit: (value: number) => void;
  onClear?: () => void;  // the value may be missing: an emptied field takes it away
  min?: number;
  max?: number;
  digits?: number;  // shown with this many decimals; a change below their rounding is no change
  step?: number;  // ArrowUp / ArrowDown add or subtract it
  ungrouped?: boolean;  // no thousands separators: a year, an id
  live?: boolean;  // also commit every valid keystroke (a local preview value, not a host edit)
  disabled?: boolean;
  placeholder?: string;
  title?: string;
  ariaLabel?: string;
  id?: string;
  className?: string;  // replaces the field look (a panel's own compact number class)
  style?: CSSProperties;
}

// A decimal typed as text: "0.5", "0,5" (a decimal comma, as German / French users type it) and "50 %" all read; the
// value is taken on blur or Enter, never per keystroke (a controlled type="number" input with `Number(v) || 1` turned
// "0." into 1 before the 5 could be typed). What cannot be taken - no number, too small, too large, a part of a whole - stays
// as it was typed, marked, with the reason beneath it; Escape brings the old value back.
export function NumberField({ value, onCommit, onClear, min, max, digits, step, ungrouped, live, disabled, placeholder, title, ariaLabel, id, className, style }: NumberFieldProps) {
  const [draft, setDraft] = useState<string | null>(null);  // (null: not being typed in, the value shown)
  const focused = useRef(false);
  const [editing, setEditing] = useState(false);  // plain digits while the caret is in it, separators otherwise
  // (a new value from outside replaces the draft; a live field keeps what is being typed: "0." must not become "0")
  useEffect(() => {
    if (!live || !focused.current) setDraft(null);
  }, [value, live]);
  const format = (n: number | null) => n === null ? '' : formatDecimal(n, digits, undefined, !editing && !ungrouped);
  const whyNot = (text: string): string => {
    const n = parseDecimal(text);
    if (n === null) return (value === null || onClear) && !text.trim() ? '' : t('This is not a number.');
    if (min !== undefined && n < min) return t('At least %1.', formatDecimal(min));
    if (max !== undefined && n > max) return t('At most %1.', formatDecimal(max));
    return digits === 0 && !Number.isInteger(n) ? t('Only a whole number.') : '';
  };
  const [checked, setChecked] = useState(false);  // left or entered: from then on the reason shows
  const why = checked && draft !== null ? whyNot(draft) : '';
  const anchor = '--number' + useId().replace(/[^a-zA-Z0-9]/g, '_');
  const differs = (n: number) => value === null || Math.abs(n - value) > (digits === undefined ? 0 : Math.pow(10, -digits) / 2);
  const commit = () => {
    if (draft === null) return;
    if (whyNot(draft)) return setChecked(true);
    const n = parseDecimal(draft);
    setDraft(null);
    if (n === null) {
      if (value !== null) onClear?.();
    } else if (differs(n)) onCommit(n);
  };
  const nudge = (sign: number) => {
    const base = draft !== null ? (parseDecimal(draft) ?? value ?? 0) : value ?? 0;
    const v = Math.min(max ?? Infinity, Math.max(min ?? -Infinity, base + sign * (step ?? 1)));
    setDraft(null);
    if (differs(v)) onCommit(v);
  };
  return (<>
    <input
      id={id}
      className={cx(className ?? 'ui-input ui-number', why && 'ui-invalid')}
      inputMode="decimal"
      aria-invalid={why ? true : undefined}
      style={why ? { ...style, anchorName: anchor } as CSSProperties : style}
      title={title}
      placeholder={placeholder}
      aria-label={ariaLabel}
      disabled={disabled}
      spellCheck={false}
      value={draft ?? format(value)}
      onFocus={() => {
        focused.current = true;
        setEditing(true);
      }}
      onChange={(e) => {
        setDraft(e.target.value);
        setChecked(false);
        if (!live || whyNot(e.target.value)) return;
        const n = parseDecimal(e.target.value);
        if (n !== null && differs(n)) onCommit(n);
      }}
      onBlur={() => {
        focused.current = false;
        setEditing(false);
        commit();
      }}
      onKeyDown={(e) => {
        if (e.key === 'Enter') commit();
        else if (e.key === 'Escape' && draft !== null) {
          e.stopPropagation();
          setDraft(null);
        } else if (step !== undefined && (e.key === 'ArrowUp' || e.key === 'ArrowDown')) {
          e.preventDefault();
          nudge(e.key === 'ArrowUp' ? 1 : -1);
        }
      }}
    />
    {why && <span className="ui-number-why" role="alert" style={{ positionAnchor: anchor } as CSSProperties}>{why}</span>}
  </>
  );
}

export interface SelectOption {
  value: string;
  label: string;
  disabled?: boolean;
}

export function SelectField({ value, options, onChange, disabled, ariaLabel, id, className }: { value: string; options: SelectOption[]; onChange: (value: string) => void; disabled?: boolean; ariaLabel?: string; id?: string; className?: string }) {
  return (
    <Select id={id} className={cx('ui-input', 'ui-select', className)} value={value} disabled={disabled} aria-label={ariaLabel} onChange={(e) => onChange(e.target.value)}>
      {options.map((o) => (
        <option key={o.value} value={o.value} disabled={o.disabled}>
          {o.label}
        </option>
      ))}
    </Select>
  );
}

// an on/off setting that applies at once (a checkbox is for a choice confirmed later)
export function Switch({ checked, onChange, label, disabled, id }: { checked: boolean; onChange: (checked: boolean) => void; label: string; disabled?: boolean; id?: string }) {
  return (
    <button id={id} type="button" role="switch" aria-checked={checked} className={cx('ui-switch', checked && 'ui-on')} disabled={disabled} onClick={() => onChange(!checked)}>
      <span className="ui-switch-track" aria-hidden="true">
        <span className="ui-switch-thumb" />
      </span>
      <span className="ui-switch-label">{label}</span>
    </button>
  );
}

// a choice confirmed later (or a row's check in a list); without a label (a grid's check column) ariaLabel names it
export function Checkbox({ checked, onChange, label, ariaLabel, disabled, title, gameField, className, children, inputRef, indeterminate }: { checked: boolean; onChange: (checked: boolean) => void; label?: ReactNode; ariaLabel?: string; disabled?: boolean; title?: string; gameField?: GameField; className?: string; children?: ReactNode; inputRef?: React.RefObject<HTMLInputElement | null>; indeterminate?: boolean }) {
  const inner = useRef<HTMLInputElement>(null);
  const ref = inputRef ?? inner;
  useEffect(() => {
    if (ref.current) ref.current.indeterminate = !!indeterminate;
  }, [indeterminate, ref]);
  return (
    <label className={cx('ui-checkbox', disabled && 'ui-disabled', className)} title={gameField ? gameFieldTip(gameField, title) : title}>
      <input ref={ref} type="checkbox" checked={checked} disabled={disabled} aria-label={ariaLabel} onChange={(e) => onChange(e.target.checked)} />
      {label !== undefined && <span>{label}</span>}
      {children}
    </label>
  );
}

// one choice of a group (the others of the group are Radios with their own `checked`); children follow the label (a
// choice's own control, e.g. its "Choose..." button)
export function Radio({ checked, onChange, label, disabled, title, name, children, className }: { checked: boolean; onChange: () => void; label: ReactNode; disabled?: boolean; title?: string; name?: string; children?: ReactNode; className?: string }) {
  return (
    <label className={cx('ui-checkbox', disabled && 'ui-disabled', className)} title={title}>
      <input type="radio" name={name} checked={checked} disabled={disabled} onChange={onChange} />
      <span>{label}</span>
      {children}
    </label>
  );
}

export function ColorField({ value, onChange, ariaLabel, disabled, showThemeColor = true }: {
  value: string;
  onChange: (hex: string) => void;
  ariaLabel: string;
  disabled?: boolean;
  showThemeColor?: boolean;
}) {
  const theme = useTheme();
  const foreground = theme.dark ? '#ffffff' : '#000000';
  return (
    <span className="ui-color-field">
      <input type="color" className="ui-color" value={value} disabled={disabled} aria-label={ariaLabel} title={ariaLabel} onChange={(e) => onChange(e.target.value)} />
      {showThemeColor && <button type="button" className="ui-color-theme" style={{ backgroundColor: foreground }} disabled={disabled} aria-label={t('Theme color')} title={t('Theme color: black in light mode, white in dark mode')} onClick={() => onChange(foreground)} />}
    </span>
  );
}

export function RangeField({ label, value, min, max, step = 1, onChange, disabled, ariaLabel, displayValue, className }: {
  label: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  onChange: (value: number) => void;
  disabled?: boolean;
  ariaLabel: string;
  displayValue?: ReactNode;
  className?: string;
}) {
  return (
    <label className={cx('ui-range-field', className, disabled && 'ui-disabled')}>
      <span className="ui-range-label"><span>{label}</span><output>{displayValue ?? value}</output></span>
      <input className="ui-range" type="range" min={min} max={max} step={step} value={value} disabled={disabled}
        aria-label={ariaLabel} onChange={(event) => onChange(Number(event.currentTarget.value))} />
    </label>
  );
}

// a slider's step: about a hundredth of the way, as 1, 2 or 5 of its power of ten
export function slideStep(min: number, max: number, whole = false): number {
  const rough = (max - min) / 100, ten = 10 ** Math.floor(Math.log10(rough)), step = [1, 2, 5, 10].find((n) => n * ten >= rough * 0.999)! * ten;
  return whole ? Math.max(1, Math.round(step)) : step;
}

// The slider beside a number that has a least and a most. The number stays what counts: one outside the limits (a mod's)
// only stands at the end here. `onSlide` while it moves, `onCommit` once it is let go
export function Slider({ value, min, max, whole, unset, label, onSlide, onCommit }: {
  value: number; min: number; max: number; whole?: boolean; unset?: boolean; label: string; onSlide: (value: number) => void; onCommit: (value: number) => void;
}) {
  const moved = useRef<number | null>(null);
  const step = slideStep(min, max, whole);
  const done = () => {
    if (moved.current !== null) onCommit(moved.current);
    moved.current = null;
  };
  return (
    <input className={cx('ui-range ui-range-way', unset && 'ui-range-unset')} type="range" min={min} max={max} step="any" value={value} aria-label={label}
      style={{ '--way': `${unset ? 0 : (Math.min(max, Math.max(min, value)) - min) / (max - min) * 100}%` } as CSSProperties}
      onChange={(e) => {
        const to = Number(e.currentTarget.value);
        moved.current = Math.min(max, Math.max(min, Number((Math.round((to - min) / step) * step + min).toPrecision(12))));
        onSlide(moved.current);
      }}
      onPointerUp={done} onKeyUp={done} onBlur={done}
      onKeyDown={(e) => {
        const by = ({ ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1, PageUp: 10, PageDown: -10 } as Record<string, number>)[e.key];
        if (!by) return;
        e.preventDefault();  // (step="any" has no steps of its own)
        moved.current = Math.min(max, Math.max(min, Number(((moved.current ?? value) + by * step).toPrecision(12))));
        onSlide(moved.current);
      }} />
  );
}

export function AccentColorField({ ariaLabel, disabled, onChange }: {
  ariaLabel: string;
  disabled?: boolean;
  onChange: (choice: string) => void;
}) {
  const theme = useTheme();
  return (
    <span className="ui-accent-field" role="group" aria-label={ariaLabel}>
      <span className="ui-accent-palette">
        {kAccentPalette.map((color) => (
          <button
            key={color}
            type="button"
            className="ui-accent-swatch"
            style={{ backgroundColor: color }}
            disabled={disabled}
            aria-pressed={theme.accentChoice === color}
            aria-label={`${ariaLabel} ${color}`}
            title={color}
            onClick={() => onChange(color)}
          />
        ))}
      </span>
      <span className="ui-accent-special">
        <button
          type="button"
          className="ui-accent-special-option"
          disabled={disabled}
          aria-pressed={theme.themeAccent}
          aria-label={t('Theme color')}
          title={t('Theme color: black in light mode, white in dark mode')}
          onClick={() => onChange('theme')}
        >
          <span className="ui-accent-theme-swatch" aria-hidden="true" />
          {t('Theme color')}
        </button>
        <button
          type="button"
          className="ui-accent-special-option"
          disabled={disabled}
          aria-pressed={theme.systemAccent}
          aria-label={t('System accent')}
          title={t('System accent')}
          onClick={() => onChange('system')}
        >
          <span className="ui-accent-system-swatch" style={{ '--ui-color-system': theme.accent } as CSSProperties} aria-hidden="true" />
          {t('System')}
        </button>
      </span>
    </span>
  );
}

// x / y / z (or more) side by side, each committed on its own
export function VectorField({ values, onCommit, labels = ['X', 'Y', 'Z', 'W'], digits, min, max, step, disabled, ariaLabel }: {
  values: number[];
  onCommit: (index: number, value: number) => void;
  labels?: string[];
  digits?: number;
  min?: number;
  max?: number;
  step?: number;
  disabled?: boolean;
  ariaLabel?: string;  // the vector's name; each part reads "<name> X"
}) {
  const base = useId();
  return (
    <span className="ui-vector" role="group" aria-label={ariaLabel}>
      {values.map((v, i) => (
        <NumberField
          key={i}
          id={`${base}-${i}`}
          value={v}
          digits={digits}
          min={min}
          max={max}
          step={step}
          disabled={disabled}
          ariaLabel={`${ariaLabel ? ariaLabel + ' ' : ''}${labels[i] ?? i + 1}`}
          onCommit={(n) => onCommit(i, n)}
        />
      ))}
    </span>
  );
}
