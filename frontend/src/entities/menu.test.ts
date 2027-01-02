import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";
import { entriesOf, kSlots, menus, onAPage } from "./menu";
import type { Kind } from "./model";

const kind = (id: string, area: string, more: Partial<Kind> = {}) => ({ id, area, label: id, plural: id + "s", glyph: "Cube", sections: [], ...more }) as unknown as Kind;
const named = Object.values(menus).flat().flatMap((e) => (typeof e === "string" ? [e] : e.kinds));

describe("the menus of the side bars", () => {
  it("name each kind once, and only what there is", () => {
    expect(new Set(named).size).toBe(named.length);
    const folder = join(__dirname, "..", "..", "..", "core", "src", "entities");
    const source = readdirSync(folder).filter((f) => f.endsWith(".cpp")).map((f) => readFileSync(join(folder, f), "utf8")).join("\n");
    for (const id of [...named, ...onAPage]) expect(source.includes(`"${id}"`), id).toBe(true);
  });
  it("give an entry no more lists than are read", () => {
    for (const e of Object.values(menus).flat()) if (typeof e !== "string") {
      expect(e.kinds.length, e.id).toBeLessThanOrEqual(kSlots);
      for (const f of e.folded ?? []) expect(e.kinds, e.id).toContain(f);
    }
  });
  it("lose no kind: one that is named nowhere comes last", () => {
    const list = entriesOf("economy", [kind("strange", "economy"), kind("lootbasket", "economy"), kind("droplist", "economy"), kind("ware", "economy"), kind("ship", "ships"), kind("below", "economy", { under: "ware" })]);
    expect(list.map((e) => [e.id, e.label, e.kinds.length])).toEqual([["ware", "wares", 1], ["droplist", "Loot", 2], ["strange", "stranges", 1]]);
    expect(list[1].glyph.id).toBe("droplist");
  });
});
