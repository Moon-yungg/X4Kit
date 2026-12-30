// What a gun's numbers come to, and which of them make it: "How it fires" (GunCard.tsx). The sums are those of "Try out"
// (play.ts fireOf, docs/formats/flight.md).
import { factorFor, four } from "../figures/scale";
import { fireOf, withShot, type Fire, type Numbers, type PlayItem } from "../play";

export type GunKey = "burst" | "sustained" | "hot" | "range" | "speed";
export interface GunGoal { key: GunKey; more: boolean; digits: number; of: (f: Fire) => number }
export const gunGoals: GunGoal[] = [
  { key: "burst", more: true, digits: 0, of: (f) => f.burst },
  { key: "sustained", more: true, digits: 0, of: (f) => f.sustained },
  { key: "hot", more: true, digits: 1, of: (f) => (f.hot > 0 ? f.hot : Infinity) },
  { key: "range", more: true, digits: 0, of: (f) => f.range },
  { key: "speed", more: true, digits: 0, of: (f) => f.speed },
];

const kDamage = ["damage", "shield", "hull", "noshield"];
// the fields a figure is changed by, all times the same; `against`: these divided by it, so that nothing else changes
export function fieldsOf(key: GunKey, gun: PlayItem, now: Numbers): { fields: string[]; against: string[] } {
  const kind = gun.shot?.missile ? "missile" : "shot", there = (k: string) => (now[k] ?? 0) > 0;
  const span = there(`${kind}_range`) ? [`${kind}_range`] : gun.shot?.attached || gun.shot?.missile ? [] : ["shot_lifetime"];
  const all: Record<GunKey, string[]> = {
    burst: [kind, "area"].flatMap((k) => kDamage.map((d) => `${k}_${d}`)),
    sustained: ["coolrate"],
    hot: ["shot_heat"],
    range: span,
    speed: gun.shot?.missile ? [] : ["shot_speed"],
  };
  // a faster shot would also reach farther: it lives that much shorter
  return { fields: all[key].filter(there), against: key === "speed" && span[0] === "shot_lifetime" && there("shot_lifetime") ? ["shot_lifetime"] : [] };
}

export const fires = (gun: PlayItem, values: Numbers): Fire | null => fireOf(withShot({ ...gun, values }, values));

// the values that bring the gun to a figure; null: nothing here changes it
export function aim(goal: GunGoal, gun: PlayItem, now: Numbers, wanted: number): Numbers | null {
  const { fields, against } = fieldsOf(goal.key, gun, now);
  if (!fields.length || !(wanted > 0)) return null;
  const times = (k: number): Numbers => Object.fromEntries([...fields.map((f) => [f, four(now[f] * k)]), ...against.map((f) => [f, four(now[f] / k)])]);
  const k = factorFor((factor) => {
    const f = fires(gun, { ...now, ...Object.fromEntries([...fields.map((x) => [x, now[x] * factor]), ...against.map((x) => [x, now[x] / factor])]) });
    return f ? goal.of(f) : 0;
  }, wanted);
  return k === null ? null : times(k);
}
