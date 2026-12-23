import { describe, expect, it } from "vitest";
import { fromHex, idFor, newRow, toHex } from "./model";

describe("interface model", () => {
  it("makes ids the host takes", () => {
    expect(idFor("Schwarzer Markt!", [])).toBe("schwarzer_markt");
    expect(idFor("Gr\u00F6\u00DFe", [])).toBe("groesse");
    expect(idFor("123", [])).toBe("menu");
    expect(idFor("Menu", ["menu", "menu_2"])).toBe("menu_3");
    for (const title of ["_x_", "\u6F22\u5B57", "A".repeat(90), "9 lives"]) expect(idFor(title, [])).toMatch(/^[a-z][a-z0-9_]{0,39}$/);
  });
  it("gives a row an id no other had", () => {
    expect(newRow([{ id: "r2", type: "text" }, { id: "r7", type: "space" }], "button").id).toBe("r8");
  });
  it("turns colours to hex and back", () => {
    expect(toHex({ r: 1, g: 171, b: 255 })).toBe("#01abff");
    expect(fromHex("#01abff")).toEqual({ r: 1, g: 171, b: 255 });
  });
});
