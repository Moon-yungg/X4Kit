// A motion as the page plays it: tracks in glTF's space (right-handed, y up, metres), each bone relative to its parent,
// times in seconds. The host makes it of the game's .xsm and .xpm files (animation.clip); a recorder can build one itself.
// docs/EDITOR.md "Animations"

export interface Track {
  times: ArrayLike<number>;  // rising
  values: ArrayLike<number>;
}
export interface BoneTrack {
  bone: string;          // as the skeleton names it ("Bip01 Head"); case does not count
  rotation?: Track;      // x y z w per time
  position?: Track;      // x y z per time
}
export interface MorphTrack {
  morph: string;         // a face shape ("arf.arf_emote_blink"); case does not count
  times: ArrayLike<number>;
  weights: ArrayLike<number>;  // 0 at rest, 1 the whole shape
}
export interface MotionClip {
  name: string;
  duration: number;
  fps: number;
  bones: BoneTrack[];
  morphs: MorphTrack[];
}

// the key before `time` and how far it is to the next one
export function locate(times: ArrayLike<number>, time: number): [number, number] {
  let lo = 0, hi = times.length - 1;
  if (hi <= 0 || time <= times[0]) return [0, 0];
  if (time >= times[hi]) return [hi, 0];
  while (hi - lo > 1) {
    const mid = (lo + hi) >> 1;
    if (times[mid] <= time) lo = mid;
    else hi = mid;
  }
  return [lo, (time - times[lo]) / Math.max(1e-9, times[hi] - times[lo])];
}
export function sampleNumber(times: ArrayLike<number>, values: ArrayLike<number>, time: number): number {
  if (!times.length) return 0;
  const [i, f] = locate(times, time);
  return f ? values[i] + (values[i + 1] - values[i]) * f : values[i];
}

// numbers of the host: Float32, little-endian, in base64
export function floats(base64: string): Float32Array {
  const raw = atob(base64), b = new Uint8Array(raw.length);
  for (let i = 0; i < raw.length; ++i) b[i] = raw.charCodeAt(i);
  return new Float32Array(b.buffer, 0, b.length >> 2);
}
export interface PackedClip {
  name: string;
  duration: number;
  fps: number;
  bones: { bone: string; rotationTimes?: string; rotations?: string; positionTimes?: string; positions?: string }[];
  morphs: { morph: string; times: string; weights: string }[];
}
export function unpackClip(p: PackedClip): MotionClip {
  const track = (times?: string, values?: string) => (times && values ? { times: floats(times), values: floats(values) } : undefined);
  return {
    name: p.name, duration: p.duration, fps: p.fps,
    bones: p.bones.map((b) => ({ bone: b.bone, rotation: track(b.rotationTimes, b.rotations), position: track(b.positionTimes, b.positions) })),
    morphs: p.morphs.map((m) => ({ morph: m.morph, times: floats(m.times), weights: floats(m.weights) })),
  };
}
