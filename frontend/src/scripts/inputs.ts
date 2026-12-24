// Which input an attribute of a script gets, from its type in the game's schema (libraries/common.xsd, md.xsd,
// aiscripts.xsd) and the element it stands in. An attribute the game computes takes any expression: a choice or a
// thing's name is only a quicker way to write one, never the only one
import { literalOf, type ElementHelp } from "./model";

export type Attribute = ElementHelp["attributes"][number];
export interface Choice { value: string; help: string }

// the schema's types that are a yes or no, or an expression that gives one: 15305 of their 16056 values in the game's
// scripts are true or false
const flags = new Set(["booleanexpression", "immediateorder", "docked", "silentobjective", "freemissionactorslot", "speakinterruptontimer",
  "receivepeople", "receiveworkforce", "providepeople", "provideworkforce"]);
const yesNo: Choice[] = [{ value: "true", help: "" }, { value: "false", help: "" }];
export const isFlag = (choices: Choice[]) => choices.length > 0 && choices.every((c) => c.value === "true" || c.value === "false");

// what is chosen by its name. `bare`: written without "ware." or "macro.", for a type that takes a name and no expression
export interface Thing { kind: string; bare?: boolean }
const byType: Record<string, string> = {
  ware: "ware", dropware: "ware", textdbref: "text",
  faction: "faction", factionexprlookup: "faction", rawfactionexprlookup: "faction", owner: "faction", owners: "faction",
  race: "race", raceexprlookup: "race", rawraceexprlookup: "race",
};
// (by what the game's own scripts name there)
const byPlace: Record<string, string> = {
  "add_inventory@ware": "item", "remove_inventory@ware": "item", "drop_inventory@ware": "item",
  "add_research@ware": "research", "remove_research@ware": "research", "event_player_research_unlocked@ware": "research",
  "install_software@software": "software", "set_trigger_activation_wares@ware": "item", "add_paint_mod@ware": "paintmod", "paint@ware": "paintmod",
  "ship@ware": "shipmod", "engine@ware": "enginemod", "shield@ware": "shieldmod", "weapon@ware": "weaponmod", "add_clothing_mod@ware": "clothing",
  "add_blueprints@wares": "blueprint", "event_player_blueprint_added@ware": "blueprint",
  "create_ship@macro": "ship", "find_ship@macro": "ship", "find_ship_by_true_owner@macro": "ship", "count_ships@macro": "ship",
  "find_sector@macro": "sector", "find_cluster@macro": "cluster",
  "set_job_active@job": "job", "set_job_active@successor": "job", "check_job_active@job": "job", "request_job_ship@job": "job",
  "find_ship@job": "job", "find_ship_by_true_owner@job": "job", "count_ships@job": "job",
  "play_music@music": "music", "create_station@constructionplan": "stationplan", "add_build_to_expand_station@constructionplan": "stationplan",
  "get_loadout@loadout": "loadout", "set_drop_object@drop": "droplist", "spawn_drop@drop": "droplist", "param@text": "text",
};
// the parts of an equipment set and the like: plain names
const bareByPlace: Record<string, string> = {
  "software@ware": "software", "basket@basket": "basket", "create_ship@group": "shipgroup",
  "engine@macro": "engine", "engines@macro": "engine", "thruster@macro": "engine", "shield@macro": "shield", "shields@macro": "shield",
  "weapon@macro": "weapon", "weapons@macro": "weapon", "turret@macro": "weapon", "turrets@macro": "weapon", "ammunition@macro": "supply", "unit@macro": "drone",
};
export function thingOf(element: string, a: Attribute): Thing | null {
  const place = `${element}@${a.name}`;
  if (a.type === "namestring") return bareByPlace[place] ? { kind: bareByPlace[place], bare: true } : null;
  const kind = byPlace[place] ?? byType[a.type];
  return kind ? { kind } : null;
}
export const written = (thing: Thing, id: string, macro?: string) => (!thing.bare ? literalOf(thing.kind, id, macro) : macro ? macro.toLowerCase() : id);

