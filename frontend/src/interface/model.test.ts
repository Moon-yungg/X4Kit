import { describe, expect, it } from "vitest";
import { boxOf, hudRect, newPart, resized, shift, snap } from "./panels";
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

describe("a game screen to place things on", () => {
  const rect = { x: 100, y: 100, w: 50, h: 20 };
  it("lets a part snap to the edges and middles of others, and to the middle of the screen", () => {
    expect(snap(rect, 3, 40, [{ x: 104, y: 400, w: 10, h: 10 }], 1920)).toEqual({ dx: 4, dy: 40, guides: { x: 104, y: undefined } });
    expect(snap(rect, 832, 0, [], 1920).dx).toBe(835);
    expect(snap(rect, 200, 0, [], 1920)).toEqual({ dx: 200, dy: 0, guides: { x: undefined, y: undefined } });
  });
  it("resizes from each side and never to nothing", () => {
    expect(resized(rect, "nw", 10, -5)).toEqual({ x: 110, y: 95, w: 40, h: 25 });
    expect(resized(rect, "w", 500, 0)).toEqual({ x: 148, y: 100, w: 2, h: 20 });
    expect(resized(rect, "se", 5, 5)).toEqual({ x: 100, y: 100, w: 55, h: 25 });
  });
  it("keeps a side's distance on other screens", () => {
    expect([shift("left", 2580), shift("centre", 2580), shift("right", 2580)]).toEqual([0, 330, 660]);
  });
  it("scales a display around its middle, as the game's script does", () => {
    const place = { id: "ticker", label: "", x: 100, y: 800, w: 400, h: 200, middle: 980 };
    expect(hudRect(place)).toEqual({ x: 100, y: 800, w: 400, h: 200 });
    expect(hudRect(place, { id: "ticker", x: 10, y: -5, scale: 0.5 })).toEqual({ x: 210, y: 885, w: 200, h: 100 });
  });
  it("gives a new part an id of its own and a place on the screen", () => {
    const first = newPart([], "box"), next = newPart([first], "text");
    expect(next.id).not.toBe(first.id);
    expect(boxOf(next).y).toBeGreaterThanOrEqual(first.y + first.h);
  });
});
