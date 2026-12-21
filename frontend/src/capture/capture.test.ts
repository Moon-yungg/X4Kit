// The face recorder without a camera: the mapping on synthetic movements and on landmarks the tracker gave for a game head
// with known shapes on (fixture.json, from scripts/re/capture/samples.js), the filter, the timeline's edits and the files
import { describe, expect, it } from "vitest";
import { arkit, readCsv, writeCsv } from "./arkit";
import { featureCount, moved, placed } from "./features";
import { arkitOf, readGltf, writeGlb } from "./files";
import fixture from "./fixture.json";
import { canon, FaceMapping, isMeasured, response, targets, tidy, toMix } from "./mapping";
import { fromNamed } from "./session";
import { movable, shapeKind } from "./shapes";
import { Mixer, OneEuro, smooth } from "./solve";
import { apply, dress, defaultSettings, resample, sample, type Curves } from "./timeline";

describe("the game's shape names", () => {
  it("are read by what they do", () => {
    expect(shapeKind("arf.arf_phon_AAAAAA")).toMatchObject({ key: "p:aa", sound: 4 });
    expect(shapeKind("TE.phon_n_ng_ch_j_dh_d_g_t")?.sound).toBe(32);
    expect(shapeKind("boron_head_low_phoneme_pinched")?.key).toBe("p:f");
    expect(shapeKind("arf.arf_emote_lf_smile")?.key).toBe("e:smile.left");
    expect(shapeKind("arm.emote_rt_inner_brow_up001")?.key).toBe("e:inner_brow_up.right");
    expect(shapeKind("arf.arf_emote_rt_outerbrow_up")?.key).toBe("e:outer_brow_up.right");
    expect(shapeKind("Ter_f_cau.mt_nose_size")).toBeNull();
  });
  it("keep both sides apart and leave the moods out where there are brows", () => {
    const kept = [...movable(["a.arf_emote_blink", "a.arf_emote_lf_blink", "a.arf_emote_rt_blink", "a.arf_emote_sadness", "a.arf_emote_inner_brow_up", "a.arf_phon_UW"]).values()].map((k) => k.key);
    expect(kept.sort()).toEqual(["e:blink.left", "e:blink.right", "e:inner_brow_up", "p:uw"]);
    expect([...movable(["T.mt_blink", "T.mt_sadness"]).values()].map((k) => k.key)).toContain("e:sadness");
  });
});

describe("the mixture", () => {
  it("finds known weights of synthetic shapes, none below zero", () => {
    const columns = [0, 1, 2].map((k) => Float32Array.from({ length: 40 }, (_, i) => Math.sin(i * (k + 1)) + (i === k ? 2 : 0)));
    const want = [0.6, 0, 0.3];
    const target = Float32Array.from({ length: 40 }, (_, i) => columns.reduce((s, c, k) => s + c[i] * want[k], 0));
    const got = new Mixer(columns, [0, 0, 0], 0).solve(target);
    got.forEach((v, k) => expect(v).toBeCloseTo(want[k], 3));
    expect(Math.min(...new Mixer(columns, [0, 0, 0], 0).solve(target.map((v) => -v)))).toBeGreaterThanOrEqual(0);
  });
  it("keeps all sounds together under one whole mouth", () => {
    const kinds = [{ key: "p:aa", sound: 4, region: "mouth" as const }, { key: "p:uw", sound: 128, region: "mouth" as const }, { key: "e:blink", region: "eyes" as const }];
    expect(Array.from(tidy(kinds, Float64Array.from([0.9, 0.9, 1.4])))).toEqual([0.5, 0.5, 1]);
  });
  it("turns a game head's tracked landmarks back into its mouth (fixture of the tracker)", () => {
    expect(isMeasured(fixture.head)).toBe(true);
    const list = targets(fixture.names, fixture.head), mapping = new FaceMapping(list), rest = placed(fixture.rest, canon);
    const look = (mix: Record<string, number>) => {
      const out = new Float32Array(featureCount);
      // (as measured on this head, also shapes the mapping leaves out: its blink and smile of both sides at once)
      for (const [k, w] of Object.entries(mix)) response(k, fixture.head)?.forEach((v, i) => (out[i] += v * w));
      return out;
    };
    let err = 0, all = 0;
    for (const m of fixture.mixed) {
      const want = Object.fromEntries(Object.entries(m.w).map(([n, w]) => [shapeKind(n)!.key, w as number]));
      const got = toMix(list, mapping.weights(moved(placed(m.p, canon), rest)));
      const mouth = (x: Record<string, number>) => Object.fromEntries(Object.entries(x).filter(([k]) => k.startsWith("p:") || k.startsWith("e:smile")));
      const a = look(mouth(want)), b = look(mouth(got));
      for (let i = 0; i < 56 * 3; ++i) (err += (a[i] - b[i]) ** 2), (all += a[i] ** 2);
    }
    expect(1 - err / all).toBeGreaterThan(0.85);  // what scripts/re/capture/evaluate.mjs measures on 1950 pictures: 0.96
  });
  it("sees no movement in the neutral face", () => {
    const rest = placed(fixture.rest, canon), mapping = new FaceMapping(targets(fixture.names, fixture.head));
    expect(Math.max(...mapping.weights(moved(rest, rest)))).toBe(0);
  });
});

