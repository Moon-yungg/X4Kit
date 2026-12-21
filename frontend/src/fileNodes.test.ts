import { describe, expect, it } from "vitest";
import { treeNodes, type Listing } from "./fileNodes";

const listing = (dirs: string[], files: string[], at = ""): Listing => ({
  dirs: dirs.map((name) => ({ name, path: at + name })),
  files: files.map((name) => ({ name, path: at + name, size: 1, source: "01.cat", owner: "", patches: [] })),
});

describe("the file tree", () => {
  it("nests what is open and says what is still being read", () => {
    const listings = new Map<string, Listing | string>([["", listing(["md", "t", "maps"], ["version.dat"])], ["md", listing(["md"], ["setup.xml"], "md/")], ["maps", "refused"]]);
    const roots = treeNodes(listings, new Set(["md/", "t/", "maps/", "md/md/"]));
    expect(roots.map((n) => n.id)).toEqual(["md/", "t/", "maps/", "version.dat"]);
    expect(roots[0].children!.map((n) => n.id)).toEqual(["md/md/", "md/setup.xml"]);  // a folder named as its parent
    expect(roots[0].children![0].children).toMatchObject([{ id: "md/md//", dim: true }]);
    expect(roots[2].children).toMatchObject([{ label: "refused", dim: true }]);
  });
  it("leaves a closed folder's children out, read or not", () => {
    expect(treeNodes(new Map([["", listing(["md"], [])], ["md", listing([], ["a.xml"], "md/")]]), new Set())[0].children).toBeUndefined();
  });
});
