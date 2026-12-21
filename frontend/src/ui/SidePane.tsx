// A side pane beside a view (an entity's side panel, a model's info, a map's places) with a Sash on its inner edge:
// dragged or moved with the arrow keys, its width kept across restarts once the drag ends (viewState usePaneWidth,
// "pane.<stateKey>"). `side` says where the pane lies; the sash draws the dividing line, so the pane's CSS has no border
// on that edge. Renders the sash and the pane as siblings: the parent stays the flex row it was.
import type { ReactNode } from 'react';
import { usePaneWidth } from '../services/viewState';
import { Sash } from './Sash';

export function SidePane({ stateKey, fallback, min, max, side = 'right', className, as: Tag = 'div', children }: {
  stateKey: string;
  fallback: number;  // the width before the first drag, in px (the old fixed width)
  min: number;
  max: number;
  side?: 'left' | 'right';
  className?: string;
  as?: 'div' | 'aside';
  children: ReactNode;
}) {
  const { width, sash } = usePaneWidth(stateKey, fallback, min, max, side);
  const pane = (
    <Tag className={className} style={{ width, flexBasis: width, flexShrink: 0 }}>
      {children}
    </Tag>
  );
  const handle = <Sash {...sash} />;
  return side === 'right' ? (
    <>
      {handle}
      {pane}
    </>
  ) : (
    <>
      {pane}
      {handle}
    </>
  );
}
