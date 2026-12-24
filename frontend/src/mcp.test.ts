// host/mcp_methods.cpp lists every request an AI program may send: none of the host's may be missing without a reason
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";

const host = join(__dirname, "../../host");
// what makes no sense without the page or belongs to the user alone
const left = ["dialog.pickFile", "dialog.pickFolder", "capture.allow", "capture.export", "film.open", "files.icon", "settings.set", "settings.systemAccent",
  "blender.open", "blender.look", "update.state", "update.check", "update.download", "update.cancel", "update.prepare"];

describe("requests for AI programs", () => {
  it("lists every request of the host", () => {
    const listed = [...readFileSync(join(host, "mcp_methods.cpp"), "utf8").matchAll(/^\s*\{"([a-zA-Z.]+)"/gm)].map((m) => m[1]);
    const known = new Set<string>();
    for (const f of readdirSync(host).filter((f) => f.endsWith(".cpp") && !f.startsWith("mcp")))
      for (const m of readFileSync(join(host, f), "utf8").matchAll(/method [!=]= "([a-z]+\.[a-zA-Z]+)"/g)) if (!m[1].startsWith("editor.")) known.add(m[1]);
    expect([...known].filter((m) => !listed.includes(m) && !left.includes(m))).toEqual([]);
    expect(listed.filter((m) => !known.has(m) && m !== "map.get")).toEqual([]);
  });
});
