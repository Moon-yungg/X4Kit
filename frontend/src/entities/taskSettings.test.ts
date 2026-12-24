import { describe, expect, it } from "vitest";
import { addable, controlOf, factionsText, labelOf, sentence, startValue, taskChoices, type Setting } from "./taskSettings";

const s = (name: string, type: string, more: Partial<Setting> = {}): Setting => ({ name, type, ...more });

describe("a task's settings", () => {
  it("get a control by type and value", () => {
    expect(controlOf(s("a", "bool"), "true").kind).toBe("switch");
    expect(controlOf(s("a", "internal"), "false").kind).toBe("switch");
    expect(controlOf(s("maxbuy", "number"), "5")).toEqual({ kind: "number", number: 5, unit: "", whole: true });
    expect(controlOf(s("formationparam", "length"), "32.6274m")).toEqual({ kind: "number", number: 32.6274, unit: "m", whole: false });
    expect(controlOf(s("range", "internal"), "class.sector").kind).toBe("choice");
    expect(controlOf(s("plundermode", "internal"), "2").kind).toBe("choice");
    expect(controlOf(s("range_internal", "internal"), "'cluster'").kind).toBe("choice");
    expect(controlOf(s("formation", "formationshape"), "formationshape.pointguard").kind).toBe("choice");
    // what a control could not hold stays text
    expect(controlOf(s("formation", "formationshape"), "formationshape.amod").kind).toBe("text");
    expect(controlOf(undefined, "[faction.loanshark, this.owner]").kind).toBe("text");
    expect(controlOf(s("buyfromfactions", "internal"), "['own']").kind).toBe("text");
    expect(controlOf(s("targetclasses", "internal"), "[]").kind).toBe("text");
  });
  it("name factions instead of script words", () => {
    expect(controlOf(s("findbaseowner", "internal"), "faction.buccaneers")).toEqual({ kind: "faction", id: "buccaneers" });
    expect(controlOf(undefined, "[faction.loanshark, faction.scavenger]")).toEqual({ kind: "factions", ids: ["loanshark", "scavenger"] });
    expect(controlOf(s("preferredcoverfactions", "internal"), "[]")).toEqual({ kind: "factions", ids: [] });
    expect(factionsText(["loanshark", "scavenger"])).toBe("[faction.loanshark, faction.scavenger]");
    expect(factionsText([])).toBe("[]");
  });
  it("are named by the game where it has a name", () => {
    expect(labelOf("maxbuy", s("maxbuy", "number", { text: "Max. Sprünge" }))).toBe("Max. Sprünge");
    expect(labelOf("usecover", s("usecover", "internal", { text: "Use Cover" }))).toBe("Fly under a false flag");
    expect(labelOf("other", undefined)).toBe("other");
    expect(sentence(s("a", "bool", { comment: "Only engage hostiles. Check may attack." }))).toBe("Only engage hostiles.");
    expect(sentence(s("a", "bool", { comment: "x".repeat(200) }))).toHaveLength(68);
  });
  it("belong to a task: the usual ones first, then the other orders of the scripts", () => {
    const orders = { Patrol: { name: "Patrol", settings: [] }, VisitStations: { name: "Visit", settings: [] }, SWHunt: { name: "=ReadText1-2=", settings: [] }, Attack: { name: "Attack", settings: [] } };
    expect(taskChoices([{ value: "Patrol", label: "Patrol" }], orders)).toEqual([
      { value: "Patrol", label: "Patrol" }, { value: "Attack", label: "Attack" }, { value: "SWHunt", label: "SWHunt" }, { value: "VisitStations", label: "Visit (VisitStations)" },
    ]);
  });
  it("begin with something that makes a difference", () => {
    expect(startValue(s("a", "bool", { fallback: "true" }))).toBe("false");
    expect(startValue(s("a", "number", { fallback: "32" }))).toBe("32");
    expect(startValue(s("a", "length", { fallback: "[this.ship.size].max" }))).toBe("1km");
  });
  it("offer only what a job can hold", () => {
    const settings = [s("debugchance", "bool", { text: "Debug" }), s("target", "object", { text: "Target" }), s("maxbuy", "number", { text: "Max" }), s("secret", "internal"), s("usecover", "internal", { fallback: "false" })];
    expect(addable({ name: "", settings }).map((x) => x.name)).toEqual(["maxbuy", "usecover"]);
  });
});
