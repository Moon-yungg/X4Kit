import type { SerializedDockview } from "dockview-react";
import { describe, expect, it } from "vitest";
import { comesBack, pruned } from "./session";

const known = (c: string) => ["start", "entity", "file", "map", "newship", "facerecorder", "newcharacter"].includes(c);
const leaf = (id: string, views: string[], activeView: string) => ({ type: "leaf", size: 1, data: { id, views, activeView } });
const layout = (root: unknown[], ids: string[], activeGroup: string) =>
  ({ grid: { root: { type: "branch", size: 1, data: root }, width: 2, height: 1, orientation: "HORIZONTAL" },
    panels: Object.fromEntries(ids.map((id) => [id, { id, contentComponent: id.split(":")[0], params: { id, file: { size: 3 } } }])), activeGroup }) as unknown as SerializedDockview;

describe("the tabs after a restart", () => {
  it("leaves out empty forms, the camera and pages this version does not have", () => {
    expect(["start", "entity:ware:ice", "newship:mine", "file:libraries/wares.xml"].every((d) => comesBack(d, known))).toBe(true);
    expect(["newship:new", "facerecorder", "facerecorder:1,2", "newcharacter:x", "gone:1"].some((d) => comesBack(d, known))).toBe(false);
  });
  it("keeps the split, puts another tab in front and keeps ids only", () => {
    const l = pruned(layout([leaf("1", ["map", "newship:new"], "newship:new"), leaf("2", ["entity:ware:ice"], "entity:ware:ice")], ["map", "newship:new", "entity:ware:ice"], "2"), (d) => comesBack(d, known))!;
    expect((l.grid.root.data as { data: unknown }[]).map((x) => x.data)).toEqual([{ id: "1", views: ["map"], activeView: "map" }, { id: "2", views: ["entity:ware:ice"], activeView: "entity:ware:ice" }]);
    expect(Object.values(l.panels).map((p) => p.params)).toEqual([{ id: "map" }, { id: "entity:ware:ice" }]);
    expect(l.activeGroup).toBe("2");
  });
  it("drops a side with nothing left, and the whole when that was all", () => {
    const l = pruned(layout([leaf("1", ["facerecorder"], "facerecorder"), leaf("2", ["map"], "map")], ["facerecorder", "map"], "1"), (d) => comesBack(d, known))!;
    expect(l.grid.root.data).toHaveLength(1);
    expect(l.activeGroup).toBe("2");
    expect(pruned(layout([leaf("1", ["newship:new"], "newship:new")], ["newship:new"], "1"), (d) => comesBack(d, known))).toBeNull();
  });
});
