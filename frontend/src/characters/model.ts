// Characters as the host describes them (host/characters.cpp): the game's people, the imported ones, the groups the game
// picks from; and readable names for what the game's files only call "character_argon_male_pilot_01_macro"
import { useEffect, useMemo, useState } from "react";
import { request } from "../bridge";
import type { Value } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import type { Look } from "./parts";

export interface Character {
  id: string;
  words: string[];
  name?: string;  // people of stories and starts have one; the others get a random name in the game
  race: string;
  raceName: string;
  female: boolean;
  component: string;
  player?: boolean;
  icon?: string;
  models?: boolean;  // it has a look of its own or from the one it is based on
  torso?: boolean;   // a body that can be exchanged alone
  wears?: string;    // the imported character that replaces it
}
export interface MyCharacter {
  id: string;
  title: string;
  macro: string;
  like: string;
  randomName: boolean;
  bodyOnly: boolean;
  replace: string[];
  groups: string[];
  source: string;
  state: "same" | "changed" | "missing" | "unknown";
  skeleton: string;
  bones: Record<string, string>;
  rigidBone: string;
  fit: boolean;
  twoSided: boolean;
  maxTexture: number;
  triangles: number;
  levels: number[];    // triangles of each level of detail
  gameHead: boolean;   // the model's own head was left out
  variant: boolean;    // no model of one's own: an NPC of the game with other parts
  look: Look;
}
export interface Group {
  id: string;
  words: string[];
  owner: string;
  members: string[];
  groups: string[];
}
export interface Characters {
  characters: Character[];
  mine: MyCharacter[];
  groups: Group[];
}
export interface Message {
  text: string;  // catalog key
  args: string[];
}
// (bones go in by the game's names; "Bip01 L Toe0 x2.79")
export const say = (m: Message) => t(m.text, ...m.args.map((a) => a.replace(/Bip01(?: [LR])?(?: [A-Z]\w*)?/g, (b) => boneName(b) ?? b).replace(/character_\w+_macro/g, (id) => {
  const c = known?.data?.characters.find((x) => x.id === id);
  return c ? `${characterName(c)} (${characterHint(c)})` : id;
})));

