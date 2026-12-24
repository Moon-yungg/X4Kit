import { readFileSync, readdirSync, statSync } from "node:fs";
import { join } from "node:path";
import { describe, expect, it } from "vitest";
import { languageList, setCatalog, t } from "./i18n";

// every UI string in every language. Two kinds of keys: dotted ids ("tree.results", in every catalog, {name}
// placeholders) and English sentences ("Save", "Open %1": their own English text, so en.json has none of them)
const root = join(__dirname, "..", "..");
const dir = join(root, "i18n", "locales");
const catalogs = Object.fromEntries(
  readdirSync(dir).map((f) => [f.replace(".json", ""), JSON.parse(readFileSync(join(dir, f), "utf8")) as Record<string, string>]),
);
const others = Object.entries(catalogs).filter(([lang]) => lang !== "en");
const placeholders = (s: string) => [...s.matchAll(/\{(\w+)\}|%\d/g)].map((m) => m[0]).sort().join(",");
const dotted = (key: string) => /^[a-z]\w*(\.\w+)+$/.test(key);

function files(folder: string, ends: string[]): string[] {
  return readdirSync(folder).flatMap((f) => {
    const p = join(folder, f);
    return statSync(p).isDirectory() ? files(p, ends) : ends.some((e) => f.endsWith(e)) && !f.includes(".test.") ? [p] : [];
  });
}
const literal = (s: string) => JSON.parse(`"${s.replace(/\\'/g, "'")}"`) as string;

// t("...") and t('...') of the page, the labels of tables that are translated where they are shown, and the L("...")
// texts of the entity descriptions
function used(): Map<string, string> {
  const keys = new Map<string, string>();
  for (const f of files(join(root, "frontend", "src"), [".ts", ".tsx"])) {
    const text = readFileSync(f, "utf8");
    for (const m of text.matchAll(/\bt\(\s*(?:"((?:[^"\\]|\\.)+)"|'((?:[^'\\]|\\.)+)')/g)) keys.set(literal(m[1] ?? m[2]), f);
    for (const m of text.matchAll(/\blabel: "((?:[^"\\]|\\.)+)"/g)) keys.set(literal(m[1]), f);
  }
  for (const f of files(join(root, "core", "src", "entities"), [".cpp", ".inc"]))
    for (const m of readFileSync(f, "utf8").matchAll(/\bL\("((?:[^"\\]|\\.)+)"\)/g)) keys.set(literal(m[1]), f);
  for (const f of ["core/src/mission.cpp", "core/src/mission_script.h", "core/src/mission_words.cpp", "core/src/mission_blocks.cpp", "core/src/mission_rewards.cpp", "core/src/script.cpp", "core/src/script_text.cpp", "core/src/schema.cpp", "core/src/character.cpp", "core/src/character_rig.cpp", "core/src/character_project.cpp", "core/src/character_parts.cpp", "core/src/character_shapes.cpp", "core/src/summary.cpp", "core/src/gltf.cpp", "host/characters.cpp", "core/src/motion_rig.cpp", "core/src/animation.cpp", "host/animations.cpp", "core/src/scene.cpp", "core/src/ship_fit.cpp", "core/src/ship_project.cpp", "core/src/shell.cpp", "core/src/ui_look.cpp", "core/src/ui_menu.cpp", "core/src/ui_panel.cpp", "core/src/gametest.cpp", "host/gametest.cpp", "core/src/ui_files.cpp", "host/ships.cpp", "host/updater.cpp", "core/src/map_edit.cpp", "core/src/entity.cpp", "core/src/files.cpp", "core/src/project.cpp", "core/src/extension.cpp", "core/src/project_text.cpp", "host/backend.cpp", "host/host_window.cpp", "linux/main.cjs", "linux/updates.cjs"].map((p) => join(root, p)))
    for (const m of readFileSync(f, "utf8").matchAll(/\bL\("((?:[^"\\]|\\.)+)"\)/g)) keys.set(literal(m[1]), f);
  for (const m of readFileSync(join(root, "frontend", "src", "missions", "templates.ts"), "utf8").matchAll(/\bL\("((?:[^"\\]|\\.)+)"\)/g)) keys.set(literal(m[1]), "templates.ts");
  for (const m of readFileSync(join(root, "frontend", "src", "scripts", "NewScript.tsx"), "utf8").matchAll(/\bL\("((?:[^"\\]|\\.)+)"\)/g)) keys.set(literal(m[1]), "NewScript.tsx");
  // chosen by a condition, so no literal t("...") names them
  for (const k of ["At war", "Hostile", "Neutral", "Friendly", "Allied", "Standard", "Recycling", "Closed loop", "Research"]) keys.set(k, "widgets.tsx");
  return keys;
}

describe("translation catalogs", () => {
  it("are there for each language that can be chosen, and hold the same texts", () => {
    expect(Object.keys(catalogs).sort()).toEqual(languageList.map((l) => l.id as string).sort());
    for (const [lang, c] of others) expect(Object.keys(c).sort(), lang).toEqual(Object.keys(catalogs.de).sort());
  });
  it("are clean UTF-8", () => {
    for (const lang of Object.keys(catalogs)) {
      const bytes = readFileSync(join(dir, `${lang}.json`)), text = bytes.toString("utf8");
      expect(Buffer.from(text, "utf8").equals(bytes), `${lang}: broken bytes`).toBe(true);
      // a byte order mark, replacement and control characters (C1 is what UTF-8 read as Latin-1 leaves), letters in two pieces
      const all = Object.values(catalogs[lang]).join("\n");
      expect(/[\uFEFF\uFFFD]/.test(text) || /[\u0000-\u0008\u000B-\u001F\u007F-\u009F]/.test(all), lang).toBe(false);
      expect(all.normalize("NFC") === all, `${lang}: not NFC`).toBe(true);
    }
  });
  it("are complete and keep placeholders", () => {
    for (const [lang, c] of others) {
      expect(Object.keys(c).filter(dotted).sort(), lang).toEqual(Object.keys(catalogs.en).filter(dotted).sort());
      for (const [k, v] of Object.entries(c)) {
        expect(placeholders(v), `${lang} ${k}`).toBe(placeholders(dotted(k) ? catalogs.en[k] : k));
        expect(v.trim().length, `${lang} ${k}`).toBeGreaterThan(0);
      }
    }
  });
  it("hold every key the code names", () => {
    const missing: string[] = [];
    for (const [k, f] of used())
      if (dotted(k)) {
        if (!(k in catalogs.en)) missing.push("en: " + k + " in " + f);
      } else for (const [lang, c] of others) if (!(k in c)) missing.push(lang + ": " + k);
    expect(missing).toEqual([]);
  });
  it("fill in both kinds of placeholders", () => {
    setCatalog({ "Open %1": "%1 \u00f6ffnen", "x.count": "{n} Dateien", "x.count.one": "1 Datei" });
    expect(t("Open %1", "Wasser")).toBe("Wasser \u00f6ffnen");
    expect(t("Not translated %1", 3)).toBe("Not translated 3");
    expect(t("x.count", { n: 2 }) + t("x.count", { n: 1 })).toBe("2 Dateien1 Datei");
  });
});
