import { expect, test } from "vitest";
import { filled } from "./buffers";

test("buffers take the places an answer names", () => {
  const all = new Uint8Array([1, 2, 3, 4, 5, 6, 7, 8]).buffer;
  const answer: Record<string, unknown> = { positions: { at: 4, size: 2 }, normals: null, uvs: { at: 0, size: 0 }, parts: [{ name: "a", bounds: { min: [0], max: [1] } }], textures: [null, { format: "BC1", data: { at: 6, size: 2 } }] };
  filled(answer, all);
  expect([...new Uint8Array(answer.positions as ArrayBuffer)]).toEqual([5, 6]);
  expect((answer.uvs as ArrayBuffer).byteLength).toBe(0);
  expect(answer.normals).toBeNull();
  expect(answer.parts).toEqual([{ name: "a", bounds: { min: [0], max: [1] } }]);
  expect([...new Uint8Array((answer.textures as { data: ArrayBuffer }[])[1].data)]).toEqual([7, 8]);
  expect(() => filled({ x: { at: 4, size: 5 } }, all)).toThrow();
});
