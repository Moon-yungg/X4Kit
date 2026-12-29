import { describe, expect, it } from "vitest";
import { base64Of, wavOf } from "./recording";
import { sameValue } from "./model";

describe("recordings of names", () => {
  it("writes a wave file of one channel", () => {
    const wav = wavOf(new Float32Array([0, 1, -2, 0.5]));
    const v = new DataView(wav.buffer);
    expect(String.fromCharCode(...wav.slice(0, 4), ...wav.slice(8, 16))).toBe("RIFFWAVEfmt ");
    expect([v.getUint16(22, true), v.getUint32(24, true), v.getUint32(40, true), wav.length]).toEqual([1, 44100, 8, 52]);
    expect([v.getInt16(46, true), v.getInt16(48, true)]).toEqual([32767, -32767]);  // (louder than full: held there)
  });
  it("encodes more than one block", () => {
    const bytes = Uint8Array.from({ length: 70001 }, (_, i) => i % 251);
    expect(Buffer.from(base64Of(bytes), "base64").equals(Buffer.from(bytes))).toBe(true);
  });
  it("a recording alone is a change", () => {
    const a = { text: "{1,2}" };
    expect(sameValue(a, { ...a, voice: { "44": "" } })).toBe(false);
    expect(sameValue({ ...a, voice: { "44": "x" } }, { ...a, voice: { "44": "x" } })).toBe(true);
    expect(sameValue({ ...a, voice: { "44": "x" } }, { ...a, voice: { "49": "x" } })).toBe(false);
  });
});
