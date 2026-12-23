import { describe, expect, it } from "vitest";
import { freeColour, namedColour, ownColour } from "./colour";

describe("a faction's colour", () => {
  it("is written in place or by name, never both", () => {
    const free = freeColour("#0055ff");
    expect([free.color.text, free.color_r.text, free.color_g.text, free.color_b.text]).toEqual(["", "0", "85", "255"]);
    expect(ownColour((k) => free[k])).toBe("#0055ff");
    const named = namedColour("faction_argon", "Argon");
    expect(named.color.text).toBe("faction_argon");
    expect(ownColour((k) => named[k])).toBeNull();
  });
  it("reads what a mod wrote loosely", () => {
    const mod: Record<string, { text: string; present: boolean }> = { color_r: { text: "300", present: true }, color_b: { text: "x", present: true } };
    expect(ownColour((k) => mod[k])).toBe("#ff0000");
  });
});
