// A block below the 3D view that starts folded, with how many are in it; which ones are open is kept, for all ships
import type { ReactNode } from "react";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { groupHeading } from "../ui/groupHeading";

export const useFold = (key: string) => useViewState<boolean>("fold." + key, false);

export function FoldHead({ id, title, count, changed, open, onOpen, help, children }: { id: string; title: string; count: number; changed: boolean; open: boolean; onOpen: (open: boolean) => void; help?: string; children?: ReactNode }) {
  return (
    <div className="mounts-head" data-fold={id}>
      <div className="fold-title" {...groupHeading(open, () => onOpen(!open))}>
        <span className="ui-glyph" aria-hidden="true">{glyph(open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
        <span className={changed ? "motion-changed" : undefined}>{title}</span>
        <span className="form-note">{count}</span>
        {open && help && <span className="ui-glyph fold-help" role="img" aria-label={help} title={help}>{glyph(Glyph.Help)}</span>}
      </div>
      {open && children}
    </div>
  );
}
