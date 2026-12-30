// A figure among those of its kind, on a line from the worst to the best, and the way back from a figure to its values.
// Shared by the cards that say what numbers come to ("How it flies", "How it fires" ...)
export interface Line { worst: number; best: number }
export interface Sense { more: boolean }  // a larger figure is the better one

// The few far out would press all others together
export function lineOf(goal: Sense, others: number[], own: number[]): Line {
  const all = others.filter(Number.isFinite).sort((a, b) => a - b), mine = own.filter(Number.isFinite);
  const from = all[Math.floor(all.length * 0.02)] ?? Infinity, to = all[Math.max(0, Math.ceil(all.length * 0.98) - 1)] ?? 0;
  let low = Math.min(from, ...mine), high = Math.max(to, ...mine);
  if (!Number.isFinite(low)) [low, high] = [0, 1];
  else if (high - low < 1e-6 * Math.abs(high) || !all.length) [low, high] = [low * 0.5, high * 1.5];
  return goal.more ? { worst: low, best: high } : { worst: high, best: low };
}
// where a figure stands on it, 0 to 1. Where the best is many times the worst the steps are even in times, not in units
const kWide = 30;
const stretch = (l: Line) => (Math.min(l.worst, l.best) > 0 && Math.max(l.worst, l.best) / Math.min(l.worst, l.best) > kWide ? Math.log : (v: number) => v);
export function placeOn(line: Line, v: number): number {
  if (v === Infinity) return line.best > line.worst ? 1 : 0;
  const f = stretch(line), low = f(line.worst), way = f(line.best) - low;
  return Math.max(0, Math.min(1, way && (f === Math.log && v <= 0 ? -1 : f(v) - low) / way));
}
export function figureAt(line: Line, place: number): number {
  const to = Math.max(0, Math.min(1, place)), f = stretch(line), v = f(line.worst) + (f(line.best) - f(line.worst)) * to;
  return f === Math.log ? Math.exp(v) : v;
}
// how many of the others it beats, 0 to 1
export const beats = (goal: Sense, others: number[], own: number) => (others.length ? others.filter((o) => (goal.more ? own > o : own < o)).length / others.length : 0);
export const middle = (all: number[]) => [...all].sort((a, b) => a - b)[Math.floor(all.length / 2)];

export const four = (v: number) => Number(v.toPrecision(4));  // as exact as the game's own files

// The factor on some values that brings a figure to `wanted`. A figure out of reach gets the nearest there is; null:
// the values change nothing
export function factorFor(at: (factor: number) => number, wanted: number): number | null {
  let low = -Math.log(50), high = Math.log(50);
  const first = at(1 / 50), last = at(50), rises = last > first;
  if (!first || !last || first === last || Math.abs(last - first) < 1e-9) return null;
  for (let i = 0; i < 26; ++i) {
    const mid = (low + high) / 2;
    if (at(Math.exp(mid)) < wanted === rises) low = mid;
    else high = mid;
  }
  return Math.exp((low + high) / 2);
}
