import { describe, expect, it } from "vitest";
import { rotate, rotationOf } from "../angles";
import { editsOf, facingMiddle, placeNow, pointNow, toSave, together, withThose, type SkyPart, type V3 } from "./model";

const part = (id: string, at: V3, parent = ""): SkyPart => ({ id, name: `part_${id}`, parent, group: id, kind: "planet", materials: [], at, turn: [0, 0, 0, 1], middle: at, radius: 10, moves: false, picture: false, look: {} });
const close = (a: readonly number[], b: readonly number[]) => a.forEach((v, i) => expect(v).toBeCloseTo(b[i], 4));

describe("a sky's parts", () => {
  const parts = [part("a", [100, 0, 0]), part("b", [100, 0, 50], "PART_A"), part("c", [0, 0, 0])];
  it("takes along what hangs on a part, whatever the case of the name", () => {
    expect([...withThose(parts, ["a"])]).toEqual(["a", "b"]);
    const quarter = rotationOf([90, 0, 0]);
    const now = placeNow(parts, { a: { at: [0, 10, 0], turn: quarter, scale: 1 } }, parts[1]);
    close(now.at, [50, 10, 0]);
    close(placeNow(parts, {}, parts[1]).at, [100, 0, 50]);
  });
  it("moves, turns and resizes several about one point", () => {
    const to = together(parts, {}, ["a", "b"], [100, 0, 0], [0, 5, 0], rotationOf([90, 0, 0]), 2);
    close(to.a.at, [100, 5, 0]);
    close(to.b.at, [200, 5, 0]);
    expect(to.b.scale).toBe(2);
    close(pointNow(parts[1], to.b, [100, 0, 51]), [202, 5, 0]);
  });
  it("turns a picture to the middle", () => {
    for (const at of [[0, 0, 5], [3, 4, -12], [-1, 0, 0]] as V3[]) close(rotate(facingMiddle(at), [0, 0, 1]), at.map((v) => v / Math.hypot(...at)));
  });
  it("hands on what is unsaved, without the places of what is removed", () => {
    const e = editsOf({ title: { text: "T" }, "place:a": { text: JSON.stringify({ at: [1, 2, 3], turn: [0, 0, 0, 1], scale: 1 }) }, "removed:a": { text: "1" }, "look:c": { text: '{"hue":20}' }, nostars: { text: "" } });
    expect(toSave(e)).toEqual({ title: "T", places: {}, removed: ["a"], looks: { c: { hue: 20 } }, pictures: {}, lights: {}, no_stars: false });
  });
});
