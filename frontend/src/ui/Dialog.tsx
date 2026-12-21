// The one dialog: a backdrop over the window (or over its panel), Escape and a click beside it close it, Tab stays
// inside (focus trap), the focus goes back where it was when it closes. The backdrop class is registered as an overlay
// (occlusions.ts), so the dialog stays above the native 3D views. Never window.confirm / prompt (CLAUDE.md).
// A window dialog is portalled to the end of body: one opened later (a confirmDialog from inside a dialog) lies after it
// in the DOM and so stacks on top, whatever component tree opened it; a panel dialog stays in place to cover its panel.
import { useEffect, useId, useLayoutEffect, useRef, useState, type ReactNode } from 'react';
import { createPortal } from 'react-dom';
import { useEscape } from '../useEscape';
import { cx } from './cx';

export const kDialogBackdrop = 'ui-dialog-backdrop';

// The open window dialogs (not a panel's, not the alertdialog questions). One opened from outside them (a command, a
// menu, a shortcut) replaces them: five commands in a row left five modals stacked. One opened from inside one (the
// focus there: a picker or a nested form) stacks on it; a dialog that cannot close now (onClose null) stays.
interface OpenDialog {
  box: React.RefObject<HTMLDivElement | null>;
  close: React.RefObject<(() => void) | null>;
}
const openDialogs = new Set<OpenDialog>();

const kFocusable = 'button:not(:disabled), [href], input:not(:disabled), select:not(:disabled), textarea:not(:disabled), [tabindex]:not([tabindex="-1"])';

export interface DialogProps {
  title: string;  // the heading and the accessible name
  onClose: (() => void) | null;  // Escape, a click beside it; null: cannot be closed right now (while it works)
  closeOnBackdrop?: boolean;  // false: only Escape and its own buttons close it (a long form a stray click must not lose)
  children: ReactNode;
  footer?: ReactNode;  // the buttons, right below the content
  role?: 'dialog' | 'alertdialog';
  scope?: 'window' | 'panel';  // panel: covers the nearest positioned ancestor only (a panel's own dialog)
  size?: 'narrow' | 'normal' | 'wide';
  className?: string;
  backdropClassName?: string;
  onKeyDown?: (event: React.KeyboardEvent) => void;
  mcp?: string;  // data-mcp on the dialog box: the MCP UI tools address it (and its controls) as mcp:<name>
}

export function Dialog({ title, onClose, closeOnBackdrop = true, children, footer, role = 'dialog', scope = 'window', size = 'normal', className, backdropClassName, onKeyDown, mcp }: DialogProps) {
  const titleId = useId();
  const box = useRef<HTMLDivElement>(null);
  useEscape(box, onClose);
  // (the focus that opened the dialog gets it back afterwards; read while rendering, before an autoFocus control moves it)
  const [before] = useState(() => document.activeElement as HTMLElement | null);
  useLayoutEffect(
    () => () => {
      if (before?.isConnected && before !== document.body) before.focus();
    },
    [before],
  );
  const close = useRef(onClose);
  close.current = onClose;
  const replaced = useRef(false);  // (StrictMode mounts twice: the others are closed once)
  const exclusive = scope === 'window' && role !== 'alertdialog';
  useLayoutEffect(() => {
    if (!exclusive) return;
    if (!replaced.current) {
      replaced.current = true;
      for (const other of [...openDialogs])
        if (!(before && other.box.current?.contains(before))) other.close.current?.();
    }
    const self: OpenDialog = { box, close };
    openDialogs.add(self);
    return () => void openDialogs.delete(self);
  }, [exclusive, before]);
  useEffect(() => {
    const el = box.current;
    if (el && !el.contains(document.activeElement)) el.focus();  // (no autoFocus control inside: the dialog itself)
  }, []);
  const trap = (event: React.KeyboardEvent) => {
    onKeyDown?.(event);
    // (Escape with the focus inside: this dialog answers, even when another backdrop lies later in the page; a control
    // that used the key itself - a field putting its text back - stops it first)
    if (event.key === 'Escape' && !event.defaultPrevented && onClose) {
      event.preventDefault();
      onClose();
      return;
    }
    if (event.key !== 'Tab' || event.defaultPrevented || !box.current) return;
    const items = [...box.current.querySelectorAll<HTMLElement>(kFocusable)].filter((el) => !el.closest('[hidden]'));
    if (!items.length) {
      event.preventDefault();
      return;
    }
    const first = items[0], last = items[items.length - 1];
    const active = document.activeElement;
    if (event.shiftKey && (active === first || active === box.current)) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && active === last) {
      event.preventDefault();
      first.focus();
    }
  };
  const dialog = (
    <div
      className={cx(kDialogBackdrop, scope === 'panel' && 'ui-dialog-backdrop-panel', backdropClassName)}
      onMouseDown={(e) => closeOnBackdrop && e.target === e.currentTarget && onClose?.()}
    >
      <div ref={box} className={cx('ui-dialog', `ui-dialog-${size}`, className)} role={role} aria-modal="true" aria-labelledby={titleId} tabIndex={-1} onKeyDown={trap} data-mcp={mcp}>
        <div id={titleId} className="ui-dialog-title">{title}</div>
        {children}
        {footer && <div className="ui-dialog-footer">{footer}</div>}
      </div>
    </div>
  );
  return scope === 'window' ? createPortal(dialog, document.body) : dialog;
}
