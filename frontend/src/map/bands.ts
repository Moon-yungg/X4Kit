// The map's scale for a value: five steps that differ in hue as well as in brightness, and grey for none. Shades of
// one colour could not be told apart across the whole map.
export const STEPS = 5;
export const stepColour = (step: number) => (step ? `var(--map-step-${step})` : "var(--text-dim)");

// a resource's yields (universe.cpp), lowest first, as five steps: fifteen until 8.00, five since 9.00; 0: the sector has none
const yieldSteps = [1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 5, 5];
export function yieldStep(yields: string[], found: string[]): number {
  let best = 0;
  for (const y of found) {
    const at = yields.indexOf(y);
    best = Math.max(best, at < 0 ? 3 : yields.length === STEPS ? at + 1 : (yieldSteps[at] ?? STEPS));  // (a yield a mod made up: in the middle)
  }
  return best;
}
export const yieldNames = ["None", "Very low", "Low", "Medium", "High", "Very high"];  // catalog keys, by step

// the upper limits of steps 1 to 4; 0 is a step of its own
export const limits: Record<string, number[]> = { sunlight: [0.5, 1, 1.5, 2.5], economy: [0.2, 0.4, 0.6, 0.8], security: [0.2, 0.4, 0.6, 0.8] };
export function valueStep(value: number, bounds: number[]): number {
  if (!(value > 0)) return 0;
  const at = bounds.findIndex((b) => value <= b);
  return at < 0 ? STEPS : at + 1;
}

// a game colour can be nearly black (they are made to glow): keep the hue, lift it to a visible brightness
export function visible([r, g, b]: [number, number, number]): string {
  const top = Math.max(r, g, b, 1), f = top < 190 ? 190 / top : 1;
  return `rgb(${[r, g, b].map((v) => Math.min(255, Math.round(v * f + 18))).join(" ")})`;
}