// numbers the schema takes as they are, without an expression
const numbers: Record<string, { whole?: boolean; min?: number }> = {
  "xs:integer": { whole: true }, "xs:nonNegativeInteger": { whole: true, min: 0 }, "xs:positiveInteger": { whole: true, min: 1 }, "xs:float": {},
};

// what the game's scripts name most in an attribute that asks for a place or somebody: offered while typing
const usual: Record<string, string[]> = {
  sector: ["player.sector"], zone: ["player.zone"], cluster: ["player.cluster"], entity: ["player.entity"], actor: ["player.entity", "player.computer"], ship: ["player.ship"],
  space: ["player.galaxy", "player.cluster", "player.sector", "player.zone"], spacelist: ["player.galaxy", "player.cluster", "player.sector", "player.zone"],
  spacelistnozone: ["player.galaxy", "player.cluster", "player.sector"], object: ["player.ship", "player.headquarters", "player.entity"],
};
// how a measure is written, for an empty box. Only where the name means the same in every element
const examples: Record<string, string> = {
  chance: "50", checkinterval: "10s", duration: "10s", delay: "10s", timeout: "10s", fadein: "1s", fadeout: "1s", radius: "5km", maxdistance: "5km",
  yaw: "90deg", pitch: "90deg", roll: "90deg", money: "10000Cr",
};

// an attribute that takes several words, as the game's scripts write them: "ammo units drones", in any order and without
// brackets. Words nobody knows stay where they are
export const wordsOf = (value: string) => value.split(/\s+/).filter(Boolean);
export function toggled(value: string, word: string): string {
  const words = wordsOf(value);
  return (words.includes(word) ? words.filter((w) => w !== word) : [...words, word]).join(" ");
}

export const kShortList = 40;  // choices more than this are searched in a dialog, not unrolled

export type Input =
  | { kind: "number"; whole: boolean; min?: number; max?: number }
  | { kind: "choice"; choices: Choice[]; open: boolean }  // `open`: an expression may stand there instead
  // `choices`: offered while typing. `pick`: what the button beside it opens: a kind of thing, the choices, or any thing
  // `several`: any number of the choices, checked below the text unless they are too many
  | { kind: "text"; choices: Choice[]; several?: boolean; pick: Thing | "choices" | "any" | null; example?: string };

export function inputOf(element: string, a: Attribute, value: string): Input {
  const number = Object.hasOwn(numbers, a.type) ? numbers[a.type] : null;
  // (what is no number stays as it is written, to be seen and mended)
  if (number && (value.trim() === "" || Number.isFinite(Number(value)))) return { kind: "number", whole: !!number.whole, ...(a.name === "chance" ? { min: 0, max: 100 } : { min: number.min }) };
  const choices = a.choices?.length ? a.choices : flags.has(a.type) ? yesNo : [];
  const thing = thingOf(element, a);
  // (an expression that is there already is no list of words to add to)
  if (a.several && choices.length && (!a.expression || wordsOf(value).every((w) => choices.some((c) => c.value === w))))
    return { kind: "text", choices, several: true, pick: choices.length > kShortList ? "choices" : null };
  // (factions and races are chosen from the game as it is with the mod: the schema's list knows only the game's own)
  if (choices.length && !thing && (!a.expression || choices.length <= kShortList)) return { kind: "choice", choices, open: !!a.expression || flags.has(a.type) };
  const example = Object.hasOwn(examples, a.name) && a.expression ? examples[a.name] : undefined;
  const pick = thing ?? (choices.length ? "choices" : a.expression && a.type !== "comment" && a.name !== "comment" ? "any" : null);
  return { kind: "text", choices: choices.length ? choices : (Object.hasOwn(usual, a.type) ? usual[a.type] : []).map((v) => ({ value: v, help: "" })), pick, example };
}
