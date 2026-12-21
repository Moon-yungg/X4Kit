// A list (or tree) on the left and the chosen entry's detail on the right, split by a draggable divider (Sash); the
// keyboard moves the divider too (arrow keys, 16 px a step). The width is the caller's to keep (onListWidth).
import { useState, type ReactNode } from 'react';
import { cx } from './cx';
import { Sash } from './Sash';

export function ListDetail({ list, detail, listWidth, onListWidth, minList = 160, maxList = 640, className }: {
  list: ReactNode;
  detail: ReactNode;
  listWidth?: number;  // initial / controlled width of the list in px
  onListWidth?: (width: number) => void;  // after a drag or key step
  minList?: number;
  maxList?: number;
  className?: string;
}) {
  const [own, setOwn] = useState(listWidth ?? 280);
  const width = listWidth ?? own;
  const set = (w: number) => {
    setOwn(w);
    onListWidth?.(w);
  };
  return (
    <div className={cx('ui-list-detail', className)} style={{ gridTemplateColumns: `${width}px auto 1fr` }}>
      <div className="ui-list-detail-list">{list}</div>
      <Sash value={width} onChange={set} min={minList} max={maxList} />
      <div className="ui-list-detail-detail">{detail}</div>
    </div>
  );
}
