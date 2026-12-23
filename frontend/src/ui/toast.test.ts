import { expect, test } from "vitest";
import { visibleToasts, type ToastItem } from "./Toast";

const item = (id: number, duration: number) => ({ id, message: String(id), duration }) as ToastItem;

test("errors that stay do not hold back a passing word such as Saved", () => {
  const shown = visibleToasts([item(1, 0), item(2, 0), item(3, 0), item(4, 5000), item(5, 5000)]).map((t) => t.id);
  expect(shown).toEqual([1, 2, 3, 4]);
});
