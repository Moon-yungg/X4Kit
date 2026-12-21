// A free recording as a clip of the animation pages (animation/clip.ts): the NPC's own shape names, and the head's turn
// as a track of "Bip01 Head" in its parent's axes, which needs the head bone's resting turn from the model
import type { MotionClip } from "../animation/clip";
import { fps, type Curves } from "./timeline";

type Q = [number, number, number, number];
const mul = (a: Q, b: Q): Q => [a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]];
const inv = (q: Q): Q => [-q[0], -q[1], -q[2], q[3]];

// the resting turn of a bone and of its parent in the whole model, from a .glb as base64
export function restOf(glb: string, bone: string): { local: Q; parent: Q } | null {
  const raw = Uint8Array.from(atob(glb), (c) => c.charCodeAt(0)), d = new DataView(raw.buffer);
  if (raw.length < 20) return null;
  const json = JSON.parse(new TextDecoder().decode(raw.subarray(20, 20 + d.getUint32(12, true)))) as { nodes?: { name?: string; rotation?: Q; children?: number[] }[] };
  const nodes = json.nodes ?? [], parent = new Map<number, number>();
  nodes.forEach((n, i) => n.children?.forEach((c) => parent.set(c, i)));
  const at = nodes.findIndex((n) => n.name === bone);
  if (at < 0) return null;
  let world: Q = [0, 0, 0, 1];
  for (let p = parent.get(at); p !== undefined; p = parent.get(p)) world = mul(nodes[p].rotation ?? [0, 0, 0, 1], world);
  return { local: nodes[at].rotation ?? [0, 0, 0, 1], parent: world };
}

export function clipOf(name: string, curves: Curves, names: (key: string) => string[], head: { local: Q; parent: Q } | null): MotionClip {
  const times = Float32Array.from({ length: curves.length }, (_, i) => i / fps);
  const morphs = Object.entries(curves.values).flatMap(([key, weights]) => names(key).map((morph) => ({ morph, times, weights })));
  const bones: MotionClip["bones"] = [];
  if (head && curves.turns) {
    const values = new Float32Array(curves.length * 4);
    for (let i = 0; i < curves.length; ++i) {
      // a turn T in the picture's axes is P^-1 T P in the parent's, before the bone's own
      const turn = Array.from(curves.turns.subarray(i * 4, i * 4 + 4)) as Q;
      values.set(mul(mul(mul(inv(head.parent), turn), head.parent), head.local), i * 4);
    }
    bones.push({ bone: "Bip01 Head", rotation: { times, values } });
  }
  return { name, duration: (curves.length - 1) / fps, fps, bones, morphs };
}
