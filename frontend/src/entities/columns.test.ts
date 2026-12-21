import { describe, expect, it } from "vitest";
import { cellEditable, columnsOf, filterRows, sortRows, startColumns, type TableRow } from "./columns";
import type { Field, Kind } from "./model";

const field = (key: string, type: Field["type"], more: Partial<Field> = {}): Field => ({ key, type, label: key, path: "", ...more });
const kind = {
  id: "ship", compare: ["hull", "gone", "maker"],
  sections: [
    { id: "a", label: "", widget: "", fields: [field("name", "name"), field("maker", "ref"), field("tags", "tags"), field("type", "text", { readonly: true })] },
    { id: "b", label: "", widget: "stats", fields: [field("hull", "number")] },
    { id: "c", label: "", widget: "place", fields: [field("place", "text")] },
    { id: "d", label: "", widget: "startship", fields: [field("ship", "ref")] },
    { id: "e", label: "", widget: "recipes", fields: [field("production", "rows")] },
  ],
} as unknown as Kind;
const row = (id: string, hull: string, maker = ""): TableRow => ({ summary: { id, name: id.toUpperCase() }, values: { hull: { text: hull }, maker: { text: maker, display: maker && `The ${maker}` } } });
const text = (r: TableRow, key: string) => (key === "name" ? r.summary.name : r.values[key]?.display || r.values[key]?.text || "");

describe("the table of a kind", () => {
  it("takes plain fields as columns and begins with the kind's own", () => {
    expect(columnsOf(kind).map((c) => c.field.key + (c.editable ? "" : "!"))).toEqual(["maker", "type!", "hull", "place!"]);
    expect(startColumns(kind)).toEqual(["hull", "maker"]);
    expect(startColumns({ ...kind, compare: [] })).toEqual(["maker", "type", "hull", "place"]);
  });
  it("edits no property the entity does not have", () => {
    const hull = columnsOf(kind).find((c) => c.field.key === "hull")!;
    expect(cellEditable(hull, row("a", "5"))).toBe(true);
    expect(cellEditable(hull, row("a", ""))).toBe(false);
  });
  it("sorts numbers by value and what has none last, up and down", () => {
    const rows = [row("a", "900"), row("b", ""), row("c", "1000"), row("d", "0")];
    const ids = (down: boolean) => sortRows(rows, { key: "hull", down }, columnsOf(kind), text).map((r) => r.summary.id).join("");
    expect(ids(false)).toBe("dacb");
    expect(ids(true)).toBe("cadb");
  });
  it("sorts and filters by what is shown", () => {
    const rows = [row("a", "1", "teladi"), row("b", "2", "argon"), row("c", "3")];
    expect(sortRows(rows, { key: "maker", down: false }, columnsOf(kind), text).map((r) => r.summary.id).join("")).toBe("bac");
    expect(filterRows(rows, "the ARGON", ["maker"], text).map((r) => r.summary.id)).toEqual(["b"]);
    expect(filterRows(rows, "argon", ["hull"], text)).toEqual([]);  // (a column that is not there does not count)
  });
});