describe("the filters", () => {
  it("calm the tremble and follow a step", () => {
    const f = new OneEuro(1.5, 6);
    let jitter = 0;
    for (let i = 0; i < 60; ++i) {
      const v = f.next(0.5 + (i % 2 ? 0.05 : -0.05), i / 30);
      if (i > 10) jitter = Math.max(jitter, Math.abs(v - 0.5));
    }
    expect(jitter).toBeLessThan(0.03);
    let v = 0;
    for (let i = 60; i < 75; ++i) v = f.next(1, i / 30);
    expect(v).toBeGreaterThan(0.95);
  });
  it("smooth a recorded curve without making it late", () => {
    const times = Float32Array.from({ length: 61 }, (_, i) => i / 30), step = Float32Array.from(times, (t) => (t >= 1 ? 1 : 0));
    const s = smooth(times, step, 2);
    expect(s[29]).toBeLessThan(0.5);  // the step stays where it was
    expect(s[30]).toBeGreaterThan(0.5);
    expect(s[20]).toBeLessThan(0.05);
  });
});

describe("the timeline", () => {
  const curves = (): Curves => resample(Array.from({ length: 31 }, (_, i) => i / 30), { a: Array.from({ length: 31 }, (_, i) => (i >= 10 && i < 20 ? 0.5 : 0)), b: new Array(31).fill(0.2) });
  it("scales, clears, moves, pulls and trims", () => {
    const c = curves();
    expect(apply(c, [{ op: "scale", keys: ["a"], from: 0, to: 31, by: 2 }]).values.a[15]).toBe(1);
    const cleared = apply(c, [{ op: "clear", keys: ["a"], from: 12, to: 18 }]).values.a;
    expect([cleared[11], cleared[14], cleared[19]]).toEqual([0.125, 0, 0.25]);  // (back up over three moments)
    const moved = apply(c, [{ op: "move", keys: ["a"], from: 10, to: 20, by: 5 }]).values.a;
    expect([moved[12], moved[22]]).toEqual([0, 0.5]);
    const pulled = apply(c, [{ op: "pull", key: "b", at: 15, value: 0.8, reach: 4 }]).values.b;
    expect(pulled[15]).toBeCloseTo(0.8);
    expect(pulled[25]).toBeCloseTo(0.2);
    const trimmed = apply(c, [{ op: "trim", from: 10, to: 20 }]);
    expect(trimmed.length).toBe(10);
    expect(trimmed.values.a[0]).toBe(0.5);
    expect(c.values.a[15]).toBe(0.5);  // the curves themselves stay as they were
  });
  it("lays strength over the recording, edits on top", () => {
    const dressed = dress(curves(), { ...defaultSettings, calm: 0, strength: { mouth: 0.5, eyes: 1, brows: 1, head: 1 } }, () => "mouth");
    expect(dressed.values.a[15]).toBeCloseTo(0.25);
    expect(sample(dressed.values.a, 0.5)).toBeCloseTo(0.25);
  });
});

describe("files of other programs", () => {
  it("glTF goes out and comes back", () => {
    const times = [0, 0.5, 1], values = [new Float32Array([0, 0.5]), new Float32Array([1, 0.25]), new Float32Array([0.5, 0])];
    const back = readGltf(writeGlb({ times, names: ["x4kit:p:aa", "eyeBlinkLeft"], values }));
    expect(back.names).toEqual(["x4kit:p:aa", "eyeBlinkLeft"]);
    expect(back.times).toEqual(times);
    expect(Array.from(back.values[1])).toEqual([1, 0.25]);
    expect(Object.keys(fromNamed(back.times, back.names, back.values)!.values)).toEqual(["p:aa"]);
    expect(() => readGltf(new TextEncoder().encode("{}"))).toThrow("gltf.nothing");
    expect(() => readGltf(new Uint8Array([0x67, 0x6c, 0x54, 0x46, 2, 0, 0, 0, 99, 0, 0, 0, 255, 255, 255, 0, 0x4a, 0x53, 0x4f, 0x4e]))).toThrow("gltf.broken");
  });
  it("glTF with ARKit names is taken as ARKit", () => {
    const names = [...arkit], values = [new Float32Array(52).fill(0.1), new Float32Array(52).fill(0.2)];
    const take = arkitOf(readGltf(writeGlb({ times: [0, 1], names, values })));
    expect(take?.values[1][17]).toBeCloseTo(0.2);  // jawOpen
  });
  it("CSV as Live Link Face writes it", () => {
    const take = { times: [0, 1 / 60, 2 / 60], values: [0, 1, 2].map((i) => Float32Array.from({ length: 52 }, (_, k) => (k === 17 ? i / 2 : 0))), head: [[0, 0, 0], [0.1, 0, 0], [0.2, -0.1, 0]] as [number, number, number][] };
    const text = writeCsv(take);
    expect(text.split("\r\n")[0].split(",").slice(0, 3)).toEqual(["Timecode", "BlendShapeCount", "EyeBlinkLeft"]);
    const back = readCsv(text);
    back.times.forEach((t, i) => expect(t).toBeCloseTo(take.times[i], 3));
    expect(back.values[2][17]).toBeCloseTo(1);
    expect(back.head[2][1]).toBeCloseTo(-0.1);
    expect(() => readCsv("Timecode,Foo\n1,2")).toThrow("csv.names");
  });
});
