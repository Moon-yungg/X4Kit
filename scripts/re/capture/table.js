// answers.json: for every head of heads.txt the landmarks at rest, for each shape alone and with the head turned
await lab.track();
const heads = (await (await fetch("/heads/heads.txt")).text()).split("\n").filter(Boolean);
let seed = 11;
const rnd = () => (seed = (seed * 16807) % 2147483647) / 2147483647;
const out = {};
for (const h of heads) {
  const shapes = (await lab.load(h)).filter((s) => /emote|phon|mt_(blink|smile|anger|sadness)/i.test(s));
  const at = (w, turn) => {
    lab.pose(w, turn);
    return lab.look()?.points.map((x) => +x.toFixed(5)) ?? null;
  };
  const rest = at({});
  if (!rest) {
    console.log(h, "no face seen");
    continue;
  }
  const head = (out[h] = { rest, alone: {}, turned: [] });
  for (const s of shapes) head.alone[s] = [0.33, 0.66, 1].map((w) => at({ [s]: w }));
  for (let i = 0; i < 24; ++i) head.turned.push(at({}, [rnd() * 40 - 20, rnd() * 30 - 15, rnd() * 20 - 10]));
}
await save("answers.json", JSON.stringify(out));
return Object.keys(out).length + " heads";
