// The game's text markup: ESC "#AARRGGBB#" colours what follows (the Star Wars mod writes its names so), ESC "X" ends
// it, ESC "[icon]" stands for an icon and ESC with one letter sets a style. Shown as colour; every code left out of
// plain text (lists, search, tabs).
import type { ReactNode } from "react";

const kEsc = "\u001b";
// one code: a colour, an icon name in brackets, or one letter
const kCode = /\u001b(?:#([0-9a-fA-F]{6,8})#|\[[^\]]*\]|[A-Za-z])/g;

export const hasGameMarkup = (s: string | undefined) => !!s && s.includes(kEsc);

export function plainText(s: string): string {
  return s.includes(kEsc) ? s.replace(kCode, "").replaceAll(kEsc, "") : s;
}

// "AARRGGBB" (the game's order) or "RRGGBB" as CSS
function cssColour(hex: string): string {
  if (hex.length === 6) return `#${hex}`;
  return `#${hex.slice(2)}${hex.slice(0, 2)}`;
}

export function GameText({ text }: { text: string }) {
  if (!text.includes(kEsc)) return <>{text}</>;
  const parts: ReactNode[] = [];
  let colour: string | null = null;
  let at = 0;
  const flush = (end: number) => {
    const run = text.slice(at, end).replaceAll(kEsc, "");
    if (run) parts.push(colour ? <span key={parts.length} style={{ color: colour }}>{run}</span> : run);
  };
  for (const m of text.matchAll(kCode)) {
    flush(m.index);
    at = m.index + m[0].length;
    if (m[1]) colour = cssColour(m[1]);
    else if (m[0] === `${kEsc}X`) colour = null;
  }
  flush(text.length);
  return <>{parts}</>;
}
