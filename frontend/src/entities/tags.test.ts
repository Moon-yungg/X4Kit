import { describe, expect, it } from "vitest";
import { joinTags, splitTags } from "./tags";

describe("tag lists", () => {
  it("read both notations", () => {
    expect(splitTags("container  economy")).toEqual(["container", "economy"]);
    expect(splitTags("[military, carrier]")).toEqual(["military", "carrier"]);
    expect(splitTags("[split,freesplit]")).toEqual(["split", "freesplit"]);
    expect(splitTags("")).toEqual([]);
  });
  it("write the notation of the file", () => {
    expect(joinTags(["a", "b"])).toBe("a b");
    expect(joinTags(["a", "b"], true)).toBe("[a, b]");
    expect(joinTags(["a"], true)).toBe("a");  // jobs.xml writes a single tag plain
    expect(joinTags([], true)).toBe("");
  });
});
