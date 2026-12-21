// Measures frontend/src/capture/table.json anew: node scripts/re/capture/build_table.mjs <x4kit-cli.exe> <work folder> [--keep]
// (--keep: with the heads and answers already there). Reads the game, writes the work folder and the table only.
import { execFileSync } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { basename, join } from "node:path";
import { featureCount, median, moved, normalized, placed, shut } from "../../../frontend/src/capture/features.ts";
import { shapeKind } from "../../../frontend/src/capture/shapes.ts";

const [cli, work, keep] = process.argv.slice(2);
const root = join(import.meta.dirname, "../../..");
mkdirSync(work, { recursive: true });
const game = (...a) => execFileSync(cli, ["--no-user", "--no-workshop", "--ext", "ego_dlc_boron,ego_dlc_mini_01,ego_dlc_pirate,ego_dlc_split,ego_dlc_terran,ego_dlc_timelines", ...a], { encoding: "utf8", maxBuffer: 1 << 28, stdio: ["ignore", "pipe", "ignore"] });
if (!keep) {
  // the human heads and the Split's (the tracker sees no face in the others)
  const files = game("ls", ".xac").split("\n").map((l) => l.trim()).filter((p) => /\/(argon|split)\/heads\/|\/(argon|split)_bodies\/.*head/.test(p) && !/paint|_hair_|test/.test(p));
  const names = [];
  for (const f of files) {
    try {
      const out = join(work, basename(f, ".xac") + ".glb");
      if (!existsSync(out)) game("character", "export", f, "-o", out);
      names.push(basename(f, ".xac"));
    } catch {
      console.log("left out", f);
    }
  }
  writeFileSync(join(work, "heads.txt"), names.join("\n"));
  console.log(names.length, "heads");
  execFileSync("node", [join(root, "scripts/re/capture/lab.mjs"), work, join(root, "scripts/re/capture/table.js")], { stdio: "inherit" });
}
const answers = JSON.parse(readFileSync(join(work, "answers.json"), "utf8"));
const base64 = (a) => Buffer.from(a.buffer, a.byteOffset, a.byteLength).toString("base64");

// the common face: the middle one of all
const rests = Object.values(answers).map((h) => normalized(h.rest));
const canon = median(rests);

const heads = {}, turned = [];
let bytes = 0;
for (const [name, h] of Object.entries(answers)) {
  const rest = placed(h.rest, canon);
  const row = {};
  for (const [shape, looks] of Object.entries(h.alone)) {
    const kind = shapeKind(shape);
    if (!kind || row[kind.key] || looks.some((l) => !l)) continue;
    // one straight line through the resting face
    const strength = [0.33, 0.66, 1], sum = new Float32Array(featureCount);
    looks.forEach((l, i) => moved(placed(l, canon), rest).forEach((v, k) => (sum[k] += (v * strength[i]) / (0.33 ** 2 + 0.66 ** 2 + 1))));
    const most = Math.max(...sum.map(Math.abs)), scale = +(most / 127).toPrecision(4);
    if (Math.hypot(...sum) < 0.15) continue;  // the head has the name, not the movement
    // how far the head's blink shuts the eyes as the tracker sees them: the recorder scales a person's blink by it
    if (kind.key.startsWith("e:blink")) {
      const [l, r] = shut(placed(looks[2], canon), rest);
      row["~" + kind.key] = +(kind.key.endsWith(".left") ? l : kind.key.endsWith(".right") ? r : (l + r) / 2).toFixed(3);
    }
    row[kind.key] = [scale, base64(Int8Array.from(sum, (v) => Math.round(v / scale)))];
    bytes += featureCount;
  }
  if (Object.keys(row).filter((k) => !k.startsWith("~")).length >= 5) heads[name] = row;  // (fewer: a head whose shapes are names without movement)
  for (const l of h.turned) if (l) turned.push(moved(placed(l, canon), rest));
}
// the eight directions turning moves the points in most (power iteration, each at right angles to those before)
const turning = [];
for (let n = 0; n < 8; ++n) {
  let u = Float64Array.from({ length: featureCount }, (_, i) => Math.sin(i * (n + 1) + 1));
  for (let round = 0; round < 200; ++round) {
    const next = new Float64Array(featureCount);
    for (const r of turned) {
      const d = r.reduce((s, v, i) => s + v * u[i], 0);
      r.forEach((v, i) => (next[i] += d * v));
    }
    for (const t of turning) {
      const d = next.reduce((s, v, i) => s + v * t[i], 0);
      t.forEach((v, i) => (next[i] -= d * v));
    }
    const size = Math.hypot(...next);
    u = next.map((v) => v / size);
  }
  turning.push(Float32Array.from(u));
}
writeFileSync(join(root, "frontend/src/capture/table.json"), JSON.stringify({ canon: base64(canon), turning: turning.map(base64), heads }, null, 0).replace(/("heads":\{|\},)/g, "$1\n") + "\n");
console.log(Object.keys(heads).length, "heads measured,", bytes, "values;", Object.entries(heads).filter(([, r]) => Object.keys(r).length < 12).map(([n]) => n).join(" ") || "all with 12 shapes or more");