let known: { generation: number; promise: Promise<Characters>; data?: Characters } | null = null;
export function listCharacters(generation: number): Promise<Characters> {
  if (known?.generation === generation) return known.promise;
  const entry: NonNullable<typeof known> = { generation, promise: request<Characters>("character.list", { lang: gameLanguage() }), data: known?.data };
  entry.promise.then((d) => (entry.data = d), () => known === entry && (known = null));
  known = entry;
  return entry.promise;
}
export function useCharacters(): { data: Characters | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ data: Characters | null; error: string }>({ data: known?.data ?? null, error: "" });
  useEffect(() => {
    if (!ready || !generation) return;
    let live = true;
    listCharacters(generation).then((data) => live && setState({ data, error: "" }), (e: Error) => live && setState((s) => ({ ...s, error: e.message })));
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return state;
}
export function useCharacter(id: string | undefined): Character | undefined {
  const { data } = useCharacters();
  return useMemo(() => data?.characters.find((c) => c.id === id), [data, id]);
}

// what the words in the game's names mean; the rest stands as it is
const roles: Record<string, { label: string }> = {
  pilot: { label: "Pilot" }, fighterpilot: { label: "Fighter pilot" }, marine: { label: "Marine" }, trader: { label: "Trader" },
  engineer: { label: "Engineer" }, engi: { label: "Engineer" }, manager: { label: "Station manager" }, civilian: { label: "Civilian" }, civ: { label: "Civilian" },
  crew: { label: "Crew" }, bridgecrew: { label: "Bridge crew" }, service: { label: "Service crew" }, base: { label: "Basic look" }, generic: { label: "Everyday look" },
  commander: { label: "Commander" }, captain: { label: "Captain" }, scientist: { label: "Scientist" }, diplomat: { label: "Diplomat" }, factiondiplomat: { label: "Diplomat" },
  factionrepresentative: { label: "Faction representative" }, rep: { label: "Faction representative" }, shiptrader: { label: "Ship trader" }, licencetrader: { label: "Licence trader" }, shadyguy: { label: "Shady figure" },
  agent: { label: "Agent" }, passenger: { label: "Passenger" }, prisoner: { label: "Prisoner" }, pirate: { label: "Pirate" }, racer: { label: "Racer" },
  butler: { label: "Butler" }, gunner: { label: "Gunner" }, refugees: { label: "Refugee" }, leader: { label: "Leader" }, guard: { label: "Guard" },
  defence: { label: "Defence officer" }, spacesuit: { label: "Space suit" }, story: { label: "Story" }, plot: { label: "Story" }, scenario: { label: "Scenario" },
  custom: { label: "Own start" }, customgamestart: { label: "Own start" }, gamestart: { label: "Game start" }, gamestart1: { label: "Game start 1" }, gamestart2: { label: "Game start 2" }, tutorial: { label: "Tutorial" },
  timelines: { label: "Timelines" }, hub: { label: "Hub" }, deco: { label: "Decoration" }, decoration: { label: "Decoration" }, transport: { label: "Transport" },
  combat: { label: "Combat" }, mining: { label: "Mining" }, trading: { label: "Trade" }, contact: { label: "Contact" }, testnpc: { label: "Test figure" }, jacket: { label: "Jacket" },
};
const races: Record<string, { label: string }> = {
  drone: { label: "Robots" }, boron: { label: "Boron" }, khaak: { label: "Kha'ak" }, xenon: { label: "Xenon" },
};
// said by race, gender and kind already; the skin tones become letters at the end
const silent = new Set(["male", "female", "m", "f", "player", "npc", "argon", "arg", "ar", "teladi", "tel", "paranid", "par", "split", "spl", "terran", "ter", "boron", "bor", "x", "dyn"]);
const tones: Record<string, string> = { cau: "A", afr: "B", asi: "C" };
const capital = (w: string) => w.charAt(0).toUpperCase() + w.slice(1);

export function wordsName(words: string[]): string {
  const said: string[] = [];
  let end = "";
  for (const w of words) {
    if (tones[w]) end += " " + tones[w];
    else if (/^\d+$/.test(w)) end += " " + Number(w);
    else if (!silent.has(w.toLowerCase())) {
      const word = roles[w] ? t(roles[w].label) : capital(w);
      if (!said.includes(word)) said.push(word);
    }
  }
  return (said.join(", ") || t("Look")) + end;
}
export const characterName = (c: Character) => c.name ?? wordsName(c.words);
export const raceName = (c: Character) => c.raceName || (races[c.race] ? t(races[c.race].label) : capital(c.race || t("Other")));
export const genderName = (female: boolean) => (female ? t("female") : t("male"));
export const characterHint = (c: Character) => `${raceName(c)}, ${genderName(c.female)}`;

export function groupName(g: Group | undefined, id = ""): string {
  if (!g) return id;
  const [first, ...rest] = g.words;
  const gender = rest.includes("female") ? "female" : rest.includes("male") ? "male" : "";
  const role = rest.filter((w) => w !== gender).map((w) => (roles[w] ? t(roles[w].label) : capital(w))).join(", ");
  const owner = g.owner || (roles[first] ? t(roles[first].label) : capital(first));
  return `${owner}: ${role || t("Everyone")}${gender ? ` (${genderName(gender === "female")})` : ""}`;
}

// the artists' words in model names
const looks: Record<string, { label: string }> = {
  hair: { label: "Hair" }, hairdb: { label: "Hair" }, beard: { label: "Beard" }, body: { label: "Body" }, torso: { label: "Body" }, face: { label: "Head" }, legs: { label: "Legs" }, hands: { label: "Hands" },
  uniform: { label: "Uniform" }, overall: { label: "Overall" }, suit: { label: "Suit" }, timelinessuit: { label: "Timelines suit" }, pants: { label: "Trousers" }, leggings: { label: "Leggings" }, jeans: { label: "Jeans" },
  sweater: { label: "Sweater" }, tshirt: { label: "T-shirt" }, civtshirt: { label: "T-shirt" }, vest: { label: "Vest" }, dress: { label: "Dress" }, cape: { label: "Cape" }, robe: { label: "Robe" }, collar: { label: "Collar" },
  belt: { label: "Belt" }, pouches: { label: "Pouches" }, throwingknives: { label: "Throwing knives" }, knives: { label: "Knives" }, thigh: { label: "Thigh" }, armpad: { label: "Arm pad" }, elbowpads: { label: "Elbow pads" },
  kneepads: { label: "Knee pads" }, shinpads: { label: "Shin pads" }, thighpads: { label: "Thigh pads" }, vambrace: { label: "Bracer" }, pauldron: { label: "Shoulder armour" }, gorget: { label: "Neck armour" }, jetpack: { label: "Jetpack" },
  glasses: { label: "Glasses" }, brille: { label: "Glasses" }, aviators: { label: "Aviators" }, transparent: { label: "Clear" }, visor: { label: "Visor" }, helmet: { label: "Helmet" }, hat: { label: "Hat" }, trucker: { label: "Trucker" },
  fullmask: { label: "Full mask" }, skullmask: { label: "Skull mask" }, mask: { label: "Mask" }, gloweyes: { label: "Glowing eyes" }, darkeyes: { label: "Dark eyes" }, noeyes: { label: "Without eyes" }, eyeprop: { label: "Eye implant" }, implant: { label: "Implant" }, eye: { label: "Eye" },
  bun: { label: "Bun" }, bangs: { label: "Fringe" }, braids: { label: "Braids" }, cornrows: { label: "Cornrows" }, mohawk: { label: "Mohawk" }, ponytail: { label: "Ponytail" }, afro: { label: "Afro" }, goatee: { label: "Goatee" }, scruff: { label: "Stubble" },
  short: { label: "Short" }, large: { label: "Large" }, wide: { label: "Wide" }, full: { label: "Full" }, light: { label: "Light" }, dark: { label: "Dark" }, leather: { label: "Leather" },
  black: { label: "Black" }, blonde: { label: "Blonde" }, green: { label: "Green" }, pink: { label: "Pink" }, ginger: { label: "Ginger" }, grey: { label: "Grey" },
  left: { label: "Left" }, right: { label: "Right" }, both: { label: "Both sides" }, top: { label: "Top" }, bottom: { label: "Bottom" }, front: { label: "Front" }, back: { label: "Back" }, straight: { label: "Straight" }, diagonal: { label: "Diagonal" },
  paint: { label: "Painted" }, blend: { label: "Changeable" }, tentacles: { label: "Tentacles" }, fins: { label: "Fins" }, arm: { label: "Arm" },
};
const partWord = (w: string) => {
  const known = looks[w] ?? roles[w];
  return known ? t(known.label) : w;
};
// "Ter_m_hair_cau_blonde_01": what the artists called a model is all there is to go by
export const modelName = (words: string[]) =>
  capital(words.filter((w) => !/^(char|ch|ar|arg|ter|spl|split|tel|te|par|pa|bor|pir|yki|pio|m|f|p1|x|gen|dyn|dynamic|prop|head)$/i.test(w)).map((w) => (/^\d+$/.test(w) ? String(Number(w)) : (tones[w.toLowerCase()] ?? partWord(w.toLowerCase().replace(/^d-/, ""))))).join(" ")) || words.join(" ");

// bones by the names of 3ds Max's biped, which humans, Teladi, Paranid and Split have
const bones: Record<string, { label: string }> = {
  pelvis: { label: "Pelvis" }, spine: { label: "Spine, below" }, spine1: { label: "Spine, middle" }, spine2: { label: "Chest" }, neck: { label: "Neck" }, head: { label: "Head" }, headnub: { label: "Top of the head" },
  clavicle: { label: "Shoulder" }, upperarm: { label: "Upper arm" }, forearm: { label: "Lower arm" }, hand: { label: "Hand" }, thigh: { label: "Thigh" }, calf: { label: "Lower leg" }, foot: { label: "Foot" }, toe0: { label: "Toes" },
  finger0: { label: "Thumb" }, finger1: { label: "Index finger" }, finger2: { label: "Middle finger" }, finger3: { label: "Ring finger" }, finger4: { label: "Little finger" },
};
export function boneName(bone: string): string | null {
  const m = /^bip0*1(?: ([lr]))?(?: (.+))?$/i.exec(bone);
  if (!m) return null;
  if (!m[2]) return t("Whole NPC");
  let key = m[2].toLowerCase(), joint = "";
  const finger = /^(finger\d)(\d)$/.exec(key);
  if (finger) {
    key = finger[1];
    joint = " " + (Number(finger[2]) + 1);
  }
  if (!bones[key]) return null;
  const name = t(bones[key].label) + joint;
  return m[1] ? (m[1].toLowerCase() === "l" ? t("%1, left", name) : t("%1, right", name)) : name;
}

// an id for files and macros from a name the user types
export function idFrom(name: string): string {
  const s = name.normalize("NFD").replace(/[\u0300-\u036f]/g, "").replace(/\u00df/g, "ss").toLowerCase().replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "");
  return (s && !/^[a-z]/.test(s) ? "c_" + s : s).slice(0, 50).replace(/_+$/, "");
}

export const listValue = (ids: string[]): Value => ({ text: "", rows: ids.map((id) => ({ id: { text: id } })) });
export const idsOf = (v: Value | undefined): string[] => (v?.rows ?? []).map((r) => r.id.text);

// made a moment ago: the list knows it once the game data is read again
export const justMade = new Set<string>();

// what the last import of a character had to say, shown on its page until it is read
export const notesOf = new Map<string, Message[]>();
