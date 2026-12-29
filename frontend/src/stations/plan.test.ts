import { describe, expect, it } from "vitest";
import { rotate, type Quat } from "../angles";
import { textValue, type Row } from "../entities/model";
import { added, copied, docked, dockedElsewhere, duplicated, freePoints, groupTurned, hangingAt, infoOf, keyOf, meets, mirrored, movedByHand, otherSide, placeOf, quarterTurned, withPlace, without, withoutAll, worldOf, type Infos, type Point, type Snap } from "./plan";

const h = Math.SQRT1_2;
const snap = (name: string, at: Point, turn: Quat, tags = "snap"): Snap => ({ name, tags, at, turn });
// a box of 200 m: ahead, astern, right, up
const infos: Infos = {
  box: { class: "storage", name: "Box", points: [snap("Front", [0, 0, 100], [0, 0, 0, 1]), snap("Back", [0, 0, -100], [0, 1, 0, 0]), snap("Right", [100, 0, 0], [0, h, 0, h]), snap("Up", [0, 100, 0], [-h, 0, 0, h])] },
  venture: { class: "ventureplatform", name: "V", points: [snap("a", [0, 0, 50], [0, 0, 0, 1], "snap venture")] },
};
const row = (r: Record<string, string>): Row => Object.fromEntries(Object.entries(r).map(([k, v]) => [k, textValue(v)]));
const near = (a: readonly number[], b: readonly number[]) => a.forEach((v, i) => expect(v).toBeCloseTo(b[i], 2));
const joined = (rows: Row[]) => rows.filter((r) => r.to?.text).every((r) => {
  const at = rows.find((x) => keyOf(x) === r.to.text)!, point = (x: Row, name: string) => worldOf(placeOf(x), infoOf(x, infos)!.points.find((p) => p.name.toLowerCase() === name.toLowerCase())!);
  return meets(point(r, r.connection.text), point(at, r.to_connection.text));
});
const free = (rows: Row[], name: string) => freePoints(rows, infos).find((f) => `${f.module}|${f.point.name}` === name)!;
const start = () => added([], "Box", "Box", null, infos);

