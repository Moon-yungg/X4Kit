// Placeholder rows while a list reads (instead of "Reading..."): the list keeps its shape, the reader hears "Loading".
import { t, useCatalog } from '../services/i18n';
import { cx } from './cx';

// (widths vary a little so the rows read as text, not as a table of bars)
const kWidths = [72, 58, 86, 64, 78, 52, 90, 68];

export function Skeleton({ rows = 6, className }: { rows?: number; className?: string }) {
  useCatalog();
  return (
    <div className={cx('ui-skeleton', className)} role="status" aria-label={t('Loading')} aria-busy="true">
      {Array.from({ length: rows }, (_, i) => (
        <div key={i} className="ui-skeleton-row">
          <span className="ui-skeleton-bar" style={{ width: `${kWidths[i % kWidths.length]}%` }} />
        </div>
      ))}
    </div>
  );
}
