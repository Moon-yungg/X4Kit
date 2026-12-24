// What a task's setting is called and how it is edited, from what the AI script declares and the value at hand (tasks.tsx)
export interface Setting {
  name: string;
  type: string;       // aiscripts.xsd: bool, number, length, time, internal ...
  text?: string;      // the game's own name for it, in the player's language
  comment?: string;   // the script authors' note, English
  fallback?: string;  // the script's default, an expression
  min?: number;
  max?: number;
}
export interface Order {
  name: string;
  settings: Setting[];
}
interface Choice {
  value: string;
  label: string;  // catalog key
}
export type Control =
  | { kind: "switch" }
  | { kind: "number"; number: number; unit: string; whole: boolean }
  | { kind: "choice"; choices: Choice[] }
  | { kind: "faction"; id: string }
  | { kind: "factions"; ids: string[] }
  | { kind: "text" };

// The tasks a job can be given: the usual ones, then every other order of the loaded AI scripts, a mod's, too, with its id
// behind the name (several orders of the game have the same one)
export function taskChoices(usual: Choice[], orders: Record<string, Order>): Choice[] {
  const others = Object.entries(orders)
    .filter(([id]) => !usual.some((c) => c.value === id))
    .map(([id, o]) => ({ value: id, label: o.name && o.name !== id && !o.name.startsWith("=ReadText") ? `${o.name} (${id})` : id }))
    .sort((a, b) => a.label.localeCompare(b.label));
  return [...usual, ...others];
}

// settings the script gives no text of its own: those the game's jobs use
const named: Record<string, { label: string }> = {
  usecover: { label: "Fly under a false flag" },
  preferredcoverfactions: { label: "Pretends to belong to" },
  buyfromfactions: { label: "Buy only from" },
  selltofactions: { label: "Sell only to" },
  aggressiveness: { label: "Buying eagerness" },
  holdbuyprice: { label: "Never sell below the buying price" },
  targetclasses: { label: "What is attacked" },
  targetpurposes: { label: "Which ships are attacked" },
  stayhidden: { label: "Hide in clouds" },
  stayinspace: { label: "Never leave the area" },
  organizesubordinates: { label: "Send escorts to the gates" },
  defences_maxgatedistance: { label: "Gates guarded within" },
  defences_includedassignments: { label: "Escorts sent to gates" },
  deploysatellites: { label: "Place satellites" },
  overrideformationskill: { label: "Keep the formation whatever the skill" },
  ownfactiononly: { label: "Build only for the own faction" },
  range_internal: { label: "Hunting ground" },
  findbaseowner: { label: "Base with the faction" },
  forcetransfer: { label: "Bring the loot to the base" },
  resourcescout: { label: "Scout for resources first" },
  noattackresponse: { label: "Ignore attacks" },
  preferownspace: { label: "Prefer own space" },
};
// the game's text where it has one ("Use Cover" is a developer's word in English only, so ours goes first)
export const labelOf = (name: string, s: Setting | undefined): string => named[name]?.label ?? (s?.text && !s.text.startsWith("=ReadText") ? s.text : name);
// the beginning of the authors' note: some are paragraphs
export function sentence(s: Setting | undefined): string {
  const first = /^.*?[^.]{3}\.(?=\s)/.exec(s?.comment ?? "")?.[0] ?? s?.comment ?? "";
  return first.length > 70 ? first.slice(0, 67).trimEnd() + "\u2026" : first;
}

