// samples.json: per head, landmarks and scores at rest, for each shape alone (three strengths), and for random mixtures as
// speech has them (the truth to measure the mapping against), partly with the head turned
await lab.track();
const heads = ["f_dyn", "m_dyn", "f_afr1", "f_cau1", "f_asi1", "m_afr1", "m_cau1", "m_asi1", "yisha", "arf2", "arm_a", "arm_1", "arm_3"];
let seed = 7;
const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
const out = {};
for (const h of heads) {
  const shapes = (await lab.load(h)).filter((s) => /emote|phon|mt_(blink|smile|anger|sadness|fear|mouth_open)/i.test(s));
  const at = (w, turn) => {
    lab.pose(w, turn);
    const r = lab.look();
    return r && { s: Object.values(r.shapes).map((x) => +x.toFixed(4)), p: r.points.map((x) => +x.toFixed(5)) };
  };
  const head = (out[h] = { rest: at({}), alone: {}, mixed: [], turned: [] });
  for (let i = 0; i < 30; ++i) {
    const turn = [rnd() * 40 - 20, rnd() * 30 - 15, rnd() * 20 - 10];
    head.turned.push({ turn, ...at({}, turn) });
  }
  for (const s of shapes) head.alone[s] = [0.33, 0.66, 1].map((w) => at({ [s]: w }));
  const brows = shapes.filter((s) => /brow|sadness/i.test(s));
  const phon = shapes.filter((s) => /phon/i.test(s)), blink = shapes.find((s) => /emote_blink|mt_blink/i.test(s)), smile = shapes.find((s) => /(emote|mt)_smile/i.test(s));
  for (let i = 0; i < 150; ++i) {
    const w = {};
    const a = phon[Math.floor(rnd() * phon.length)], b = phon[Math.floor(rnd() * phon.length)], sum = rnd() * 0.9 + 0.1, part = rnd();
    w[a] = sum * part;
    w[b] = (w[b] ?? 0) + sum * (1 - part);
    if (i % 4 === 0) w[blink] = rnd();
    if (i % 4 === 1) w[smile] = rnd() * 0.7;
    if (i % 5 === 2 && brows.length) w[brows[Math.floor(rnd() * brows.length)]] = rnd();
    const turn = i % 3 === 0 ? [rnd() * 36 - 18, rnd() * 20 - 10, rnd() * 16 - 8] : [0, 0, 0];
    head.mixed.push({ w, turn, ...at(w, turn) });
  }
  console.log(h);
}
lab.pose();
out.names = Object.keys(lab.look().shapes);
await save("samples.json", JSON.stringify(out));
return "";
