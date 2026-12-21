// Tabs inside an editor (sub-pages of a document, not the dock's tabs): role tablist, arrow keys / Home / End move
// and select (the WAI-ARIA automatic activation), the selected one is underlined in the accent colour.
import { useRef, type ReactNode } from 'react';
import { glyph } from '../icons';
import { cx } from './cx';

export interface TabItem {
  id: string;
  label: string;
  icon?: number;  // a Glyph code point
  disabled?: boolean;
  dirty?: boolean;  // "*" after the label (unsaved)
  title?: string;
}

export function Tabs({ tabs, active, onChange, label, className, end }: { tabs: TabItem[]; active: string; onChange: (id: string) => void; label: string; className?: string; end?: ReactNode }) {
  const list = useRef<HTMLDivElement>(null);
  const keys = (e: React.KeyboardEvent) => {
    const usable = tabs.filter((tab) => !tab.disabled);
    const at = usable.findIndex((tab) => tab.id === active);
    let next = -1;
    if (e.key === 'ArrowRight') next = (at + 1) % usable.length;
    else if (e.key === 'ArrowLeft') next = (at - 1 + usable.length) % usable.length;
    else if (e.key === 'Home') next = 0;
    else if (e.key === 'End') next = usable.length - 1;
    if (next < 0 || !usable[next]) return;
    e.preventDefault();
    onChange(usable[next].id);
    list.current?.querySelector<HTMLElement>(`[data-tab="${CSS.escape(usable[next].id)}"]`)?.focus();
  };
  return (
    <div className={cx('ui-tabs', className)}>
      <div ref={list} className="ui-tabs-list" role="tablist" aria-label={label} onKeyDown={keys}>
        {tabs.map((tab) => {
          const on = tab.id === active;
          return (
            <button
              key={tab.id}
              type="button"
              role="tab"
              data-tab={tab.id}
              aria-selected={on}
              tabIndex={on ? 0 : -1}
              disabled={tab.disabled}
              title={tab.title}
              className={cx('ui-tab', on && 'ui-selected')}
              onClick={() => onChange(tab.id)}
            >
              {tab.icon !== undefined && <span className="ui-glyph" aria-hidden="true">{glyph(tab.icon)}</span>}
              {tab.label}
              {tab.dirty && ' *'}
            </button>
          );
        })}
      </div>
      {end && <div className="ui-tabs-end">{end}</div>}
    </div>
  );
}
