import { describe, expect, it } from "vitest";
import { CARD_H, CARD_W, GAP_X, layOut, reach, type Item } from "./tree";

const item = (id: string, needs: string[] = [], place: number | null = 100): Item => ({ id, name: id, needs, place });
const column = (x: number) => x / (CARD_W + GAP_X);

describe("the research tree", () => {
  it("stands each research right of all it needs", () => {
    const l = layOut([item("c", ["a", "b"]), item("b", ["a"]), item("a"), item("lone")]);
    expect(["a", "b", "c"].map((id) => column(l.cards.get(id)!.x))).toEqual([0, 1, 2]);
    expect(l.alone).toEqual(["lone"]);
    expect(l.cards.has("lone")).toBe(false);
    expect(l.edges.map((e) => `${e.from}>${e.to}`).sort()).toEqual(["a>b", "a>c", "b>c"]);
  });
  it("never lets two cards overlap", () => {
    const l = layOut([item("a"), item("b"), item("c"), item("d", ["a", "b", "c"]), item("e", ["a", "b", "c"]), item("f", ["d", "e", "a"])]);
    const cards = [...l.cards.values()];
    cards.forEach((p, i) => cards.slice(i + 1).forEach((q) => expect(p.x !== q.x || Math.abs(p.y - q.y) >= CARD_H).toBe(true)));
    expect(Math.min(...cards.map((c) => c.y))).toBeGreaterThanOrEqual(0);
    expect(Math.max(...cards.map((c) => c.y + CARD_H))).toBeLessThanOrEqual(l.height);
  });
  it("orders blocks as the game's menu, what has no place last", () => {
    const l = layOut([item("x"), item("x2", ["x"], null), item("n", [], null), item("n2", ["n"], null), item("early", [], 5), item("early2", ["early"], 5)]);
    const y = (id: string) => l.cards.get(id)!.y;
    expect(y("early")).toBeLessThan(y("x"));
    expect(y("x")).toBeLessThan(y("n"));
  });
  it("survives a loop and what is not there", () => {
    const l = layOut([item("a", ["b"]), item("b", ["a"]), item("self", ["self"]), item("c", ["gone"])]);
    expect(l.cards.size).toBe(3);
    expect(l.edges.filter((e) => e.loop).length).toBe(2);
    expect(l.alone).toEqual(["c"]);
    expect(layOut([])).toMatchObject({ width: 0, height: 0 });
  });
  it("finds everything on the way", () => {
    const needs: Record<string, string[]> = { d: ["c"], c: ["b", "a"], b: ["a"], a: ["d"] };
    expect([...reach("d", (id) => needs[id] ?? [])].sort()).toEqual(["a", "b", "c"]);
  });
});
