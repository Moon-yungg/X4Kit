import { describe, expect, it } from "vitest";
import { addChoice, foreignMods, freeSlot, kindOf, lookOf, lookValue, removePart, swapPart, type Look } from "./parts";

const look: Look = [
  { slot: "head", parts: [{ ref: "a/head_01", weight: 0 }] },
  { slot: "props1", parts: [{ ref: "a/hair_01", weight: 30 }, { ref: "a/hair_02", weight: 10 }, { ref: "none", weight: 20 }] },
];

describe("the parts of an NPC", () => {
  it("survive being a draft", () => expect(lookOf(lookValue(look))).toEqual(look));
  it("are exchanged in place, and one that is there already gets both chances", () => {
    expect(swapPart(look, 1, "a/hair_01", "a/hair_03")[1].parts.map((p) => p.ref)).toEqual(["a/hair_03", "a/hair_02", "none"]);
    expect(swapPart(look, 1, "a/hair_01", "a/hair_02")[1].parts).toEqual([{ ref: "a/hair_02", weight: 40 }, { ref: "none", weight: 20 }]);
    expect(look[1].parts).toHaveLength(3);
  });
  it("get a further choice with the usual chance", () => {
    expect(addChoice(look, 0, "a/head_02")[0].parts).toEqual([{ ref: "a/head_01", weight: 1 }, { ref: "a/head_02", weight: 1 }]);
    expect(addChoice(look, 1, "a/hair_03")[1].parts[3]).toEqual({ ref: "a/hair_03", weight: 20 });
  });
  it("leave no empty slot behind", () => {
    const bald = removePart(removePart(look, 1, "a/hair_01"), 1, "a/hair_02");
    expect(bald.map((s) => s.slot)).toEqual(["head"]);
    expect(removePart(removePart(look, 1, "none"), 1, "a/hair_01")[1].parts).toEqual([{ ref: "a/hair_02", weight: 0 }]);
  });
  it("find a free slot, a kind and the mods they need", () => {
    expect(freeSlot(look, "props1")).toBe("props");
    expect(freeSlot(look, "props3")).toBe("props3");
    expect(kindOf("props4", "x/Ter_m_beard_full_grey")).toBe("beard");
    expect(foreignMods([{ slot: "torso", parts: [{ ref: "extensions/ego_dlc_boron/x", weight: 0 }, { ref: "extensions/other/x", weight: 0 }] }], "mine")).toEqual(["other"]);
  });
});
