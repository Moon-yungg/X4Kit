// The one button: default (outlined), primary (accent), danger (destructive), quiet (no frame, toolbars), and the
// icon-only button whose label is required (it becomes the tooltip and the accessible name, CLAUDE.md UI rules).
import { forwardRef, type ButtonHTMLAttributes, type ReactNode } from 'react';
import { glyph } from '../icons';
import { cx } from './cx';

// `bare`: no button styling at all, for tiles, rows and chips whose own class styles the whole control
export type ButtonVariant = 'default' | 'primary' | 'danger' | 'quiet' | 'bare';

export interface ButtonProps extends Omit<ButtonHTMLAttributes<HTMLButtonElement>, 'type'> {
  variant?: ButtonVariant;
  icon?: number;  // a Glyph code point shown before the text
  type?: 'button' | 'submit';
  children: ReactNode;
}

export const Button = forwardRef<HTMLButtonElement, ButtonProps>(function Button({ variant = 'default', icon, className, type = 'button', children, ...rest }, ref) {
  return (
    <button ref={ref} type={type} className={variant === 'bare' ? className : cx('ui-button', `ui-button-${variant}`, className)} {...rest}>
      {icon !== undefined && <span className="ui-glyph ui-button-glyph" aria-hidden="true">{glyph(icon)}</span>}
      {children}
    </button>
  );
});

export interface IconButtonProps extends Omit<ButtonHTMLAttributes<HTMLButtonElement>, 'type' | 'children' | 'title' | 'aria-label'> {
  icon: number;
  label: string;  // translated: tooltip and accessible name
  title?: string;  // optional translated tooltip override; the accessible name remains `label`
  pressed?: boolean;  // a toggle (aria-pressed, accent tint)
  variant?: 'quiet' | 'danger';
  // the tooltip drawn by the page itself (data-hint, e.g. ViewHint over a 3D view) instead of the browser's, which a
  // native view covers
  pageHint?: boolean;
}

export const IconButton = forwardRef<HTMLButtonElement, IconButtonProps>(function IconButton({ icon, label, title, pressed, variant = 'quiet', pageHint, className, ...rest }, ref) {
  return (
    <button
      ref={ref}
      type="button"
      className={cx('ui-button', 'ui-icon-button', `ui-button-${variant}`, pressed && 'ui-pressed', className)}
      title={pageHint ? undefined : title ?? label}
      data-hint={pageHint ? label : undefined}
      aria-label={label}
      aria-pressed={pressed}
      {...rest}
    >
      <span className="ui-glyph" aria-hidden="true">{glyph(icon)}</span>
    </button>
  );
});

// A reference to another editor's entity drawn as a link (keyboard-operable button): its click opens that entity's
// tab, so Back (Alt+Left) returns here (shell/navHistory.ts). `title` is the translated tooltip ("Open item").
export interface EntityLinkProps extends Omit<ButtonHTMLAttributes<HTMLButtonElement>, 'type'> {
  children: ReactNode;
}
export function EntityLink({ className, children, ...rest }: EntityLinkProps) {
  return (
    <button type="button" className={cx('ui-link', className)} {...rest}>
      {children}
    </button>
  );
}

// An editable value inside a sentence or a row: a click changes it here (opens a popover, picker or small dialog). Drawn
// in text colour with a dashed accent underline, unlike a link (EntityLink: accent text, opens something else) or a
// read-only value (plain text).
export interface ValueButtonProps extends Omit<ButtonHTMLAttributes<HTMLButtonElement>, 'type'> {
  children: ReactNode;
}
export const ValueButton = forwardRef<HTMLButtonElement, ValueButtonProps>(function ValueButton({ className, children, ...rest }, ref) {
  return (
    <button ref={ref} type="button" className={cx('ui-value', className)} {...rest}>
      {children}
    </button>
  );
});
