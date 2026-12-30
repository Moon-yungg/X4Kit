// The cards of a page as an even grid: the cards of a row start and end together, a later narrow card moves up into a
// gap beside a wide one (entities.css, "dense"), and the last one without a neighbour takes the whole row.
import { useLayoutEffect, useRef, type ReactNode } from "react";
import { JumpBar } from "./JumpBar";

export function Cards({ children }: { children: ReactNode }) {
  const box = useRef<HTMLDivElement>(null);
  // after every render: which cards there are depends on the entity's values, and some are components of their own
  useLayoutEffect(() => {
    const narrow = [...(box.current?.children ?? [])].filter((c) => c.matches(".entity-section:not(.entity-section-wide)"));
    narrow.forEach((c, i) => c.toggleAttribute("data-alone", narrow.length % 2 === 1 && i === narrow.length - 1));
  });
  return <><JumpBar box={box} /><div ref={box} className="entity-sections">{children}</div></>;
}
