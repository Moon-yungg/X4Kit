// The 52 face values of Apple's ARKit, as phone apps record them and as MediaPipe's face tracker names them (lower camel
// case there, without tongueOut). Left is the person's own left in all of them. Live Link Face writes them as CSV
export const arkit = [
  "eyeBlinkLeft", "eyeLookDownLeft", "eyeLookInLeft", "eyeLookOutLeft", "eyeLookUpLeft", "eyeSquintLeft", "eyeWideLeft",
  "eyeBlinkRight", "eyeLookDownRight", "eyeLookInRight", "eyeLookOutRight", "eyeLookUpRight", "eyeSquintRight", "eyeWideRight",
  "jawForward", "jawRight", "jawLeft", "jawOpen", "mouthClose", "mouthFunnel", "mouthPucker", "mouthRight", "mouthLeft",
  "mouthSmileLeft", "mouthSmileRight", "mouthFrownLeft", "mouthFrownRight", "mouthDimpleLeft", "mouthDimpleRight",
  "mouthStretchLeft", "mouthStretchRight", "mouthRollLower", "mouthRollUpper", "mouthShrugLower", "mouthShrugUpper",
  "mouthPressLeft", "mouthPressRight", "mouthLowerDownLeft", "mouthLowerDownRight", "mouthUpperUpLeft", "mouthUpperUpRight",
  "browDownLeft", "browDownRight", "browInnerUp", "browOuterUpLeft", "browOuterUpRight", "cheekPuff", "cheekSquintLeft",
  "cheekSquintRight", "noseSneerLeft", "noseSneerRight", "tongueOut",
] as const;
const index = new Map<string, number>(arkit.map((n, i) => [n.toLowerCase(), i]));
export const arkitIndex = (name: string) => index.get(name.replace(/^.*[.:]/, "").replace(/_/g, "").toLowerCase());

// the tracker's categories by name into ARKit's order ("_neutral" and what it lacks stay 0)
export function arkitScores(categories: readonly { categoryName: string; score: number }[]): Float32Array {
  const out = new Float32Array(arkit.length);
  for (const c of categories) {
    const i = arkitIndex(c.categoryName);
    if (i !== undefined) out[i] = c.score;
  }
  return out;
}

// ---- Live Link Face's CSV: Timecode, BlendShapeCount, the 52 with capitals, head and eyes as yaw, pitch, roll (radians) ----

export interface ArkitTake {
  times: number[];
  values: Float32Array[];     // 52 a moment
  head: [number, number, number][];  // yaw, pitch, roll; 0 where the file has none
}
const capital = (n: string) => n[0].toUpperCase() + n.slice(1);
const extra = ["HeadYaw", "HeadPitch", "HeadRoll", "LeftEyeYaw", "LeftEyePitch", "LeftEyeRoll", "RightEyeYaw", "RightEyePitch", "RightEyeRoll"];

// "hh:mm:ss:ff.fff": frames of an unknown rate, guessed from the largest frame number (24 to 60)
function timecodes(cells: string[]): number[] {
  const parts = cells.map((c) => /^(\d+):(\d+):(\d+)[:;.](\d+(?:\.\d+)?)$/.exec(c.trim()));
  const most = Math.max(0, ...parts.map((p) => (p ? Number(p[4]) : 0)));
  // (a take under a second says nothing: Live Link Face records at 60)
  const rate = most < 23 ? 60 : ([24, 25, 30, 50, 60].find((r) => most < r) ?? Math.ceil(most + 1));
  const raw = parts.map((p) => (p ? Number(p[1]) * 3600 + Number(p[2]) * 60 + Number(p[3]) + Number(p[4]) / rate : NaN));
  return raw.map((t) => t - raw[0]);
}

export function readCsv(text: string): ArkitTake {
  const lines = text.replace(/^\uFEFF/, "").split(/\r?\n/).filter((l) => l.trim());
  if (lines.length < 2) throw new Error("csv.empty");
  const head = lines[0].split(",").map((h) => h.trim());
  const columns = arkit.map((n) => head.findIndex((h) => h.toLowerCase() === n.toLowerCase()));
  if (columns.filter((c) => c >= 0).length < 10) throw new Error("csv.names");
  const turn = ["HeadYaw", "HeadPitch", "HeadRoll"].map((n) => head.findIndex((h) => h.toLowerCase() === n.toLowerCase()));
  const timeAt = head.findIndex((h) => /^time/i.test(h));
  const rows = lines.slice(1, 200001).map((l) => l.split(","));
  const seconds = timeAt >= 0 && /^\d+(\.\d+)?$/.test(rows[0][timeAt]?.trim() ?? "") ? rows.map((r) => Number(r[timeAt]) - Number(rows[0][timeAt])) : timeAt >= 0 ? timecodes(rows.map((r) => r[timeAt] ?? "")) : rows.map((_, i) => i / 60);
  const out: ArkitTake = { times: [], values: [], head: [] };
  rows.forEach((r, i) => {
    const t = seconds[i];
    if (!Number.isFinite(t) || (out.times.length && t <= out.times[out.times.length - 1])) return;
    out.times.push(t);
    out.values.push(Float32Array.from(columns, (c) => (c >= 0 ? Math.min(1, Math.max(0, Number(r[c]) || 0)) : 0)));
    out.head.push(turn.map((c) => (c >= 0 ? Number(r[c]) || 0 : 0)) as [number, number, number]);
  });
  if (out.times.length < 2) throw new Error("csv.empty");
  return out;
}

export function writeCsv(take: ArkitTake, fps = 60): string {
  const lines = [["Timecode", "BlendShapeCount", ...arkit.map(capital), ...extra].join(",")];
  const two = (n: number) => String(Math.floor(n)).padStart(2, "0");
  take.times.forEach((t, i) => {
    const frame = (t * fps) % fps;
    const code = `${two(t / 3600)}:${two((t / 60) % 60)}:${two(t % 60)}:${two(frame)}.${String(Math.round((frame % 1) * 1000)).padStart(3, "0")}`;
    const [yaw, pitch, roll] = take.head[i] ?? [0, 0, 0];
    lines.push([code, arkit.length, ...Array.from(take.values[i], (v) => +v.toFixed(5)), +yaw.toFixed(5), +pitch.toFixed(5), +roll.toFixed(5), 0, 0, 0, 0, 0, 0].join(","));
  });
  return lines.join("\r\n") + "\r\n";
}
