import { describe, expect, it } from "vitest";
import { answerOf, bonusAt, chances, dragged, toneOf } from "./outcomes";

const trade = [answerOf("20", "80"), answerOf("60", "guaranteed"), answerOf("20", "80")];
const percent = (parts: number[]) => parts.map((p) => Math.round(p * 100));

it("shares the outcome as the game draws it", () => {
  expect(percent(chances(trade, -1))).toEqual([20, 60, 20]);
  expect(percent(chances(trade, 0))).toEqual([56, 33, 11]);  // 100 of 180
  expect(percent(chances(trade, 1))).toEqual([0, 100, 0]);
  expect(percent(chances(trade, 0, 2.5))).toEqual([73, 20, 7]);  // 220 of 300
  expect(percent(chances([answerOf("1", "0"), answerOf("1", "0")], -1))).toEqual([50, 50]);  // no need for 100
});
it("knows what the game takes where nothing is written, and an event that cannot end", () => {
  expect(percent(chances([answerOf("", ""), answerOf("80", "")], 0))).toEqual([60, 40]);  // 120 of 200
  expect(chances([answerOf("0", "0"), answerOf("-5", "0")], -1)).toEqual([0, 0]);
});
it("colours an answer by its meaning", () => {
  expect(["a_cooperation", "a_statusquo", "a_escalation", "mine"].map(toneOf)).toEqual([1, 0, 2, 3]);
});

describe("dragging a border between two answers", () => {
  it("moves weight between the two and keeps the sum", () => {
    expect(dragged([30, 50, 20], 0, 0.4)).toEqual([40, 40, 20]);
    expect(dragged([30, 50, 20], 1, 0.35)).toEqual([30, 5, 65]);
    expect(dragged([1, 2, 0], 0, 0.6)).toEqual([2, 1, 0]);  // whole numbers only
  });
  it("stops at the next border", () => {
    expect(dragged([30, 50, 20], 0, 1)).toEqual([80, 0, 20]);
    expect(dragged([30, 50, 20], 1, -3)).toEqual([30, 0, 70]);
  });
  it("gets an answer without weight back, whichever border is taken", () => {
    for (const cut of [0, 1]) {
      expect(dragged([50, 0, 50], cut, 0.6)).toEqual([50, 10, 40]);
      expect(dragged([50, 0, 50], cut, 0.4)).toEqual([40, 10, 50]);
    }
  });
});

describe("dragging the bar of a supported answer", () => {
  const of = (...weights: number[]) => weights.map((w) => answerOf(String(w), "0"));
  const share = (answers: ReturnType<typeof of>, mine: number, bonus: number, rank = 1) => chances(answers.map((a, i) => (i === mine ? { ...a, bonus } : a)), mine, rank);
  it("finds the bonus for the place, whichever border", () => {
    expect(bonusAt(of(70, 30), 1, "left", 0.2)).toBe(250);  // 280 of 350
    expect(bonusAt(of(70, 30), 0, "right", 0.8)).toBe(50);  // 120 of 150
    const three = of(20, 60, 20);
    for (const side of ["left", "right"] as const) {
      const place = side === "left" ? 0.1 : 0.9;  // the middle one takes 80 %
      expect(bonusAt(three, 1, side, place)).toBe(100);
    }
    expect(share(three, 1, 100)[1]).toBeCloseTo(0.8, 6);
  });
  it("counts the rank in", () => {
    const bonus = bonusAt(of(70, 30), 1, "left", 0.2, 2.5) as number;
    expect(bonus).toBe(100);
    expect(share(of(70, 30), 1, bonus, 2.5)[1]).toBeCloseTo(0.8, 6);
  });
  it("ends at the share without support, and at certain", () => {
    expect(bonusAt(of(70, 30), 1, "left", 0.95)).toBe(0);
    expect(bonusAt(of(70, 30), 1, "left", 7)).toBe(0);
    expect(bonusAt(of(70, 30), 1, "left", 0)).toBe("guaranteed");
    expect(bonusAt(of(70, 30), 0, "right", 1.4)).toBe("guaranteed");
  });
  it("has no border where nothing stands beside it", () => {
    expect(bonusAt(of(70, 30), 0, "left", 0.5)).toBeNull();
    expect(bonusAt(of(0, 30), 1, "left", 0.5)).toBeNull();
    expect(bonusAt(of(70, 30), 1, "left", 0.5, 0)).toBeNull();
  });
});
