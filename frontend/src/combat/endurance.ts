// How long shields and hull hold out under fire (EnduranceCard.tsx), as X4.exe shares out a hit (docs/formats/flight.md, "A hit"):
// the shield takes `value` and `shield`, the hull always `hull`, `noshield` on top once the shield is down
import type { Fire } from "../play";

export interface Shield { capacity: number; rate: number; delay: number; stability: number }  // all generators of the hull together
export const noShield: Shield = { capacity: 0, rate: 0, delay: 0, stability: 0 };
export const together = (values: Readonly<Record<string, number>> | undefined, places: number, ship: Readonly<Record<string, number>> = {}): Shield => values && places > 0 ? {
  capacity: (values.capacity ?? 0) * places * (ship.shield_capacity ?? 1), rate: (values.rate ?? 0) * places * (ship.shield_rate ?? 1),
  delay: (values.delay ?? 0) * (ship.shield_delay ?? 1), stability: values.disruption_stability ?? 0,
} : noShield;

export interface Hold { shield: number; hull: number }  // seconds until the shield is down, and from then until the end. Infinity: never

// `guns` of one kind, every shot a hit; they fire until they overheat and go on when they are cold
export function holdsOut(fire: Fire, guns: number, shield: Shield, hull: number, disruption = 0): Hold {
  const [value, extra, through, bare] = [fire.parts.value, fire.parts.shield, fire.parts.hull, fire.parts.noshield].map((v) => v * guns);
  // a hit starts the delay again, unless it disrupts less than the shield withstands: then it recharges under fire
  const steady = disruption < shield.stability, gap = fire.perSecond > 0 ? 1 / fire.perSecond : 0;
  const regen = shield.capacity > 0 ? shield.rate * (steady ? 1 : gap > shield.delay ? 1 - shield.delay / gap : 0) : 0;
  const pause = shield.rate * Math.max(0, steady ? fire.cool : fire.cool - shield.delay);  // what comes back while the guns cool
  const net = value + extra - regen, round = fire.hot > 0 ? fire.hot : Infinity;
  // once it is down each shot meets only what has come back since the last
  const onHull = through + bare + Math.max(0, Math.min(value, net));
  let time = 0, up = shield.capacity, left = hull, down = shield.capacity > 0 ? Infinity : 0;
  for (let n = 0; n < 5000; ++n) {
    let now = round;
    if (up > 0) {
      const breaks = net > 0 ? up / net : Infinity, dies = through > 0 ? left / through : Infinity;
      if (dies < Infinity && dies <= Math.min(breaks, now)) return { shield: Math.min(down, time + dies), hull: Math.max(0, time + dies - down) };
      if (breaks > now) {
        if (now === Infinity) break;
        up = Math.min(shield.capacity, up - net * now);
        left -= through * now;
        time += now;
        now = 0;
      } else {
        time += breaks;
        now -= breaks;
        left -= through * breaks;
        up = 0;
        down = Math.min(down, time);
      }
    }
    if (now > 0) {
      if (!(onHull > 0)) { if (now === Infinity) break; }
      else if (left / onHull <= now) return { shield: down, hull: time + left / onHull - down };
      left -= onHull * now;
      time += now;
    }
    const before = up;
    up = Math.min(shield.capacity, up + pause);
    time += fire.cool;
    if (!(left < hull) && up >= shield.capacity && before + pause >= shield.capacity) break;  // back where it began
  }
  return { shield: down, hull: Infinity };
}
export const whole = (h: Hold) => (h.shield === Infinity ? Infinity : h.shield + h.hull);

// the usual guns of a size, as few as tell the difference: the first grade of each kind
const kKinds = ["laser", "gatling", "plasma", "shotgun", "beam", "destroyer", "ion"];
export function usualGuns<T extends { id: string }>(all: T[]): T[] {
  const first = all.filter((g) => /_(gen|arg)_/.test(g.id) && /_01_mk1$/.test(g.id)), own = first.filter((g) => g.id.startsWith("weapon_"));
  const found = kKinds.flatMap((k) => (own.length > 2 ? own : first).filter((g) => g.id.includes(`_${k}_`)).slice(0, 1));
  return (found.length ? found : all).slice(0, 5);
}
