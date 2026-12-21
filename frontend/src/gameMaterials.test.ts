import { describe, expect, it } from "vitest";
import { Matrix3, Vector3 } from "three";
import { GameMaterials, keyed, moveMatrix, texturesOf, type MaterialData } from "./gameMaterials";

const material = (more: Partial<MaterialData>): MaterialData => ({ kind: "solid", shader: "p1_complex_surface.fx", maps: {}, values: {}, colors: {}, ...more });

describe("moving texture coordinates", () => {
  const move = { set: 0, start: 1, end: 10, u: [[0, 0], [10, 3]] as [number, number][], v: [], turn: [], tileU: [], tileV: [] };
  const at = (seconds: number) => moveMatrix(move, seconds, new Matrix3()).elements;  // column by column
  it("runs a loop without a jump: its last frame is its first", () => {
    expect(at(0)[6]).toBeCloseTo(0);
    expect(at(5 / 30)[6]).toBeCloseTo(1.5);
    expect(at(10 / 30)[6]).toBeCloseTo(0);  // 3 whole pictures on
    expect(at(-1 / 30)[6]).toBeCloseTo(2.7);
    expect([at(0)[0], at(0)[4], at(0)[7]]).toEqual([1, 1, 0]);
  });
  it("tiles and turns around the middle", () => {
    const m = moveMatrix({ ...move, u: [], tileU: [[0, 2]], turn: [[0, Math.PI / 2]] }, 0, new Matrix3());
    const p = new Vector3(0.5, 0.5, 1).applyMatrix3(m);
    expect([p.x, p.y]).toEqual([expect.closeTo(0.5), expect.closeTo(0.5)]);
  });
  it("reads keys straight between them", () => {
    expect([keyed([], 3, 7), keyed([[2, 1], [4, 5]], 0, 0), keyed([[2, 1], [4, 5]], 3, 0), keyed([[2, 1], [4, 5]], 9, 0)]).toEqual([7, 1, 3, 5]);
  });
});

describe("game materials", () => {
  const maps = { diffuse_map: "d.gz", normal_map: "n.gz", height_map: "h.gz", color_dirt_map: "dirt.gz", diffuse_detail3d_map: "m.gz" };
  it("asks for the pictures its shader reads, colours apart from numbers", () => {
    expect(texturesOf(material({ maps }))).toEqual({
      diffuse_map: { file: "d.gz", color: true }, normal_map: { file: "n.gz", color: false }, color_dirt_map: { file: "dirt.gz", color: true },
    });
    expect(Object.keys(texturesOf(material({ maps, shader: "p2_complex_surface.fx" })))).toContain("height_map");
    expect(texturesOf(material({ maps, kind: "multimat" })).layers).toEqual({ file: "layers:m.gz", color: false });
    expect(Object.keys(texturesOf(material({ maps, kind: "light" })))).toEqual(["diffuse_map"]);
    expect(texturesOf(material({ maps, kind: "distortion" }))).toEqual({});
  });
  it("shows a material without pictures at once, one with pictures when they are there", () => {
    const m = new GameMaterials({ plain: material({}), late: material({ maps: { diffuse_map: "never.gz" } }), mark: material({ kind: "logo" }) });
    expect(m.refresh()).toBe(true);
    expect(m.get("plain")).not.toBeNull();
    expect(m.get("late")).toBeNull();
    expect(m.get("unknown")).toBeNull();
    expect(m.get("mark")!.visible).toBe(false);
    expect(m.progress()).toEqual({ ready: 2, all: 3 });
    expect(m.refresh()).toBe(false);
    // an owner brings a logo, whose picture has to come first, and a pattern
    m.setOwner({ faction: "f", hue: 0, brightness: 0, saturation: 0, metal: 0, smooth: 0, dirt: 0, extradirt: 0, pattern: "p.gz" }, "logo.gz");
    expect(m.wanted().map((w) => w.file)).toEqual(["never.gz", "logo.gz", "p.gz"]);
    expect(m.refresh()).toBe(false);
    expect(m.get("mark")).toBeNull();
    m.dispose();
    expect(m.get("plain")).toBeNull();
  });
});