describe("station plans", () => {
  it("reads how the game turns a module and writes it back", () => {
    near(rotate(placeOf(row({ pitch: "90" })).turn, [0, 0, 1]), [0, 1, 0]);  // the same as the core's test
    near(rotate(placeOf(row({ roll: "90" })).turn, [0, 1, 0]), [1, 0, 0]);
    const turned: Record<string, string>[] = [{ yaw: "-90.58969" }, { yaw: "20", pitch: "-35", roll: "140" }, { pitch: "90", yaw: "30" }];
    for (const r of turned) {
      const at = placeOf(row({ ...r, x: "1.5", z: "-2" })), again = placeOf(withPlace(row({ index: "1" }), at));
      near(again.at, at.at);
      for (const v of [[0, 0, 1], [0, 1, 0]]) near(rotate(again.turn, v), rotate(at.turn, v));
    }
    expect(withPlace({}, { at: [0, 0, 0], turn: [0, 0, 0, 1] }).yaw.text).toBe("");
  });
  it("docks a module upright, point at point", () => {
    let rows = start();
    rows = added(rows, "box", "Box", free(rows, "1|Right"), infos);
    near(placeOf(rows[1]).at, [200, 0, 0]);
    near(rotate(placeOf(rows[1]).turn, [0, 1, 0]), [0, 1, 0]);
    expect(rows[1].to.text + rows[1].to_connection.text).toBe("1right");
    rows = added(rows, "box", "Box", free(rows, "1|Up"), infos);
    expect(joined(rows)).toBe(true);
    for (const p of docked(infos.box!.points[2], free(rows, "1|Front").world)) expect(meets(worldOf(p, infos.box!.points[2]), free(rows, "1|Front").world)).toBe(true);
    expect(free(rows, "1|Right")).toBeUndefined();  // taken
    expect(added(rows, "venture", "V", free(rows, "1|Front"), infos)).toHaveLength(3);  // does not fit there
  });
  it("turns, changes sides and takes along what hangs there", () => {
    let rows = start();
    rows = added(rows, "box", "Box", free(rows, "1|Front"), infos);
    const side = freePoints(rows, infos).find((f) => f.module === "2")!;
    rows = added(rows, "box", "Box", side, infos);
    for (const step of [quarterTurned, otherSide, otherSide, quarterTurned]) {
      const next = step(rows, "2", infos);
      expect(joined(next)).toBe(true);
      expect(next).not.toEqual(rows);
      rows = next;
    }
    expect([...hangingAt(rows, "1")]).toEqual(["1", "2", "3"]);
  });
  it("lets go by hand and docks again when it comes near", () => {
    let rows = added(start(), "box", "Box", free(start(), "1|Front"), infos);
    const away = movedByHand(rows, "2", { at: [0, 0, 900], turn: placeOf(rows[1]).turn }, infos, 60);
    expect(away[1].to.text).toBe("");
    const back = movedByHand(away, "2", { at: [20, 10, 230], turn: placeOf(rows[1]).turn }, infos, 60);
    expect(back[1].to.text).toBe("1");
    near(placeOf(back[1]).at, [0, 0, 200]);
    rows = dockedElsewhere(back, "2", free(back, "1|Up"), infos);
    expect(rows[1].to_connection.text).toBe("up");
    expect(joined(rows)).toBe(true);
  });
  it("docks from afar only where it faces the point", () => {
    const tips: Infos = { ...infos, tip: { ...infos.box!, points: [infos.box!.points[0]] } };
    const at = free(start(), "1|Front"), rows = added(start(), "tip", "Tip", at, tips), was = placeOf(rows[1]);
    const away = (turn: Quat, by: number) => movedByHand(rows, "2", { at: [was.at[0], was.at[1], was.at[2] + by], turn }, tips, 400)[1].to.text;
    expect(away(was.turn, 300)).toBe("1");
    expect(away(was.turn, 500)).toBe("");
    const slant = [0, Math.sin(Math.PI / 6), 0, Math.cos(Math.PI / 6)] as Quat;  // 60 degrees off
    expect(away([was.turn[3] * slant[0], slant[1], 0, slant[3]], 300)).toBe("");
  });
  it("copies a module with what hangs at it", () => {
    let rows = added(start(), "box", "Box", free(start(), "1|Front"), infos);
    rows = added(rows, "box", "Box", freePoints(rows, infos).find((f) => f.module === "2")!, infos);
    const next = copied(rows, "2", free(rows, "1|Up"), infos);
    expect(next.map(keyOf)).toEqual(["1", "2", "3", "4", "5"]);
    expect(next.slice(0, 3)).toEqual(rows);
    expect([next[3].to.text, next[3].to_connection.text, next[4].to.text]).toEqual(["1", "up", "4"]);
    expect(joined(next)).toBe(true);
  });
  it("mirrors a module with what hangs at it to the other side", () => {
    let rows = added(start(), "box", "Box", free(start(), "1|Front"), infos);
    rows = added(rows, "box", "Box", freePoints(rows, infos).find((f) => f.module === "2")!, infos);
    const next = mirrored(rows, "2", "z", infos)!;
    expect(next).toHaveLength(5);
    near(placeOf(next[3]).at, [0, 0, -200]);
    expect([next[3].to.text, next[3].to_connection.text, next[4].to.text]).toEqual(["1", "back", "4"]);
    expect(joined(next)).toBe(true);
    const a = placeOf(rows[2]).at;
    near(placeOf(next[4]).at, [a[0], a[1], -a[2]]);
    // in the middle, or where there is one already, it is placed all the same: the clash is said beside the station
    for (const [from, axis] of [[rows, "x"], [next, "z"]] as const) {
      const twice = mirrored(from, "2", axis, infos)!;
      expect(twice.length).toBe(from.length + 2);
      expect(new Set(twice.filter((r) => r.to.text).map((r) => `${r.to.text}|${r.to_connection.text}`)).size).toBe(twice.filter((r) => r.to.text).length);
    }
    expect(mirrored(start(), "1", "x", infos)).toBeNull();
  });
  describe("several modules at once", () => {
    // 1 with 2 ahead of it, 3 ahead of that, and 4 above 1
    const line = () => {
      let rows = added(start(), "box", "Box", free(start(), "1|Front"), infos);
      const ahead = freePoints(rows, infos).filter((f) => f.module === "2").reduce((a, b) => (b.world.at[2] > a.world.at[2] ? b : a));
      rows = added(rows, "box", "Box", ahead, infos);
      return added(rows, "box", "Box", free(rows, "1|Up"), infos);
    };
    const at = (rows: Row[], key: string) => placeOf(rows.find((r) => keyOf(r) === key)!), group = (...keys: string[]) => new Set(keys);
    it("moves the chosen ones and leaves behind what else hangs there", () => {
      const rows = line(), to = { ...at(rows, "2"), at: [3000, 0, 200] as Point };
      const next = movedByHand(rows, "2", to, infos, 60, group("2", "4"));
      near(at(next, "2").at, [3000, 0, 200]);
      near(at(next, "4").at, [at(rows, "4").at[0] + 3000, at(rows, "4").at[1], at(rows, "4").at[2]]);
      expect(at(next, "3")).toEqual(at(rows, "3"));
      expect(next.map((r) => r.to.text).join("")).toBe("");
    });
    it("docks with any of them, and the joints inside stay", () => {
      const rows = line(), gone = movedByHand(rows, "2", { ...at(rows, "2"), at: [3000, 0, 200] }, infos, 0, group("2", "3"));
      expect(gone.map((r) => r.to.text)).toEqual(["", "", "2", "1"]);
      // module 3 comes near the front of 1, turned about: 2 is then further out
      const three = at(gone, "3"), back = movedByHand(gone, "3", { at: [10, 5, 210], turn: [three.turn[2], three.turn[3], -three.turn[0], -three.turn[1]] as Quat }, infos, 60, group("2", "3"));
      expect(joined(back)).toBe(true);
      expect(back.filter((r) => r.to.text).length).toBe(3);
      expect([...hangingAt(back, "1")].sort()).toEqual(["1", "2", "3", "4"]);
    });
    it("duplicates them beside, where nothing else is", () => {
      const rows = line(), next = duplicated(rows, group("2", "3"), infos);
      expect(next.map(keyOf)).toEqual(["1", "2", "3", "4", "5", "6"]);
      expect(next.slice(4).map((r) => r.to.text)).toEqual(["", "5"]);
      expect(joined(next)).toBe(true);
      expect(at(next, "5").at[0]).toBeGreaterThanOrEqual(at(rows, "2").at[0] + 500);
      const third = duplicated(next, group("2", "3"), infos);  // the right side is taken now
      expect(at(third, "7").at[0]).toBeLessThan(at(rows, "2").at[0]);
    });
    it("turns, copies, mirrors and removes them", () => {
      const rows = line(), turned = groupTurned(rows, "2", group("2", "3"), infos), middle = (l: Row[]) => at(l, "2").at.map((v, i) => (v + at(l, "3").at[i]) / 2);
      near(middle(turned), middle(rows));
      expect(joined(turned)).toBe(true);
      const copy = copied(rows, "3", free(rows, "1|Right"), infos, group("2", "3"));
      expect(copy).toHaveLength(6);
      expect(joined(copy)).toBe(true);
      expect(copy.slice(4).filter((r) => r.to.text).length).toBe(2);
      const other = mirrored(rows, "3", "z", infos, group("2", "3"))!;
      expect(joined(other)).toBe(true);
      expect(other.slice(4).every((r) => r.to.text)).toBe(true);
      expect(withoutAll(rows, ["1", "3"]).map(keyOf)).toEqual(["2", "4"]);
    });
  });
  it("takes out one module and leaves the others where they are", () => {
    let rows = added(start(), "box", "Box", free(start(), "1|Front"), infos);
    rows = without(rows, "1");
    expect(rows).toHaveLength(1);
    expect(rows[0].to.text + rows[0].connection.text).toBe("");
    near(placeOf(rows[0]).at, [0, 0, 200]);
    expect(keyOf(added(rows, "box", "Box", null, infos)[1])).toBe("3");  // no number twice
  });
});
