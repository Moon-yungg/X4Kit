import { expect, test } from "vitest";
import { isIdle, mediaFolder, mediaName, shownMedia, type MediaFile } from "./media";

const file = (path: string, more: Partial<MediaFile> = {}): MediaFile => ({ kind: "picture", path, size: 1, replaces: false, voice: 0, usedBy: [], ...more });
test("media are found by name and kind, and what nothing leads to is told", () => {
  const all = [file("extensions/my/assets/a.gz", { usedBy: ["libraries/icons.xml"] }), file("extensions/my/voice-l044/1/2.ogg", { kind: "sound", voice: 44 }), file("assets/b.gz", { replaces: true }), file("extensions/my/c.dds")];
  expect(shownMedia(all, "", "idle").map((m) => m.path)).toEqual(["extensions/my/c.dds"]);
  expect(shownMedia(all, "VOICE", "sound")).toHaveLength(1);
  expect(all.map(isIdle)).toEqual([false, false, false, true]);
  expect([mediaName(all[0].path), mediaFolder(all[0].path), mediaFolder("x.ogg")]).toEqual(["a.gz", "assets", ""]);
});
