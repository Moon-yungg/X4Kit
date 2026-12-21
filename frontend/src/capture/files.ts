// A recording to and from other programs: glTF with a morph animation (Blender: shape keys on a small stand-in mesh) and
// CSV as Live Link Face writes it (arkit.ts). glTF carries the ARKit values when there are any and the game's shapes by
// their names; reading takes either
import { arkit, arkitIndex, type ArkitTake } from "./arkit.ts";

export interface MorphTake {
  times: number[];
  names: string[];
  values: Float32Array[];  // per moment, one per name
}

const enc = new TextEncoder(), dec = new TextDecoder();
const pad = (n: number) => (n + 3) & ~3;

export function writeGlb(take: MorphTake): Uint8Array {
  const n = take.names.length, frames = take.times.length;
  // one triangle that every target leaves where it is: what is wanted is the curves
  const parts: Float32Array[] = [new Float32Array([0, 0, 0, 0.01, 0, 0, 0, 0.01, 0]), new Float32Array(9), Float32Array.from(take.times), new Float32Array(frames * n)];
  take.values.forEach((v, i) => parts[3].set(v.subarray(0, n), i * n));
  let offset = 0;
  const views = parts.map((p) => {
    const v = { buffer: 0, byteOffset: offset, byteLength: p.byteLength };
    offset += pad(p.byteLength);
    return v;
  });
  const end = take.times[frames - 1] ?? 0;
  const json = {
    asset: { version: "2.0", generator: "X4Kit face recorder" },
    scene: 0, scenes: [{ nodes: [0] }], nodes: [{ name: "face", mesh: 0 }],
    meshes: [{ name: "face", weights: new Array(n).fill(0), extras: { targetNames: take.names }, primitives: [{ attributes: { POSITION: 0 }, targets: take.names.map(() => ({ POSITION: 1 })) }] }],
    buffers: [{ byteLength: offset }],
    bufferViews: views,
    accessors: [
      { bufferView: 0, componentType: 5126, count: 3, type: "VEC3", min: [0, 0, 0], max: [0.01, 0.01, 0] },
      { bufferView: 1, componentType: 5126, count: 3, type: "VEC3", min: [0, 0, 0], max: [0, 0, 0] },
      { bufferView: 2, componentType: 5126, count: frames, type: "SCALAR", min: [take.times[0] ?? 0], max: [end] },
      { bufferView: 3, componentType: 5126, count: frames * n, type: "SCALAR" },
    ],
    animations: [{ name: "face", samplers: [{ input: 2, output: 3, interpolation: "LINEAR" }], channels: [{ sampler: 0, target: { node: 0, path: "weights" } }] }],
  };
  const text = enc.encode(JSON.stringify(json)), jsonLength = pad(text.length), out = new Uint8Array(12 + 8 + jsonLength + 8 + offset), d = new DataView(out.buffer);
  d.setUint32(0, 0x46546c67, true);
  d.setUint32(4, 2, true);
  d.setUint32(8, out.length, true);
  d.setUint32(12, jsonLength, true);
  d.setUint32(16, 0x4e4f534a, true);
  out.fill(0x20, 20, 20 + jsonLength);
  out.set(text, 20);
  d.setUint32(20 + jsonLength, offset, true);
  d.setUint32(24 + jsonLength, 0x004e4942, true);
  parts.forEach((p, i) => out.set(new Uint8Array(p.buffer, p.byteOffset, p.byteLength), 28 + jsonLength + views[i].byteOffset));
  return out;
}

interface Gltf {
  meshes?: { extras?: { targetNames?: string[] }; primitives?: { targets?: unknown[] }[] }[];
  nodes?: { mesh?: number }[];
  accessors?: { bufferView?: number; byteOffset?: number; componentType: number; count: number; type: string; normalized?: boolean }[];
  bufferViews?: { buffer: number; byteOffset?: number; byteLength: number; byteStride?: number }[];
  buffers?: { uri?: string; byteLength: number }[];
  animations?: { samplers: { input: number; output: number }[]; channels: { sampler: number; target: { node?: number; path: string } }[] }[];
}

