// The face shapes of the game's heads by what they do, however a head writes them

// the sounds as the engine numbers them (a bit each, in lip sync files), and the heads' many spellings of them
export const sounds = [
  { key: "m", bit: 2, label: "M, B, P" },
  { key: "aa", bit: 4, label: "A, O" },
  { key: "ih", bit: 8, label: "I, E" },
  { key: "aw", bit: 16, label: "AU" },
  { key: "n", bit: 32, label: "N, D, S, K" },
  { key: "iy", bit: 64, label: "IE" },
  { key: "uw", bit: 128, label: "U" },
  { key: "f", bit: 256, label: "F, V" },
  { key: "l", bit: 512, label: "L" },
  { key: "w", bit: 1024, label: "W" },
  { key: "r", bit: 2048, label: "R" },
] as const;
const spelled: Record<string, string> = {
  mbpx: "m", m_b_p_x: "m", mmmmm: "m", closed: "m", aa_ao_ow: "aa", aaaaaa: "aa", opened: "aa", ih_ae_ah_ey_ay_h: "ih", le: "ih", n_ng: "n", ng: "n",
  n_ng_ch_j_dh_d_g_t: "n", iy_eh_y: "iy", uw_uh_oy: "uw", fh: "f", f_v: "f", ffff: "f", pinched: "f", l_el: "l", llll: "l", www: "w", blowed: "w", rrrr: "r",
};
const sides: Record<string, "left" | "right"> = { lf: "left", rt: "right" };
export type Region = "mouth" | "eyes" | "brows";
export interface ShapeKind {
  key: string;            // "p:aa" a sound, "e:smile" a movement, "e:smile.left" one side of it
  sound?: number;         // the engine's bit
  region: Region;
}
// "arf.arf_emote_lf_smile" -> e:smile.left. Null: a shape of the form of the face (nose, chin), which nothing moves
export function shapeKind(name: string): ShapeKind | null {
  const n = name.slice(name.lastIndexOf(".") + 1).toLowerCase().replace(/001$/, "").replace(/^arf_/, "");
  const phon = /^phon_(.+)$/.exec(n)?.[1] ?? /phoneme_(.+)$/.exec(n)?.[1];
  if (phon) {
    const key = spelled[phon] ?? phon, sound = sounds.find((s) => s.key === key);
    return sound ? { key: "p:" + key, sound: sound.bit, region: "mouth" } : null;
  }
  const move = /^(?:emote|mt)_(.+)$/.exec(n)?.[1];
  if (!move) return null;
  const [, side, rest] = /^(lf|rt)_(.+)$/.exec(move) ?? [, "", move];
  const plain = rest.replace("outerbrow", "outer_brow").replace("brows", "brow").replace("sad_mouth", "sad").replace("blink_l_r", "blink");
  if (!movements.has(plain)) return null;
  const region: Region = /brow|sadness|anger/.test(plain) ? "brows" : /blink|lid|squint/.test(plain) ? "eyes" : "mouth";
  return { key: `e:${plain}${side ? "." + sides[side] : ""}`, region };
}
// (left out: moods that are mixtures of the others, and shapes that say a sound once more)
const movements = new Set(["blink", "smile", "sad", "inner_brow_up", "inner_brow_down", "outer_brow_up", "brow_up", "middle_brow_up", "middle_brow_down", "low_lid_up", "squint", "sneer", "up_lip_up", "sadness"]);  // (not "anger": on the blend heads it opens the jaw, and an open mouth is read as anger)

// the shapes of a head a recording moves: both sides alone rather than together, and the moods only where a head has no brows
export function movable(names: readonly string[]): Map<string, ShapeKind> {
  const all = new Map<string, ShapeKind>();
  for (const n of names) {
    const k = shapeKind(n);
    if (k && ![...all.values()].some((x) => x.key === k.key)) all.set(n, k);
  }
  const keys = new Set([...all.values()].map((k) => k.key));
  const brows = [...keys].some((k) => k.includes("brow"));
  for (const [n, k] of all)
    if ((keys.has(k.key + ".left") && keys.has(k.key + ".right")) || (brows && /sadness|anger/.test(k.key))) all.delete(n);
  return all;
}
