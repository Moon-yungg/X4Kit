import { describe as group, expect, it, vi } from "vitest";
vi.mock("../shell/workbench", () => ({ openDocument: () => {} }));
import { cuesOf, isAi, lacking, linesOf, literalOf, namesTo, placeAt, schemaPath, sectionAt, type ScriptNode } from "./model";

const node = (depth: number, name: string, at: string, attributes: Record<string, string> = {}): ScriptNode => ({
  depth, name, at, line: 1, attributes: Object.entries(attributes).map(([k, value]) => ({ name: k, value })),
});
const nodes: ScriptNode[] = [
  node(0, "mdscript", ""),
  node(1, "cues", "0"),
  node(2, "cue", "0/0", { name: "Start" }),
  node(3, "conditions", "0/0/0"),
  node(4, "event_game_loaded", "0/0/0/0"),
  node(3, "actions", "0/0/1"),
  node(4, "do_if", "0/0/1/0"),
  node(5, "set_value", "0/0/1/0/0"),
  node(3, "cues", "0/0/2"),
  { depth: 4, line: 9, comment: "about the next one" },
  node(4, "cue", "0/0/2/0", { name: "Below" }),
  node(5, "actions", "0/0/2/0/0"),
  node(2, "library", "0/1", { name: "Lib" }),
];

const ai: ScriptNode[] = [
  node(0, "aiscript", ""),
  node(1, "documentation", "0"),
  node(1, "order", "1"),
  node(2, "params", "1/0"),
  node(1, "interrupts", "2"),
  node(2, "library", "2/0"),
  node(3, "handler", "2/0/0"),
  node(2, "handler", "2/1"),
  node(3, "actions", "2/1/0"),
  node(1, "attention", "3"),
  node(2, "actions", "3/0"),
  node(3, "move_to", "3/0/0"),
];
group("an AI script", () => {
  it("has a section for each part and each reaction", () => {
    expect(isAi(ai)).toBe(true);
    expect(isAi(nodes)).toBe(false);
    expect(cuesOf(ai).map((c) => [c.node.at, c.level, c.parent])).toEqual([["", 0, ""], ["1", 0, ""], ["2", 0, ""], ["2/0/0", 1, "2"], ["2/1", 1, "2"], ["3", 0, ""]]);
  });
  it("knows the section of a place, and shows no part twice", () => {
    expect(sectionAt(ai, "3/0/0")).toBe("3");
    expect(sectionAt(ai, "2/1/0")).toBe("2/1");
    expect(sectionAt(ai, "0")).toBe("");
    const [head, , reactions, , handler, block] = cuesOf(ai);
    expect(linesOf(ai, head)).toEqual([]);
    expect(linesOf(ai, reactions)).toEqual([]);
    expect(linesOf(ai, handler).map((n) => n.at)).toEqual(["2/1/0"]);
    expect(linesOf(ai, block).map((n) => n.name)).toEqual(["actions", "move_to"]);
  });
});

group("a script's steps", () => {
  it("stand in each other as in the script", () => {
    const cues = cuesOf(nodes);
    expect(cues.map((c) => [c.node.at, c.level, c.parent])).toEqual([["0/0", 0, ""], ["0/0/2/0", 1, "0/0"], ["0/1", 0, ""]]);
  });
  it("have their own lines only", () => {
    const [start, below, lib] = cuesOf(nodes);
    expect(linesOf(nodes, start).map((n) => n.name)).toEqual(["conditions", "event_game_loaded", "actions", "do_if", "set_value"]);
    expect(linesOf(nodes, below).map((n) => n.at)).toEqual(["0/0/2/0/0"]);
    expect(linesOf(nodes, lib)).toEqual([]);
  });
  it("have a place in the schema", () => {
    const byPlace = new Map(nodes.filter((n) => n.at !== undefined).map((n) => [n.at!, n]));
    expect(namesTo(byPlace, "0/0/1/0/0")).toEqual(["mdscript", "cues", "cue", "actions", "do_if", "set_value"]);
    expect(schemaPath(namesTo(byPlace, "0/0/2/0/0"))).toEqual(["mdscript", "cues", "cue", "actions"]);
    expect(schemaPath(["mdscript", "cues"])).toEqual(["mdscript", "cues"]);
  });
});

group("what is chosen", () => {
  it("is written as the game's scripts write it", () => {
    expect(literalOf("ware", "energycells")).toBe("ware.energycells");
    expect(literalOf("ship", "ship_arg_s_fighter_01_a", "ship_arg_s_fighter_01_a_macro")).toBe("macro.ship_arg_s_fighter_01_a_macro");
    expect(literalOf("sector", "Cluster_14_Sector001_macro")).toBe("macro.cluster_14_sector001_macro");
    expect(literalOf("text", "{900000,1}")).toBe("{900000,1}");
    expect(literalOf("job", "argon_miner")).toBe("'argon_miner'");
  });
});

group("the cursor's place", () => {
  it("is in the elements that are open", () => {
    expect(placeAt('<mdscript name="A"><cues><cue name="S"><conditions/><actions>\n  ')).toEqual({ names: ["mdscript", "cues", "cue", "actions"], used: [], start: false });
    expect(placeAt("<a><!-- <b> --><c></c>")?.names).toEqual(["a"]);
  });
  it("is in a tag, one of its attributes or a value", () => {
    expect(placeAt("<a><se")).toMatchObject({ names: ["a"], tag: "se", start: true });
    expect(placeAt('<a><set_value name="$x" ')).toMatchObject({ tag: "set_value", used: ["name"], attribute: undefined, start: false });
    expect(placeAt('<a><set_value name="$x" operation="')).toMatchObject({ tag: "set_value", attribute: "operation" });
    expect(placeAt('<a><check_value value="$a == \'x')).toMatchObject({ attribute: "value" });
  });
  it("is nowhere in a comment or an end", () => {
    expect(placeAt("<a><!-- <b ")).toBeNull();
    expect(placeAt("<a></")).toBeNull();
  });
  it("comes to an end on any text", () => {
    expect(placeAt('<a b="<c d=\'>>><<"" < <x y="' + "<".repeat(2000))).toBeTruthy();
  });
});

it("an event about an object asks for it, unless it has a group", () => {
  const help = { name: "event_object_destroyed", help: "", children: [], text: false, attributes: [
    { name: "object", type: "expression", expression: true, help: "Event object (required if group attribute not supplied)" },
    { name: "group", type: "expression", expression: true },
  ] };
  expect(lacking(help, {})).toContain("object");
  expect(lacking(help, { object: "player.ship" })).toBeNull();
  expect(lacking(help, { group: "$Ships" })).toBeNull();
});
