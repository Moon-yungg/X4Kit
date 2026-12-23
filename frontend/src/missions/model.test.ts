import { describe, expect, it } from "vitest";
import { courseRuns, missionEntries, objectivesOf, sameText, settingsOf, shownCues, valuesOf, type Mission, type MissionCue, type MissionValue } from "./model";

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
  it("offer each setting once, payments apart, and say when the game works one out", () => {
    const size: MissionValue = { key: "p@min", label: "Size", type: "number", text: "100", unit: "m" };
    const paid: MissionValue = { key: "r@money", label: "Money", type: "number", text: "5000", unit: "Cr" };
    const m: Mission = { ...mission, cues: [...mission.cues,
      cue("Plot", 1, [{ kind: "create", label: "Plot", values: [size] }, { kind: "create", label: "Plot", values: [size] }]),
      cue("Offered", 1, [{ kind: "offer", label: "Mission is offered", values: [{ ...paid, key: "o@money", label: "Reward" }] }]),
      cue("Pay", 1, [{ kind: "reward", label: "Reward", values: [paid] }]),
      cue("Goal", 1, [{ kind: "objective", label: "Objective", values: [text("g#0", "Text", "{1,4}", "Build"), text("g#1", "Text", "{1,4}", "Build")] }])] };
    const s = settingsOf(m);
    expect(s.groups.map((g) => [g.cue, g.values.length])).toEqual([["Plot", 1]]);
    expect([s.reward.map((v) => v.key), s.computed]).toEqual([["o@money", "r@money"], true]);
    expect(objectivesOf(m).map((v) => v.key)).toEqual(["g#0"]);
    expect(objectivesOf(m, 0)).toEqual([]);
  });
  it("fold steps without settings until they are asked for", () => {
    const quiet = (name: string) => cue(name, 0, [{ kind: "end", label: "Ends", values: [] }]);
    const cues = shownCues({ ...mission, cues: [mission.cues[1], quiet("A"), quiet("B"), mission.cues[2]] }, { technical: false, words: [] });
    const keys = (opened: string[] = [], chosen = "", all = false) => courseRuns(cues, all, new Set(opened), chosen).map((r) => ("shown" in r ? r.key : r.count));
    expect(keys()).toEqual(["Offer", 2, "Accepted"]);
    for (const k of [keys(["gap:A"]), keys([], "B"), keys([], "", true)]) expect(k).toEqual(["Offer", "A", "B", "Accepted"]);
  });
});
