// Translating where a text is: under a name or description, every language the game has, each written straight into
// the mod's text files (t/0001-lNNN.xml). A game text the mod takes over keeps the other languages' wording, so changing
// one language never blanks the rest (core: EntityStore::set_name).
import { createContext, useCallback, useContext, useEffect, useState } from "react";
import { createPortal } from "react-dom";
import { request } from "../bridge";
import { gameLanguage, useGame, useGeneration } from "../game";
import { useWorkbench } from "../shell/workbench";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { askForMod } from "../shell/ModDialogs";
import { fail } from "../shell/documents";
import { cx, editMarked, IconButton, Popover, plainText, Skeleton, TextField, toast } from "../ui";

// the page a field stands on: set by EntityDocument
export const EntityPlace = createContext<{ kind: string; id: string } | null>(null);

// the game's language ids (t/0001-lNNN.xml), in the player's words
const languageNames: Record<number, string> = {
  7: "Русский", 33: "Français", 34: "Español", 39: "Italiano", 42: "Čeština", 44: "English", 48: "Polski", 49: "Deutsch",
  55: "Português (Brasil)", 81: "日本語", 82: "한국어", 86: "简体中文", 88: "繁體中文", 90: "Türkçe", 359: "Български", 380: "Українська",
};
export const languageName = (lang: number) => languageNames[lang] ?? t("Language %1", lang);

export function Translations({ field, label, multiline }: { field: string; label: string; multiline: boolean }) {
  const place = useContext(EntityPlace);
  const project = useGame().project;
  const generation = useGeneration();
  const [anchor, setAnchor] = useState<DOMRect | null>(null);
  const open = anchor !== null;
  const close = useCallback(() => setAnchor(null), []);
  const { active } = useWorkbench();
  useEffect(close, [active, close]);  // (another page in front: this one stays mounted)
  const [texts, setTexts] = useState<{ lang: number; text: string }[] | null>(null);
  const [busy, setBusy] = useState(0);
  useEffect(() => {
    if (!open || !place) return;
    let live = true;
    request<{ lang: number; text: string }[]>("entity.texts", { kind: place.kind, id: place.id, key: field, lang: gameLanguage() }).then(
      (l) => live && setTexts(l),
      (e: Error) => live && (fail(e), setTexts([])),
    );
    return () => {
      live = false;
    };
  }, [open, place, field, generation]);
  if (!place) return null;
  const missing = (texts ?? []).filter((x) => !x.text).length;
  const save = async (lang: number, text: string) => {
    if (!project && !(await askForMod())) return;
    setBusy(lang);
    try {
      await request("entity.save", { kind: place.kind, id: place.id, changes: { [field]: { text } }, lang });
      setTexts((all) => all?.map((x) => (x.lang === lang ? { ...x, text } : x)) ?? all);
      toast(t("Saved in %1", languageName(lang)), { severity: "success" });
    } catch (e) {
      fail(e as Error);
    }
    setBusy(0);
  };
  return (
    <>
      <IconButton icon={Glyph.Translate} aria-expanded={open} label={t("Languages")} onClick={(e) => setAnchor(e.currentTarget.getBoundingClientRect())} />
      {/* (into the body: the page's columns are a size container, which would hold a fixed box) */}
      {anchor && createPortal(
        <Popover anchor={anchor} onClose={close} title={missing ? `${label}: ${t("Languages (%1 without wording)", missing)}` : `${label}: ${t("Languages")}`}>
          {!texts ? <Skeleton /> : texts.map((x) => (
            <label key={x.lang} className="translations-row">
              <span className={cx("translations-lang", !x.text && "translations-missing")}>
                {languageName(x.lang)}{x.lang === gameLanguage() && ` (${t("shown")})`}
              </span>
              <TextField ariaLabel={languageName(x.lang)} value={plainText(x.text)} multiline={multiline} rows={multiline ? 3 : undefined}
                readOnly={busy === x.lang} placeholder={t("No wording in this language")}
                onCommit={(v) => { if (v.trim() && v !== plainText(x.text)) void save(x.lang, editMarked(x.text, v)); }} />
            </label>
          ))}
        </Popover>,
        document.body,
      )}
    </>
  );
}
