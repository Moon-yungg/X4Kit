// Editor-wide state inside a tab (read-only, missing game data, a newer file on disk): a strip with a severity colour,
// one optional action and an optional dismiss button.
import type { ReactNode } from 'react';
import { t, useCatalog } from '../services/i18n';
import { Glyph } from '../icons';
import { Button, IconButton } from './Button';
import { cx } from './cx';

export type Severity = 'info' | 'success' | 'warning' | 'danger';

export function Banner({ severity = 'info', children, action, onDismiss, className }: {
  severity?: Severity;
  children: ReactNode;
  action?: { label: string; onClick: () => void };
  onDismiss?: () => void;
  className?: string;
}) {
  useCatalog();
  return (
    <div className={cx('ui-banner', `ui-banner-${severity}`, className)} role={severity === 'danger' || severity === 'warning' ? 'alert' : 'status'}>
      <div className="ui-banner-text">{children}</div>
      {action && <Button onClick={action.onClick}>{action.label}</Button>}
      {onDismiss && <IconButton icon={Glyph.Cancel} label={t('Dismiss')} onClick={onDismiss} />}
    </div>
  );
}
