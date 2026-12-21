// fake/NNNN.png and fake/truth.json: a game head speaking with known shapes, 30 pictures a second, for the camera's place
// in automated runs (X4Kit.exe --fake-camera, docs/EDITOR.md "Automation"): never a real face, never the user's camera
await lab.track();
await lab.load("arf2");  // (exported by x4kit-cli character export .../ch_ar_f_face_02.xac -o arf2.glb)
const truth = [];
for (let i = 0; i < 120; ++i) {
  const t = i / 30;
  // two seconds of "aa" opening and closing, a blink at 2.5 s, a smile from 3 s; the head turns a little
  const w = { "arf.arf_phon_AAAAAA": Math.max(0, Math.sin(t * Math.PI * 1.5)) * (t < 2 ? 1 : 0), "arf.arf_emote_blink": Math.abs(t - 2.5) < 0.1 ? 1 : 0, "arf.arf_emote_smile": t >= 3 ? Math.min(1, (t - 3) * 3) : 0 };
  const turn = [Math.sin(t * 2) * 8, 0, 0];
  lab.pose(w, turn);
  truth.push({ t, w, turn });
  await save(`fake/${String(i).padStart(4, "0")}.png`, await lab.picture());
}
await save("fake/truth.json", JSON.stringify(truth));
return "120 pictures";
