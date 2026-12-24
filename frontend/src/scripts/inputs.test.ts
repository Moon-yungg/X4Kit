import { describe, expect, it, vi } from "vitest";
vi.mock("../shell/workbench", () => ({ openDocument: () => {} }));
import { inputOf, thingOf, toggled, written, type Attribute } from "./inputs";
import { neededUnless } from "./model";

const attribute = (name: string, type: string, more: Partial<Attribute> = {}): Attribute => ({ name, type, expression: true, ...more });
const choices = (n: number) => Array.from({ length: n }, (_, i) => ({ value: "level.x" + i, help: "" }));

describe("the input of an attribute", () => {
  it("is a yes or no where the schema means one, and still takes an expression", () => {
    const way = inputOf("add_npc_line", attribute("hidechoices", "booleanexpression"), "$hide");
    expect(way).toMatchObject({ kind: "choice", open: true });
    expect(inputOf("cue", attribute("instantiate", "boolean", { expression: false, choices: [{ value: "true", help: "" }, { value: "false", help: "" }] }), "")).toMatchObject({ kind: "choice", open: false });
  });
  it("is a list for a few choices, a text with a search for many", () => {
    expect(inputOf("create_offer", attribute("difficulty", "levellookup", { choices: choices(7) }), "")).toMatchObject({ kind: "choice", open: true });
    expect(inputOf("set_objective", attribute("action", "objectivetypelookup", { choices: choices(89) }), "")).toMatchObject({ kind: "text", pick: "choices" });
    expect(inputOf("x", attribute("trigger", "animationtriggerlookup", { choices: choices(72), expression: false }), "")).toMatchObject({ kind: "choice", open: false });
  });
  it("is a number where the schema takes no expression, unless something else stands there", () => {
    const version = attribute("sinceversion", "xs:positiveInteger", { expression: false });
    expect(inputOf("patch", version, "2")).toEqual({ kind: "number", whole: true, min: 1 });
    expect(inputOf("patch", version, "two").kind).toBe("text");
    expect(inputOf("person", attribute("chance", "xs:float", { expression: false }), "")).toEqual({ kind: "number", whole: false, min: 0, max: 100 });
    expect(inputOf("do_if", attribute("chance", "expression"), "$n * 2")).toMatchObject({ kind: "text", example: "50" });
  });
  it("chooses factions from the game with the mod, not from the schema's list", () => {
    expect(inputOf("find_ship", attribute("owner", "owners", { choices: choices(30) }), "[$a, $b]")).toMatchObject({ kind: "text", pick: { kind: "faction" } });
  });
  it("offers a sector's macro only where a macro is asked for", () => {
    expect(thingOf("find_sector", attribute("macro", "expression"))).toEqual({ kind: "sector" });
    expect(inputOf("create_ship", attribute("sector", "sector"), "")).toMatchObject({ pick: "any", choices: [{ value: "player.sector" }] });
  });
  it("has no names for a comment or a value's name", () => {
    expect(inputOf("set_value", attribute("comment", "comment"), "")).toMatchObject({ pick: null });
    expect(inputOf("set_value", attribute("name", "lvaluename", { expression: false }), "$x")).toMatchObject({ pick: null });
  });
});

it("several words are checked one by one, and strange ones stay", () => {
  const flags = attribute("flags", "loadoutflaglist", { expression: false, several: true, choices: ["engines", "ammo", "units"].map((value) => ({ value, help: "" })) });
  expect(inputOf("loadout", flags, "ammo mine")).toMatchObject({ kind: "text", several: true, pick: null });
  expect(inputOf("x", { ...flags, choices: choices(65) }, "")).toMatchObject({ several: true, pick: "choices" });
  expect(inputOf("x", { ...flags, expression: true }, "$flags")).not.toHaveProperty("several");
  expect(toggled("", "ammo")).toBe("ammo");
  expect(toggled("ammo  mine ", "units")).toBe("ammo mine units");
  expect(toggled("ammo mine units", "ammo")).toBe("mine units");
});

it("a name is written the way its attribute takes it", () => {
  const plain = thingOf("shields", attribute("macro", "namestring", { expression: false }))!;
  expect(written(plain, "shield_arg_m_standard_01_mk1", "shield_arg_m_standard_01_mk1_macro")).toBe("shield_arg_m_standard_01_mk1_macro");
  expect(written(thingOf("set_job_active", attribute("job", "expression"))!, "argon_miner")).toBe("'argon_miner'");
  expect(written(thingOf("add_research", attribute("ware", "ware"))!, "research_teleportation")).toBe("ware.research_teleportation");
  expect(written(thingOf("get_loadout", attribute("loadout", "expression"))!, "story_x")).toBe("'story_x'");
});

it("what must be there without another attribute is read from both ways the schema says it", () => {
  expect(neededUnless("Event object (required if group attribute not supplied)")).toBe("group");
  expect(neededUnless("Seller object (attribute must be present if buyer not supplied)")).toBe("buyer");
  expect(neededUnless("Required if using zone coordinates")).toBe("");
});
