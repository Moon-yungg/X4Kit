import { expect, test } from "vitest";
import { edgesOf, heldBy, readParts, type MeshData, type Part } from "./modelScene";

const buffer = (a: Float32Array | Int8Array | Uint32Array) => a.buffer as ArrayBuffer;
const box = (from: number, to: number) => ({ min: [from, 0, 0] as [number, number, number], max: [to, 1, 0] as [number, number, number] });

test("a repeated part draws the first one's range and costs no memory", () => {
  const own: Part = { name: "bay", first: 0, count: 3, vertices: 3, triangles: 1, groups: [], bounds: box(0, 1) };
  const again: Part = { ...own, bounds: box(10, 11), like: 0, place: { at: [10, 0, 0], turn: [0, 0, 0, 1] } };
  const parts = readParts({
    positions: buffer(new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0])), normals: buffer(new Int8Array(12)), indices: buffer(new Uint32Array([0, 1, 2])),
    uvs: buffer(new Float32Array(6)), uvs2: null, colors: null, masks: null, vertices: 3, triangles: 1, bounds: box(0, 11), parts: [own, again], unit: "m", lod: 0, reduced: false,
  } satisfies MeshData);
  expect(parts[1].buffers).toBe(parts[0].buffers);
  expect(parts[1].shape).toEqual(box(0, 1));  // where it lies in the buffers, not where it is seen
  expect(parts[1].bounds).toEqual(box(10, 11));
  expect(heldBy(parts)).toBe(3);
  expect(heldBy([...parts, ...parts])).toBe(3);
});

test("a wireframe has each edge once, and one buffer for all parts", () => {
  // two triangles with an edge in common, and a third apart; the first range is asked for twice (a repeated part)
  const { index, ranges } = edgesOf([0, 1, 2, 2, 1, 3, 4, 5, 6], [{ first: 0, count: 6 }, { first: 6, count: 3 }, { first: 0, count: 6 }]);
  expect(ranges.get("0/6")).toEqual([0, 10]);
  expect(ranges.get("6/3")).toEqual([10, 6]);
  expect([...index.array]).toEqual([0, 1, 0, 2, 1, 2, 1, 3, 2, 3, 4, 5, 4, 6, 5, 6]);
  expect(edgesOf([0, 1, 2], [{ first: 2, count: 9 }]).index.count).toBe(0);
});
