import { describe, expect, it } from "vitest";
import { editMarked, hasGameMarkup, plainText } from "./GameText";

describe("game text markup", () => {
  it("leaves the codes out of plain text", () => {
    // as the Star Wars mod names its weapons: a colour, the name, the end, a coloured letter
    const name = "\u001b#989db6ec#IX-4 Laserkanone\u001bX \u001b#FFFF0000#R\u001bX";
    expect(hasGameMarkup(name)).toBe(true);
    expect(plainText(name)).toBe("IX-4 Laserkanone R");
    expect(plainText("\u001bU[XXL]\u001bX")).toBe("[XXL]");
    expect(plainText("a \u001b[menu_recommended] b")).toBe("a  b");
    expect(plainText("Fleisch")).toBe("Fleisch");
  });
});

describe("editing a coloured name", () => {
  const c = "\u001b#989db6ec#", r = "\u001b#FFFF0000#", x = "\u001bX", name = `${c}IX-4 Cannon${x} ${r}R${x}`;
  it("keeps the colours of what stayed", () => {
    expect(editMarked(name, "IX-4 Cannon R")).toBe(name);
    expect(editMarked(name, "IX-5 Cannon R")).toBe(`${c}IX-5 Cannon${x} ${r}R${x}`);
    expect(editMarked(name, "My IX-4 Cannon R")).toBe(`${c}My IX-4 Cannon${x} ${r}R${x}`);
    expect(editMarked(name, "IX-4 Cannons R")).toBe(`${c}IX-4 Cannons${x} ${r}R${x}`);
    expect(editMarked(name, "IX-4 Cannon Red")).toBe(`${c}IX-4 Cannon${x} ${r}Red${x}`);
  });
  it("always reads as it was typed", () => {
    for (const next of ["Something else", "R", "IX-4", " R", "IX-4 Cannon R R", "\u00c4 \ud83d\ude80"]) expect(plainText(editMarked(name, next))).toBe(next);
  });
  it("leaves plain names and codes typed out alone", () => {
    expect(editMarked("a", "b")).toBe("b");
    expect(editMarked(name, "\\033#FF00FF00#x")).toBe("\\033#FF00FF00#x");
  });
});
