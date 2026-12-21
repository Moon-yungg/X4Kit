// What an empty list or editor is for, in one sentence, and the one action that helps (docs/UI_DESIGN.md
// "Onboarding": empty states teach). ErrorState is the same place when the read failed: what went wrong and Retry,
// so a failed read never looks like "still loading" (a Skeleton forever) or like "there is nothing".
import type { ReactNode } from 'react';
import { glyph, Glyph } from '../icons';
import { t, useCatalog } from '../services/i18n';
import { Button } from './Button';
import { cx } from './cx';

export function EmptyState({ icon, title, text, action, className, children, role = 'status' }: {
  icon?: number;  // a Glyph code point
  title: string;
  text?: string;
  action?: { label: string; onClick: () => void; icon?: number };
  className?: string;
  children?: ReactNode;
  role?: 'status' | 'alert';
}) {
  return (
    <div className={cx('ui-empty', className)} role={role}>
      {icon !== undefined && (
        <span className="ui-glyph ui-empty-icon" aria-hidden="true">
          {glyph(icon)}
        </span>
      )}
      <div className="ui-empty-title">{title}</div>
      {text && <div className="ui-empty-text">{text}</div>}
      {action && (
        <Button variant="primary" icon={action.icon} onClick={action.onClick}>
          {action.label}
        </Button>
      )}
      {children}
    </div>
  );
}

// a failed read: the title says what could not be read, the text is the (translated) reason
export function ErrorState({ title, error, onRetry, className }: { title: string; error: string; onRetry?: () => void; className?: string }) {
  useCatalog();
  return (
    <EmptyState
      icon={Glyph.Error}
      title={title}
      text={error}
      role="alert"
      className={cx('ui-empty-error', className)}
      action={onRetry && { label: t('Retry'), icon: Glyph.Refresh, onClick: onRetry }}
    />
  );
}
