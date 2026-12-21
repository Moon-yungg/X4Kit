// @vitest-environment node
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { describe, expect, it } from "vitest";
import { licenseFiles, nativeComponents, npmComponents, packageFolder } from "../licenses";

describe("the licences of what ships", () => {
  it("find a module's package", () => {
    expect(packageFolder("D:\\x\\node_modules\\@tanstack\\virtual-core\\dist\\index.js")).toBe("D:/x/node_modules/@tanstack/virtual-core");
    expect(packageFolder("\0D:/x/node_modules/react/index.js?commonjs-module")).toBe("D:/x/node_modules/react");
    expect(packageFolder("\0vite/preload-helper.js")).toMatch(/node_modules[\\/]vite$/);
    expect(packageFolder("D:/x/src/App.tsx")).toBeNull();
  });
  it("stop the build when one is missing", () => {
    const dir = mkdtempSync(join(tmpdir(), "x4kit-licenses-"));
    try {
      writeFileSync(join(dir, "package.json"), JSON.stringify({ name: "x", version: "1.0.0", license: "MIT" }));
      expect(() => npmComponents([dir])).toThrow(/no licence file/);
      mkdirSync(join(dir, "LICENSES"));  // a folder is no text (nlohmann/json has one)
      writeFileSync(join(dir, "NOTICE.txt"), "n");
      expect(() => licenseFiles(dir)).toThrow(/no licence file/);
      writeFileSync(join(dir, "LICENSE"), " \n");
      expect(() => npmComponents([dir])).toThrow(/is empty/);
      writeFileSync(join(dir, "LICENSE"), "free");
      expect(npmComponents([dir])[0]).toMatchObject({ name: "x", version: "1.0.0", text: expect.stringMatching(/^free\n[^]*\nn$/) });
      expect(() => nativeComponents(undefined)).toThrow(/X4KIT_WEBVIEW2/);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });
});
