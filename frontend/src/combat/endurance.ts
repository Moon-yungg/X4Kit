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

// what the shield loses a second and in a round of fire, and what comes back while the guns cool
function rounds(fire: Fire, guns: number, shield: Shield, disruption: number) {
  // a hit starts the delay again, unless it disrupts less than the shield withstands: then it recharges under fire
  const steady = disruption < shield.stability, gap = fire.perSecond > 0 ? 1 / fire.perSecond : 0;
  const regen = shield.capacity > 0 ? shield.rate * (steady ? 1 : gap > shield.delay ? 1 - shield.delay / gap : 0) : 0;
  const net = (fire.parts.value + fire.parts.shield) * guns - regen;
  return { net, round: net * (fire.hot > 0 ? fire.hot : Infinity), back: shield.rate * Math.max(0, steady ? fire.cool : fire.cool - shield.delay) };
}

// `guns` of one kind, every shot a hit; they fire until they overheat and go on when they are cold
// (`paused`: told at each pause what the hull has taken by then; true ends it)
export function holdsOut(fire: Fire, guns: number, shield: Shield, hull: number, disruption = 0, paused?: (taken: number) => boolean): Hold {
  const [value, through, bare] = [fire.parts.value, fire.parts.hull, fire.parts.noshield].map((v) => v * guns);
  const { net, back: pause } = rounds(fire, guns, shield, disruption), round = fire.hot > 0 ? fire.hot : Infinity;
  // once it is down each shot meets only what has come back since the last
  const onHull = through + bare + Math.max(0, Math.min(value, net));
  let time = 0, up = shield.capacity, taken = 0, down = shield.capacity > 0 ? Infinity : 0;
  for (let n = 0; n < 5000; ++n) {
    let now = round;
    if (up > 0) {
      const breaks = net > 0 ? up / net : Infinity, dies = through > 0 ? (hull - taken) / through : Infinity;
      if (dies < Infinity && dies <= Math.min(breaks, now)) return { shield: Math.min(down, time + dies), hull: Math.max(0, time + dies - down) };
      if (breaks > now) {
        if (now === Infinity) break;
        up = Math.min(shield.capacity, up - net * now);
        taken += through * now;
        time += now;
        now = 0;
      } else {
        time += breaks;
        now -= breaks;
        taken += through * breaks;
        up = 0;
        down = Math.min(down, time);
      }
    }
    if (now > 0) {
      if (!(onHull > 0)) { if (now === Infinity) break; }
      else if ((hull - taken) / onHull <= now) return { shield: down, hull: time + (hull - taken) / onHull - down };
      if (onHull > 0) taken += onHull * now;
      time += now;
    }
    if (paused?.(taken)) break;
    const before = up;
    up = Math.min(shield.capacity, up + pause);
    time += fire.cool;
    if (!(taken > 0) && up >= shield.capacity && before + pause >= shield.capacity) break;  // back where it began
  }
  return { shield: down, hull: Infinity };
}

// Nothing dies while the guns cool, so the seconds jump by a whole pause where a bit more hull outlasts a round of fire: a bar that is
// dragged would leap there. In a fight the guns do not pause in step: the pauses are spread, and a round counts as it does in its middle.
// `ends`: after how much of what is dragged the rounds end, rising; `exact`: the seconds for so much of it
function spread(x: number, ends: number[], exact: (x: number) => number): number {
  const k = ends.findIndex((e) => x <= e);
  if (k < 0) return exact(x);
  const mid = (i: number) => ((i ? ends[i - 1] : 0) + ends[i]) / 2, here = mid(k), k2 = x < here ? k - 1 : k + 1;
  if (k2 < 0 || k2 >= ends.length) return exact(x);
  const there = mid(k2), from = exact(here), to = exact(there);
  return from + ((to - from) * (x - here)) / (there - here);
}

export function holdsEvenly(fire: Fire, guns: number, shield: Shield, hull: number, disruption = 0): Hold {
  const exact = holdsOut(fire, guns, shield, hull, disruption);
  if (!(fire.cool > 0) || whole(exact) === Infinity) return exact;
  const ends: number[] = [];
  let beyond = 0;
  holdsOut(fire, guns, shield, Infinity, disruption, (taken) => {
    if (taken > (ends.at(-1) ?? 0)) ends.push(taken), (beyond += taken >= hull ? 1 : 0);
    return beyond > 1;
  });
  const all = spread(hull, ends, (h) => whole(holdsOut(fire, guns, shield, h, disruption)));
  const down = Math.min(all, shieldEvenly(fire, guns, shield, disruption));
  return { shield: down, hull: all - down };
}
// the seconds of the shield alone, likewise
export function shieldEvenly(fire: Fire, guns: number, shield: Shield, disruption = 0): number {
  const of = (capacity: number) => holdsOut(fire, guns, { ...shield, capacity }, Infinity, disruption, () => false).shield;
  const exact = of(shield.capacity);
  if (!(fire.cool > 0) || !(shield.capacity > 0) || exact === Infinity) return exact;
  const { round, back } = rounds(fire, guns, shield, disruption), ends: number[] = [];
  if (!(round > back) || shield.capacity / (round - back) > 5000) return exact;
  for (let end = round, beyond = 0; beyond < 2; end += round - back) ends.push(end), (beyond += end >= shield.capacity ? 1 : 0);
  return spread(shield.capacity, ends, of);
}
export const whole = (h: Hold) => (h.shield === Infinity ? Infinity : h.shield + h.hull);

// the usual guns of a size, as few as tell the difference: the first grade of each kind
const kKinds = ["laser", "gatling", "plasma", "shotgun", "beam", "destroyer", "ion"];
export function usualGuns<T extends { id: string }>(all: T[]): T[] {
  const first = all.filter((g) => /_(gen|arg)_/.test(g.id) && /_01_mk1$/.test(g.id)), own = first.filter((g) => g.id.startsWith("weapon_"));
  const found = kKinds.flatMap((k) => (own.length > 2 ? own : first).filter((g) => g.id.includes(`_${k}_`)).slice(0, 1));
  return (found.length ? found : all).slice(0, 5);
}
