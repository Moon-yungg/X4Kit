// A titled part of a form page (docs/UI_DESIGN.md "Panel structure"): a softly raised card with its heading, an
// optional sentence under it, then its rows. For pages of several independent parts; where the content already is cards
// (objectives, steps, list rows), a flat `section-title` heading separates the parts instead, so cards never nest.
import type { ReactNode } from 'react';
import { cx } from './cx';

export function Section({ title, hint, actions, children, className }: { title: ReactNode; hint?: ReactNode; actions?: ReactNode; children?: ReactNode; className?: string }) {
  return (
    <section className={cx('ui-section', className)}>
      <div className="ui-section-head">
        <div className="section-title">{title}</div>
        {actions}
      </div>
      {hint && <div className="hint">{hint}</div>}
      {children}
    </section>
  );
}
