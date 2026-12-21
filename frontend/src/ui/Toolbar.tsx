// A row of actions over a list or document (role toolbar): icon buttons, fields, a spacer to push the rest right, a
// separator between groups, and a dim status text.
import type { ReactNode } from 'react';
import { cx } from './cx';

export function Toolbar({ label, children, className }: { label: string; children: ReactNode; className?: string }) {
  return (
    <div className={cx('ui-toolbar', className)} role="toolbar" aria-label={label}>
      {children}
    </div>
  );
}

export const ToolbarSpacer = () => <span className="ui-toolbar-spacer" />;
export const ToolbarSeparator = () => <span className="ui-toolbar-separator" role="separator" aria-orientation="vertical" />;
export const ToolbarText = ({ children }: { children: ReactNode }) => <span className="ui-toolbar-text">{children}</span>;
