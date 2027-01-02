// What a side bar offers and in which order. Small lists that belong together are one entry: a heading for each of them,
// what has one page only stands without one. A kind that is named nowhere here comes last, so none gets lost.
import type { Kind } from "./model";

export interface Entry {
  id: string;  // of its first kind, unless the entry has one of its own
  label: string;  // catalog key
  kinds: string[];  // at most kSlots, as they stand in the list
  folded?: string[];  // closed at first: a longer list follows, and its heading would be out of sight
}
export const kSlots = 3;

const entry = (id: string, kinds: string[], more: { label: string; folded?: string[] }): Entry => ({ id, kinds, ...more });
export const menus: Record<string, (string | Entry)[]> = {
  ships: ["ship", "weapon", "shield", "engine", "loadout", "equipmentmod", "paint",
    entry("shipcamera", ["usualcamera", "shipcamera"], { label: "Cameras" }),
    entry("purpose", ["purpose", "assignment", "compatibility"], { label: "Purposes and assignments" })],
  stations: ["module", "moduleplan",
    entry("stationplan", ["stationgroup", "stationplan"], { label: "Station plans", folded: ["stationgroup"] }),
    "startstation", "roomgroup", "propgroup", "adsign", "targetpoint"],
  economy: ["ware", "item", "waregroup", "basket",
    entry("droplist", ["lootbasket", "droplist"], { label: "Loot", folded: ["lootbasket"] }),
    entry("discount", ["discount", "commission"], { label: "Discounts and commissions" }), "research"],
  universe: ["cluster", "asteroidfield",
    entry("resources", ["resourceyield", "gatherspeed", "resourcesize"], { label: "Resources" }),
    entry("terraforming", ["terraformingworld", "terraformingstat", "terraforming"], { label: "Terraforming" }), "findrules"],
  factions: ["faction", "race", "factioncolor", "behaviourset", "diplomacyaction", "diplomacyevent",
    entry("diplomacygift", ["diplomacyrules", "diplomacygift"], { label: "Gifts and rules" })],
  jobs: ["job", "traffic", "shipgroup", "people"],
  characters: [entry("role", ["role", "post", "entitytype"], { label: "Roles, posts and duties" }), "experience", "clothingmod", "emote"],
  gamestarts: ["gamestart", "history", "chapter",
    entry("startmenu", ["startmenu", "startscene"], { label: "Start menu" }),
    entry("gamerules", ["gamerules", "scaninfo"], { label: "Rules of the game" }), "stat"],
  interface: [entry("news", ["news", "notification"], { label: "News and notifications" }),
    entry("controls", ["controls", "inputfeedback", "controlkey"], { label: "Controls", folded: ["inputfeedback"] }),
    entry("graphics", ["gfxlow", "gfxmedium", "gfxultra"], { label: "Graphics" }), "font", "mousecursor", "gamelanguage"],
  looks: ["effect", entry("particleeffect", ["particledistance", "particleeffect"], { label: "Particles" }), "trail", "lenseffect",
    entry("fogmedium", ["fogvolume", "fogmedium"], { label: "Fog" }),
    entry("detaildistance", ["stardust", "detaildistance"], { label: "Stardust and detail from afar" }),
    entry("reverb", ["soundspace", "reverb"], { label: "Sound of rooms and space" })],
};
// these have a page of their own that shows them better (interface/ColoursPage)
export const onAPage = ["colour", "uiplace"];

export interface MenuEntry { id: string; label: string; glyph: Kind; kinds: Kind[]; folded: string[] }
export function entriesOf(area: string, every: Kind[]): MenuEntry[] {
  const left = new Map(every.filter((k) => k.area === area && !k.under && !onAPage.includes(k.id)).map((k) => [k.id, k]));
  const take = (e: string | Entry): MenuEntry[] => {
    const ids = typeof e === "string" ? [e] : e.kinds, kinds = ids.flatMap((id) => left.get(id) ?? []);
    ids.forEach((id) => left.delete(id));
    if (!kinds.length) return [];
    const own = typeof e === "string" ? undefined : e;
    return [{ id: own?.id ?? kinds[0].id, label: own?.label ?? kinds[0].plural, glyph: kinds.find((k) => k.id === own?.id) ?? kinds[0], kinds, folded: own?.folded ?? [] }];
  };
  return [...(menus[area] ?? []).flatMap(take), ...[...left.keys()].flatMap(take)];
}
