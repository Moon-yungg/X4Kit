// What the face tracker answers to each face shape of each head, at three strengths: responses.json
await lab.track();
const heads = ["f_dyn", "m_dyn", "f_afr1", "f_cau1", "f_asi1", "m_afr1", "m_cau1", "m_asi1", "yisha", "arf2", "arm_a", "arm_1", "arm_3", "spl_f", "spl_m"];
const out = {};
for (const h of heads) {
  const shapes = (await lab.load(h)).filter((s) => /emote|phon|mt_(blink|smile|anger|sadness|fear|mouth_open)/i.test(s));
  const at = (w) => {
    lab.pose(w);
    return lab.look()?.shapes ?? null;
  };
  out[h] = { rest: at({}), shapes: {} };
  await save(`shots/${h}.png`, await lab.picture());
  for (const s of shapes) {
    out[h].shapes[s] = [0.33, 0.66, 1].map((w) => at({ [s]: w }));
    if (/f_dyn|arf2|arm_1/.test(h)) await save(`shots/${h}/${s.replace(/.*\./, "")}.png`, await lab.picture());
  }
  console.log(h, shapes.length, out[h].rest ? "" : "no face");
}
await save("responses.json", JSON.stringify(out));
return "";