const areas: Choice[] = [{ value: "class.zone", label: "Zone" }, { value: "class.sector", label: "Sector" }, { value: "class.cluster", label: "Cluster" }];
const grounds: Choice[] = [{ value: "'station'", label: "Station" }, { value: "'zone'", label: "Zone" }, { value: "'sector'", label: "Sector" }, { value: "'cluster'", label: "Cluster" }];
const plunder: Choice[] = [{ value: "0", label: "Plunder ships" }, { value: "1", label: "Both" }, { value: "2", label: "Hack stations" }];
// the game's formations, by its own names (page 20223)
const shapes: Choice[] = [
  { value: "pointguard", label: "Point Guard" }, { value: "invpointguard", label: "Inverse Point Guard" }, { value: "vshape", label: "V-Shape" }, { value: "invvshape", label: "Inverse V-Shape" },
  { value: "wshape", label: "W-Shape" }, { value: "xshape", label: "X-Shape" }, { value: "xshapeforward", label: "Forward X-Shape" }, { value: "xshapeback", label: "Backward X-Shape" },
  { value: "cross", label: "Cross" }, { value: "crossforward", label: "Forward Cross" }, { value: "crossback", label: "Backward Cross" }, { value: "dartvertical", label: "Vertical Dart" },
  { value: "darthorizontal", label: "Horizontal Dart" }, { value: "circle", label: "Circle" }, { value: "rotatingcircle", label: "Rotating Circle" }, { value: "halfcircle", label: "Semicircle" },
  { value: "triangle", label: "Triangle" }, { value: "echelon", label: "Echelon" }, { value: "lineabreast", label: "Line Abreast" }, { value: "lineastern", label: "Line Astern" },
  { value: "singlefile", label: "Single File" }, { value: "vulcan", label: "Vulcan" }, { value: "eagle", label: "Eagle" }, { value: "twin", label: "Twin" },
].map((c) => ({ value: "formationshape." + c.value, label: c.label }));

const withCurrent = (choices: Choice[], value: string): Control => (choices.some((c) => c.value === value) ? { kind: "choice", choices } : { kind: "text" });
// "faction.argon", "[faction.argon, faction.teladi]"; "['own']" and what a script works out stay text
const faction = /^faction\.(\w+)$/;
const factionLists = new Set(["preferredcoverfactions", "buyfromfactions", "selltofactions"]);
export const factionText = (id: string) => `faction.${id}`;
export const factionsText = (ids: string[]) => `[${ids.map(factionText).join(", ")}]`;
function factionIds(value: string): string[] | null {
  const inner = /^\[(.*)\]$/.exec(value)?.[1].trim();
  if (inner === undefined) return null;
  const found = inner ? inner.split(",").map((x) => faction.exec(x.trim())?.[1]) : [];
  return found.every((x) => x !== undefined) ? (found as string[]) : null;
}

const measure = /^(-?\d+(?:\.\d+)?)(m|km|s|ms|min|h|Cr|ct)?$/;

export function controlOf(s: Setting | undefined, value: string): Control {
  if (value === "true" || value === "false") return { kind: "switch" };
  if (s?.name === "plundermode") return withCurrent(plunder, value);
  if (value.startsWith("class.")) return withCurrent(areas, value);
  if (s?.name === "range_internal") return withCurrent(grounds, value);
  if (value.startsWith("formationshape.")) return withCurrent(shapes, value);
  const one = faction.exec(value), several = factionIds(value);
  if (one) return { kind: "faction", id: one[1] };
  if (several && (several.length || factionLists.has(s?.name ?? ""))) return { kind: "factions", ids: several };
  const m = measure.exec(value);
  if (m) return { kind: "number", number: Number(m[1]), unit: m[2] ?? "", whole: !m[2] && !m[1].includes(".") };
  return { kind: "text" };
}

// what one can sensibly write into a job: not the debug switches, nor things that only exist in a running game
export const addable = (o: Order): Setting[] =>
  o.settings.filter((s) => !s.name.startsWith("debug") && (named[s.name] || s.text) && (["bool", "number", "length", "time", "formationshape"].includes(s.type) || (s.type === "internal" && !!startValue(s))));

// what a setting begins with: the opposite of a switch's default (why else add it), else the default when it is plain
export function startValue(s: Setting): string {
  if (s.name === "range") return "class.sector";
  if (s.name === "range_internal") return "'sector'";
  if (s.type === "formationshape") return "formationshape.pointguard";
  const d = s.fallback ?? "";
  if (s.type === "bool" || d === "true" || d === "false") return d === "true" ? "false" : "true";
  if (measure.test(d)) return d;
  return s.type === "number" ? String(s.min ?? 0) : s.type === "length" ? "1km" : s.type === "time" ? "1h" : d === "[]" ? "[]" : "";
}
