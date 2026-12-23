import { describe, expect, it } from "vitest";
import { folded } from "./folded";
import { languageList, nearestLanguage } from "./i18n";
import { formatDecimal, parseDecimal } from "./ui/numbers";

describe("languages", () => {
  it("follow the system's, whatever its country", () => {
    const cases: [string[], string][] = [
      [["de-AT"], "de"], [["en-GB"], "en"], [["es-419"], "es"], [["pt-PT"], "pt-BR"], [["pt-BR"], "pt-BR"], [["zh"], "zh-CN"], [["zh-CN"], "zh-CN"],
      [["zh-Hans-SG"], "zh-CN"], [["zh-TW"], "zh-TW"], [["zh-HK"], "zh-TW"], [["zh-Hant"], "zh-TW"], [["ko-KR"], "ko"], [["ja"], "ja"], [["cs-CZ"], "cs"], [["tr-TR"], "tr"], [["bg"], "bg"], [["uk-UA"], "uk"],
      [["nl-NL", "fr-BE", "en"], "fr"], [["nl-NL"], "en"], [[], "en"],
    ];
    for (const [wanted, is] of cases) expect(nearestLanguage(wanted), wanted.join()).toBe(is);
  });
  it("read back the numbers they write", () => {
    for (const { id } of languageList)
      for (const n of [0, 0.25, -30, 1500, 12345.6, 216984, 1234567.891])
        for (const group of [false, true]) expect(parseDecimal(formatDecimal(n, undefined, id, group), id), `${id} ${n}`).toBe(n);
  });
});

describe("search", () => {
  it("finds words with a Turkish i, typed either way", () => {
    for (const typed of ["istasyon", "\u0130stasyon", "ISTASYON"]) expect(folded("\u0130stasyon mod\u00FCl\u00FC").includes(folded(typed)), typed).toBe(true);
    expect(folded("KALKAN YI\u011EINI").includes(folded("y\u0131\u011F\u0131n\u0131"))).toBe(true);
  });
});
