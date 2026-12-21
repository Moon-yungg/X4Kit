import { describe, expect, it } from "vitest";
import { draftOf, isDirty, setField, setFields, undo } from "./drafts";
import { textValue, twinsLeft } from "./model";

describe("fields that follow another one", () => {
  const values: Record<string, string> = { faction: "teladi", ship_faction: "argon", ship_owner: "argon", location_faction: "split" };
  it("are those that still hold the old value", () => {
    expect(twinsLeft(["ship_faction", "ship_owner", "location_faction"], "argon", "teladi", (k) => values[k])).toEqual(["ship_faction", "ship_owner"]);
    expect(twinsLeft(["ship_faction"], "argon", "argon", (k) => values[k])).toEqual([]);
  });
  it("are one undo step with it", () => {
    const doc = "entity:job:x", argon = textValue("argon"), teladi = textValue("teladi");
    setField(doc, "faction", teladi, argon);
    setFields(doc, [{ key: "ship_faction", value: teladi, saved: argon }, { key: "ship_owner", value: teladi, saved: argon }], true);
    expect(Object.keys(draftOf(doc).changes)).toHaveLength(3);
    undo(doc);
    expect(isDirty(doc)).toBe(false);
  });
});
