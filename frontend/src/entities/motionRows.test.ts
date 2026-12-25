import { describe, expect, it } from "vitest";
import type { Row, Value } from "./model";
import { asGame, differs, movements, shiftOf, three, withSeconds, withShift, withTurn } from "./motionRows";

const row = (cells: Record<string, string>): Row => Object.fromEntries(Object.entries(cells).map(([k, text]) => [k, { text }]));
const ship = (): Value => ({ text: "", rows: [
  row({ name: "landinggears/anim_front", there: "1.97", back: "2", x: "0", y: "-0.628", z: "0", turn: "0 0 0" }),
  row({ name: "landinggears/anim_left", there: "1.97", back: "2", x: "0", y: "0", z: "0", turn: "0 0 25" }),
  row({ name: "loop/anim_dish", loop: "1", there: "8" }),
] });

describe("a ship's movements", () => {
  it("are grouped by what the game sets off together", () => {
    const m = movements(ship());
    expect(m.map((x) => [x.id, x.loop, x.there, x.back, x.parts.map((p) => p.name)])).toEqual([
      ["landinggears", false, 1.97, 2, ["anim_front", "anim_left"]], ["loop", true, 8, null, ["anim_dish"]]]);
    expect(movements(undefined)).toEqual([]);
  });
  it("take one time for all parts, and a way for each", () => {
    let v = withSeconds(ship(), "landinggears", "there", 5);
    v = withShift(v, "landinggears", "anim_front", [0, -1.25, 0]);
    v = withTurn(v, "landinggears", "anim_left", [0, -0, 40.004]);
    expect(v.rows!.map((r) => r.there?.text)).toEqual(["5", "5", "8"]);
    expect(shiftOf(v.rows![0])).toEqual([0, -1.25, 0]);
    expect(v.rows![1].turn?.text).toBe("0 0 40");
    expect(three(v.rows![1].turn?.text)).toEqual([0, 0, 40]);
    expect(three("1 2")).toEqual([0, 0, 0]);
  });
  it("go back to the game's, whole or part by part", () => {
    const game = ship(), v = withShift(withSeconds(ship(), "landinggears", "back", 9), "landinggears", "anim_front", [1, 1, 1]);
    expect(differs(v.rows![0], game.rows![0])).toBe(true);
    const part = asGame(v, game, "landinggears", "anim_front");
    expect(shiftOf(part.rows![0])).toEqual([0, -0.628, 0]);
    expect(part.rows![0].back?.text).toBe("9");
    expect(asGame(v, game, "landinggears")).toEqual(game);
  });
});
