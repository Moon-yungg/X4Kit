import { describe, expect, it } from "vitest";
import { missionEntries, sameText, shownCues, valuesOf, type Mission, type MissionCue, type MissionValue } from "./model";

const text = (key: string, label: string, ref: string, display: string): MissionValue => ({ key, label, type: "text", text: ref, display });
const cue = (name: string, depth: number, steps: MissionCue["steps"], technical = false): MissionCue => ({ name, title: name, depth, technical, triggers: [], conditions: [], steps });
const mission: Mission = {
  summary: { id: "md/x.xml", name: "X", script: "X", group: "Other", missions: [] },
  variants: [],
  cues: [
    cue("Start", 0, [{ kind: "wait", label: "Waits", technical: true, values: [] }]),
    cue("Offer", 1, [{ kind: "offer", label: "Mission is offered", values: [text("o@name#0", "Name", "{1,2}", "Escort"), { key: "o@reward", label: "Reward", type: "expression", text: "$R" }] }]),
    cue("Accepted", 2, [{ kind: "mission", label: "Mission starts", values: [text("m@name#0", "Name", "readtext.{1}.{2}", "Escort")] }]),
    cue("DebugAid", 1, [{ kind: "message", label: "Notification", values: [text("d@text#0", "Text", "{1,3}", "Test")] }], true),
  ],
};

describe("missions", () => {
  it("know the places of one text, however the script writes it", () => {
    const same = sameText(valuesOf(mission));
    expect(same.get("o@name#0")).toEqual(["o@name#0", "m@name#0"]);
    expect(same.has("d@text#0")).toBe(false);
  });
  it("stand on top once, without computed values", () => {
    expect(missionEntries(mission).map((e) => [e.name?.display, e.values.length])).toEqual([["Escort", 1]]);
  });
  it("show steps without the inner workings, indented by the parents that show", () => {
    const names = (technical: boolean, words: string[] = []) => shownCues(mission, { technical, words }).map((c) => `${c.depth}${c.cue.name}`);
    expect(names(false)).toEqual(["0Offer", "1Accepted"]);
    expect(names(true)).toEqual(["0Start", "1Offer", "2Accepted", "1DebugAid"]);
    expect(names(false, ["escort"])).toEqual(["0Offer", "1Accepted"]);
    expect(names(false, ["accepted"])).toEqual(["0Accepted"]);
  });
});
