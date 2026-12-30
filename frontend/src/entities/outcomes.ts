// How a diplomatic event ends, as X4.exe draws it (docs/ENTITIES.md, "How a diplomatic event ends"): one of its answers by weight.
// The answer the player supports weighs its bonus more, times the agent's rank; "guaranteed" leaves the others nothing.
export interface Answer { weight: number; bonus: number | "guaranteed" }

const kWeight = 100, kBonus = 20;  // what the game takes where nothing is written
export const answerOf = (weight: string, bonus: string): Answer => ({
  weight: weight.trim() === "" ? kWeight : Math.max(0, Math.trunc(Number(weight)) || 0),
  bonus: bonus.trim() === "guaranteed" ? "guaranteed" : bonus.trim() === "" ? kBonus : Math.trunc(Number(bonus)) || 0,
});

// each answer's part of the draw, 0 to 1; `supported`: the player's answer, -1 for none. All 0: nothing can come out
export function chances(answers: Answer[], supported: number, rank = 1): number[] {
  if (answers[supported]?.bonus === "guaranteed") return answers.map((_, i) => (i === supported ? 1 : 0));
  // (the game multiplies in single precision and cuts off)
  const weights = answers.map((a, i) => Math.max(0, a.weight + (i === supported ? Math.trunc(Math.fround(Math.fround(rank) * (a.bonus as number))) : 0)));
  const all = weights.reduce((sum, w) => sum + w, 0);
  return weights.map((w) => (all > 0 ? w / all : 0));
}

// The border behind answer `cut` is dragged to `place`, 0 to 1 of the bar: weight goes from one neighbour to the other, the rest
// stays. Where answers without weight lie between, several borders are in one place: the way it is dragged says which is meant
export function dragged(weights: number[], cut: number, place: number): number[] {
  const all = weights.reduce((s, w) => s + w, 0), ends = weights.map((_, i) => weights.slice(0, i + 1).reduce((s, w) => s + w, 0));
  const to = Math.round(Math.max(0, Math.min(1, place)) * all);
  let at = cut;
  if (to > ends[cut]) while (at + 1 < weights.length - 1 && ends[at + 1] === ends[cut]) ++at;
  else while (at > 0 && ends[at - 1] === ends[cut]) --at;
  const low = at ? ends[at - 1] : 0, high = ends[at + 1], end = Math.max(low, Math.min(high, to));
  return weights.map((w, i) => (i === at ? end - low : i === at + 1 ? high - end : w));
}

// The bar in which the player supports answer `mine`: one of its two borders is dragged to `place`, and only its bonus follows, for this
// rank. The others share what is left by their weights, so its other border moves along. All the way out it is certain; less than
// without support cannot be. null: that border is none (no answer with weight on that side)
export function bonusAt(answers: Answer[], mine: number, side: "left" | "right", place: number, rank = 1): Answer["bonus"] | null {
  const sum = (part: Answer[]) => part.reduce((s, a) => s + a.weight, 0);
  const left = sum(answers.slice(0, mine)), right = sum(answers.slice(mine + 1)), others = left + right;
  if (!(side === "left" ? left : right) || !(rank > 0)) return null;
  const share = side === "left" ? 1 - (place * others) / left : (place * others - left) / right;
  if (share > 0.99) return "guaranteed";
  const wanted = (share * others) / (1 - share) - answers[mine].weight;
  return Math.max(0, Math.round(wanted / rank));
}

// the colour goes with what an answer means, not with its place: the game's are called ..._statusquo, _cooperation, _escalation
export const toneOf = (id: string) => (/statusquo$/.test(id) ? 0 : /cooperation$/.test(id) ? 1 : /escalation$/.test(id) ? 2 : 3);
