import { expect, test } from "vitest";
import { forgotten, stepped, visited, type TabHistory } from "./tabHistory";

const been = (...ids: string[]) => ids.reduce(visited, { list: [], at: -1 } as TabHistory);

test("back and forward as in a browser", () => {
  const h = been("a", "b", "b", "c");
  expect(h).toEqual({ list: ["a", "b", "c"], at: 2 });
  const back = stepped(h, -1)!;
  expect(back.list[back.at]).toBe("b");
  expect(visited(back, "b")).toEqual(back);  // (the tab that comes to the front by going back is no new step)
  expect(stepped(back, 1)!.at).toBe(2);
  expect(visited(back, "d")).toEqual({ list: ["a", "b", "d"], at: 2 });
  expect(stepped(h, 1)).toBeNull();
  expect(stepped(been("a"), -1)).toBeNull();
});

test("a closed tab is left out", () => {
  expect(forgotten(been("a", "b", "a", "c"), "b")).toEqual({ list: ["a", "c"], at: 1 });
  expect(forgotten(been("a", "b"), "b")).toEqual({ list: ["a"], at: 0 });
  expect(forgotten(been("a"), "a")).toEqual({ list: [], at: -1 });
});
