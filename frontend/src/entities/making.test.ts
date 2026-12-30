import { expect, test } from "vitest";
import { beginMaking, currentMaking, dropMaking, enteredMaking, madeNew, makeAt } from "./making";

test("only what is made where it is waited for is entered", () => {
  madeNew("ship", "nobody_waits", "d");
  expect(currentMaking()).toBeNull();
  beginMaking("ship", "entity:gamestart:mine", "Mine", "Ship");
  makeAt("newship:new");
  madeNew("ship", "copy", "entity:ship:copy");  // duplicated elsewhere meanwhile
  madeNew("weapon", "gun", "entity:weapon:gun", "newship:new");
  expect(currentMaking()?.made).toBe("");
  madeNew("ship", "own", "entity:ship:own", "newship:new");
  expect(currentMaking()).toMatchObject({ made: "own", at: "entity:ship:own", entered: false });
  madeNew("ship", "second", "entity:ship:second", "entity:ship:own");
  enteredMaking();
  expect(currentMaking()).toMatchObject({ made: "own", entered: true });
  dropMaking();
  expect(currentMaking()).toBeNull();
});
