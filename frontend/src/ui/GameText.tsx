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

// `marked` after its plain text was edited into `next`: what stayed keeps its codes, new letters take the colour around them.
// Codes typed out ("\\033#...") are the writer's own: the text is taken as it is
export function editMarked(marked: string, next: string): string {
  if (!hasGameMarkup(marked) || next.includes("\\033")) return next;
  const plain = plainText(marked);
  if (next === plain) return marked;
  if (!next.trim()) return next;
  let head = 0, tail = 0;
  while (head < plain.length && head < next.length && plain[head] === next[head]) head++;
  while (tail < plain.length - head && tail < next.length - head && plain[plain.length - 1 - tail] === next[next.length - 1 - tail]) tail++;
  // letter by letter, codes in between: the new part goes in where the first replaced letter stood
  let out = "", at = 0, put = false;
  const insert = () => {
    if (!put) out += next.slice(head, next.length - tail);
    put = true;
  };
  for (const piece of marked.split(/(\u001b(?:#[0-9a-fA-F]{6,8}#|\[[^\]]*\]|[A-Za-z]))/)) {
    if (piece.startsWith(kEsc) && plainText(piece) === "") {
      // (behind the last letter the new part still belongs to its colour)
      if (at === head && head > 0) insert();
      out += piece;
      continue;
    }
    for (const c of piece.replaceAll(kEsc, "")) {
      const from = at;
      at += c.length;
      if (from >= head) insert();
      if (from < head || from >= plain.length - tail) out += c;
    }
  }
  insert();
  return out;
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
