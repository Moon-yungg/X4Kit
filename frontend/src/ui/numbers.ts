// Numbers as the reader of the page writes them, in every field, table and form alike

const pageLanguage = () => (typeof document === "undefined" ? "" : document.documentElement.lang) || "en";

// "0,25" to a German. `group`: with thousands separators, to be looked at; never in a text being edited, where taking a
// digit out of "216.984" would leave "216.94", another number
export function formatDecimal(n: number, digits?: number, language = pageLanguage(), group = false): string {
  return n.toLocaleString(language, { useGrouping: group, minimumFractionDigits: digits ?? 0, maximumFractionDigits: digits ?? 15 });
}

// The number in a typed text, null when there is none: with the language's thousands separators ("1.500" is 1500 to a
// German), or plain with a decimal point or comma, as game files and other programs write it; a trailing % is dropped
export function parseDecimal(text: string, language = pageLanguage()): number | null {
  const s = text.trim().replace(/\s*%$/, "").replace(/\s/g, "");
  const parts = new Intl.NumberFormat(language).formatToParts(12345.6);
  const group = parts.find((p) => p.type === "group")?.value ?? ",", decimal = parts.find((p) => p.type === "decimal")?.value ?? ".";
  const at = s.indexOf(decimal), whole = at < 0 ? s : s.slice(0, at), rest = at < 0 ? "" : s.slice(at + 1);
  const groups = whole.split(group);
  if (groups.length > 1 && /^[+-]?[1-9]\d{0,2}$/.test(groups[0]) && groups.slice(1).every((g) => /^\d{3}$/.test(g)) && /^\d*$/.test(rest))
    return Number(`${groups.join("")}.${rest || "0"}`);
  const plain = s.replace(",", ".");
  if (!/^[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?$/.test(plain)) return null;
  const n = Number(plain);
  return Number.isFinite(n) ? n : null;
}

// a weight's part of all of them, as text: "9 %", "0,4 %"; "" where there is nothing to share
export function shareText(weight: number, total: number, language = pageLanguage()): string {
  if (!(total > 0) || !(weight >= 0)) return "";
  const percent = (weight / total) * 100;
  const text = (n: number) => new Intl.NumberFormat(language, { style: "percent", maximumFractionDigits: n < 10 ? 1 : 0 }).format(n / 100);
  return percent > 0 && percent < 0.1 ? `< ${text(0.1)}` : text(percent);
}
