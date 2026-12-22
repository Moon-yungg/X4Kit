import { describe, expect, it } from "vitest";
import { hasGameMarkup, plainText } from "./GameText";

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