// the first morph animation of a .glb or a .gltf with its data inside; throws an Error whose message is a catalog key
export function readGltf(file: Uint8Array): MorphTake {
  const d = new DataView(file.buffer, file.byteOffset, file.byteLength);
  let json: Gltf, bin: Uint8Array | null = null;
  if (file.length >= 20 && d.getUint32(0, true) === 0x46546c67) {
    const length = d.getUint32(12, true);
    if (20 + length > file.length) throw new Error("gltf.broken");
    json = JSON.parse(dec.decode(file.subarray(20, 20 + length)));
    const at = 20 + pad(length);
    if (at + 8 <= file.length) bin = file.subarray(at + 8, Math.min(file.length, at + 8 + d.getUint32(at, true)));
  } else json = JSON.parse(dec.decode(file));
  const buffer = (i: number): Uint8Array => {
    const b = json.buffers?.[i];
    if (!b) throw new Error("gltf.broken");
    if (b.uri === undefined && bin) return bin;
    const m = /^data:[^,]*;base64,(.*)$/.exec(b.uri ?? "");
    if (!m) throw new Error("gltf.outside");
    return Uint8Array.from(atob(m[1]), (c) => c.charCodeAt(0));
  };
  const floats = (index: number): Float32Array => {
    const a = json.accessors?.[index];
    if (!a || a.bufferView === undefined || a.count > 1 << 24) throw new Error("gltf.broken");
    const v = json.bufferViews![a.bufferView], size = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4 }[a.type] ?? 1;
    const bytes = buffer(v.buffer), start = (v.byteOffset ?? 0) + (a.byteOffset ?? 0), kind = { 5126: 4, 5121: 1, 5123: 2, 5120: 1, 5122: 2 }[a.componentType] ?? 0;
    const stride = v.byteStride || size * kind, out = new Float32Array(a.count * size), view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    if (!kind || start + (a.count - 1) * stride + size * kind > bytes.length) throw new Error("gltf.broken");
    for (let i = 0; i < a.count; ++i)
      for (let k = 0; k < size; ++k) {
        const at = start + i * stride + k * kind;
        out[i * size + k] = a.componentType === 5126 ? view.getFloat32(at, true) : a.componentType === 5121 ? view.getUint8(at) / 255 : a.componentType === 5123 ? view.getUint16(at, true) / 65535
          : a.componentType === 5120 ? Math.max(-1, view.getInt8(at) / 127) : Math.max(-1, view.getInt16(at, true) / 32767);
      }
    return out;
  };
  for (const anim of json.animations ?? [])
    for (const ch of anim.channels) {
      if (ch.target.path !== "weights" || ch.target.node === undefined) continue;
      const mesh = json.meshes?.[json.nodes?.[ch.target.node]?.mesh ?? -1];
      const count = mesh?.primitives?.[0]?.targets?.length ?? 0;
      if (!mesh || !count) continue;
      const names = Array.from({ length: count }, (_, i) => mesh.extras?.targetNames?.[i] ?? `target ${i}`);
      const s = anim.samplers[ch.sampler];
      const times = Array.from(floats(s.input)), all = floats(s.output);
      // (cubic spline keeps a tangent before and after each value)
      const per = all.length / times.length, offset = per === count * 3 ? count : 0;
      if (per !== count && per !== count * 3) throw new Error("gltf.broken");
      return { times: times.map((t) => t - times[0]), names, values: times.map((_, i) => all.slice(i * per + offset, i * per + offset + count)) };
    }
  throw new Error("gltf.nothing");
}

// the ARKit part of a morph take, if it has one
export function arkitOf(take: MorphTake): ArkitTake | null {
  const columns = arkit.map((_, i) => take.names.findIndex((n) => arkitIndex(n) === i));
  if (columns.filter((c) => c >= 0).length < 10) return null;
  return { times: take.times, values: take.values.map((v) => Float32Array.from(columns, (c) => (c >= 0 ? v[c] : 0))), head: take.times.map(() => [0, 0, 0]) };
}
