// What the parts of a sky are called: by what they are, numbered where there are several
import { t } from "../i18n";
import { Glyph } from "../icons";
import { membersOf, type SkyKind, type SkyPart } from "./model";

const L = (text: string) => text;  // marks a text for the catalogs (i18n.test.ts)
const kinds: Record<SkyKind, { name: string; glyph: number }> = {
  planet: { name: L("Planet"), glyph: Glyph.Planet }, moon: { name: L("Moon"), glyph: Glyph.Planet }, sun: { name: L("Sun"), glyph: Glyph.WeatherSunny }, ring: { name: L("Rings"), glyph: Glyph.Planet },
  atmosphere: { name: L("Atmosphere"), glyph: Glyph.Planet }, object: { name: L("Object"), glyph: Glyph.Cube }, nebula: { name: L("Nebula"), glyph: Glyph.Image }, background: { name: L("Background"), glyph: Glyph.Color },
  stars: { name: L("Stars"), glyph: Glyph.Star }, hidden: { name: "", glyph: Glyph.EyeOff },
};
const order: SkyKind[] = ["sun", "planet", "moon", "ring", "atmosphere", "object", "nebula", "stars", "background", "hidden"];
export const kindName = (k: SkyKind) => t(kinds[k].name);
export const kindGlyph = (k: SkyKind) => kinds[k].glyph;

// the globe of a group before its rings and its air
const main = (parts: SkyPart[], group: string) => {
  const all = membersOf(parts, group);
  return all.find((p) => p.kind === "planet" || p.kind === "moon" || p.kind === "sun") ?? all.find((p) => p.id === group) ?? all[0];
};
export const groupKind = (parts: SkyPart[], group: string): SkyKind => main(parts, group)?.kind ?? "object";
export const groupsOf = (parts: SkyPart[]) => [...new Set(parts.filter((p) => p.kind !== "hidden").map((p) => p.group))]
  .sort((a, b) => order.indexOf(groupKind(parts, a)) - order.indexOf(groupKind(parts, b)));

export function groupName(parts: SkyPart[], group: string): string {
  const of = main(parts, group);
  if (!of) return group;
  const own = /^x4kit_(planet|picture|model|backdrop)_/.test(of.id);
  const same = groupsOf(parts).filter((g) => groupKind(parts, g) === of.kind), n = same.indexOf(group) + 1;
  return own ? of.name : same.length > 1 ? `${kindName(of.kind)} ${n}` : kindName(of.kind);
}
