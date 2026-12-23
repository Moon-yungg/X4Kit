// A faction's colour is either a name of the game's colour list or red, green and blue written in place
import { textValue, type Value } from "./model";

export const channels = ["color_r", "color_g", "color_b"] as const;
export const ownColour = (value: (key: string) => Value | undefined): string | null => {
  const parts = channels.map((k) => value(k)?.text ?? "");
  if (!parts.some(Boolean)) return null;
  return "#" + parts.map((p) => Math.max(0, Math.min(255, Math.round(Number(p)) || 0)).toString(16).padStart(2, "0")).join("");
};
// what picking a free colour changes: the name goes, or the game would have two colours to choose from
export const freeColour = (hex: string): Record<string, Value> => ({
  color: textValue(""),
  ...Object.fromEntries(channels.map((k, i) => [k, textValue(String(parseInt(hex.slice(1 + i * 2, 3 + i * 2), 16)))])),
});
export const namedColour = (id: string, name: string): Record<string, Value> => ({ color: textValue(id, name), ...Object.fromEntries(channels.map((k) => [k, textValue("")])) });
