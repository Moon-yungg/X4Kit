// Face shapes of the game in words: "arm.emote_lf_smile", "Ter_m_cau.phon_aa"
import { t } from "../i18n";

const words: [RegExp, { label: string }][] = [
  [/blink/, { label: "Blink" }], [/smile|smirk/, { label: "Smile" }], [/sad_mouth|frown/, { label: "Corners of the mouth down" }], [/sad/, { label: "Sad" }], [/anger|angry/, { label: "Angry" }],
  [/fear/, { label: "Afraid" }], [/focus/, { label: "Concentrated" }], [/confidence/, { label: "Confident" }], [/squint|low_lid_up/, { label: "Squint" }], [/sneer|wince/, { label: "Wrinkle the nose" }],
  [/up_lip_up/, { label: "Upper lip up" }], [/low_lip_down/, { label: "Lower lip down" }], [/brow.*(down|_dn_)|mean_brow/, { label: "Brows down" }], [/brow.*up/, { label: "Brows up" }],
  [/open_mouth/, { label: "Mouth open" }], [/open_eyes|augen_auf/, { label: "Eyes wide open" }], [/narrow/, { label: "Mouth narrow" }], [/emote_wide/, { label: "Mouth wide" }], [/mmmmh/, { label: "Lips pressed" }], [/ffffh/, { label: "Sound: F" }],
];
export function shapeName(name: string): string {
  const tail = name.slice(name.indexOf(".") + 1).toLowerCase();
  const sound = /phon_([a-z]+)/.exec(tail);
  if (sound) return t("Sound: %1", sound[1].toUpperCase());
  const known = words.find(([r]) => r.test(tail));
  if (!known) return tail.replace(/^(mt|emote|deform|def)_/, "").replace(/_/g, " ");
  const word = t(known[1].label);
  return /_lf_/.test(tail) ? t("%1, left", word) : /_rt_/.test(tail) ? t("%1, right", word) : word;
}
