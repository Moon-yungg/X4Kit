// The names of a long page's cards under its head, staying in sight: a click goes there, the one being read is marked.
// Read from the cards themselves: which there are depends on the entity's values, and some come later (3D view, "Used by")
import { useEffect, useRef, useState, type RefObject } from "react";
import { t } from "../i18n";
import { cx } from "../ui";

const cardsOf = (box: HTMLElement) => [...box.children].filter((c): c is HTMLElement => c instanceof HTMLElement && c.offsetHeight > 0 && !!c.querySelector(".section-title"));
const kGap = 8;

// the card at the top of what is seen; at the page's end the last one, which cannot get up there
export function readNow(tops: readonly number[], from: number, atEnd: boolean): number {
  if (atEnd) return tops.length - 1;
  let now = 0;
  tops.forEach((top, i) => { if (top <= from && top > tops[now]) now = i; });
  return now;
}

export function JumpBar({ box }: { box: RefObject<HTMLDivElement | null> }) {
  const bar = useRef<HTMLElement>(null);
  const [names, setNames] = useState<string[]>([]);
  const [now, setNow] = useState(0);
  const chosen = useRef<number | null>(null);  // of two cards side by side the one that was clicked, until the page is scrolled
  useEffect(() => {
    const cards = box.current, page = cards?.closest<HTMLElement>(".entity-scroll");
    if (!cards || !page) return;
    let frame = 0;
    const look = () => {
      frame = 0;
      if (!page.clientHeight) return;  // (a tab behind another)
      const all = cardsOf(cards);
      const long = all.length > 3 && cards.offsetHeight > page.clientHeight * 1.3;
      const next = long ? all.map((c) => c.querySelector(".section-title")!.textContent ?? "") : [];
      setNames((old) => (old.length === next.length && old.every((n, i) => n === next[i]) ? old : next));
      const from = page.getBoundingClientRect().top + (bar.current?.offsetHeight ?? 0) + kGap * 2;
      const atEnd = page.scrollTop > 0 && page.scrollTop + page.clientHeight >= page.scrollHeight - 2;
      setNow(chosen.current ?? readNow(all.map((c) => c.getBoundingClientRect().top), from, atEnd));
    };
    const soon = () => { frame ||= requestAnimationFrame(look); };
    const byHand = () => { chosen.current = null; };
    const sizes = new ResizeObserver(soon), content = new MutationObserver(soon);
    sizes.observe(cards), sizes.observe(page);
    content.observe(cards, { childList: true });
    page.addEventListener("scroll", soon, { passive: true });
    const hands = ["wheel", "pointerdown", "keydown"] as const;
    for (const h of hands) page.addEventListener(h, byHand, { passive: true });
    soon();
    return () => {
      cancelAnimationFrame(frame);
      sizes.disconnect(), content.disconnect();
      page.removeEventListener("scroll", soon);
      for (const h of hands) page.removeEventListener(h, byHand);
    };
  }, [box]);
  const go = (i: number) => {
    const page = box.current?.closest(".entity-scroll"), card = box.current && cardsOf(box.current)[i];
    if (!page || !card) return;
    chosen.current = i;
    setNow(i);
    page.scrollTo({ top: page.scrollTop + card.getBoundingClientRect().top - page.getBoundingClientRect().top - (bar.current?.offsetHeight ?? 0) - kGap });
  };
  if (!names.length) return null;
  return (
    <nav ref={bar} className="jump-bar" aria-label={t("Go to")}>
      {names.map((n, i) => <button key={i} type="button" className={cx("jump-to", i === now && "jump-here")} aria-current={i === now || undefined} onClick={() => go(i)}>{n}</button>)}
    </nav>
  );
}
