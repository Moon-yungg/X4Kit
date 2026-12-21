// How exact the mapping is, measured with the shipping code (frontend/src/capture) against samples.json of samples.js:
// game heads with known shapes on, partly turned, rendered and tracked. Each head is mapped with its own measured shapes
// (as the recorder does for an NPC), and with those of the other heads only (as for a spoken line, or a head not measured).
//   node scripts/re/capture/evaluate.mjs <samples.json>
import { readFileSync } from "node:fs";
import { moved, placed, shut } from "../../../frontend/src/capture/features.ts";
import { canon, FaceMapping, shutBy, targets } from "../../../frontend/src/capture/mapping.ts";
import { shapeKind } from "../../../frontend/src/capture/shapes.ts";

const samples = JSON.parse(readFileSync(process.argv[2], "utf8"));
const files = { f_dyn: "char_arg_f_dyn_blend_head", m_dyn: "char_arg_m_dyn_blend_head", f_afr1: "char_arg_f_head_afr_01", f_cau1: "char_arg_f_head_cau_01", f_asi1: "char_arg_f_head_asi_01", m_afr1: "char_arg_m_head_afr_01", m_cau1: "char_arg_m_head_cau_01", m_asi1: "char_arg_m_head_asi_01", yisha: "ar_yisha_head", arf2: "ch_ar_f_face_02", arm_a: "ar_m_head_a", arm_1: "ch_ar_m_face_01", arm_3: "ch_ar_m_face_03" };
const rows = { own: [], other: [] };
for (const [h, s] of Object.entries(samples)) {
  if (!files[h] || !s.rest) continue;
  const names = Object.keys(s.alone), rest = placed(s.rest.p, canon);
  for (const mode of ["own", "other"]) {
    // "other": the same shapes, measured on every other head
    const list = targets(names, mode === "own" ? files[h] : "-", files[h]);
    const mapping = new FaceMapping(list);
    // what each shape does to the points as the tracker saw this head (the truth to compare movements with)
    const truth = {};
    for (const n of names) {
      const k = shapeKind(n)?.key, l = s.alone[n][2];
      if (k && l) truth[k] = moved(placed(l.p, canon), rest);
    }
    const look = (mix) => {
      const out = new Float32Array(rest.length);
      for (const [k, w] of Object.entries(mix)) truth[k]?.forEach((v, i) => (out[i] += v * w));
      return out;
    };
    let last;
    for (const m of s.mixed) {
      if (!m.p) continue;
      const want = Object.fromEntries(Object.entries(m.w).map(([n, w]) => [shapeKind(n)?.key, w]));
      const now = placed(m.p, canon);
      const x = mapping.weights(moved(now, rest), last, shut(now, rest), (k) => shutBy(k, mode === "own" ? files[h] : "-", files[h]));
      const got = Object.fromEntries(list.map((t, i) => [t.kind.key, x[i]]));
      const mouth = (mix) => Object.fromEntries(Object.entries(mix).filter(([k]) => k.startsWith("p:") || k.startsWith("e:smile")));
      const a = look(mouth(want)), b = look(mouth(got));
      const lips = 56 * 3;  // lips, chin, cheeks, nostrils come first (features.ts)
      let err = 0, all = 0;
      for (let i = 0; i < lips; ++i) (err += (a[i] - b[i]) ** 2), (all += a[i] ** 2);
      rows[mode].push({ err, all, turned: m.turn.some((v) => v), blink: [want["e:blink"] ?? 0, got["e:blink"] ?? ((got["e:blink.left"] ?? 0) + (got["e:blink.right"] ?? 0)) / 2] });
    }
  }
}
for (const [mode, r] of Object.entries(rows))
  for (const turned of [false, true]) {
    const q = r.filter((x) => x.turned === turned), sum = (f) => q.reduce((s, x) => s + f(x), 0);
    const be = Math.sqrt(sum((x) => (x.blink[0] - x.blink[1]) ** 2) / q.length);
    console.log(`${mode === "own" ? "its own shapes   " : "other heads' only"} ${turned ? "turned " : "frontal"}: mouth explained ${(1 - sum((x) => x.err) / sum((x) => x.all)).toFixed(2)}, blink off by ${be.toFixed(2)} (${q.length} pictures)`);
  }
