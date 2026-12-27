// The mod's own texts, as scripts name them ({page,id}): made here, worded in every language the game has
import { useEffect, useMemo, useRef, useState } from "react";
import { useVirtualizer } from "@tanstack/react-virtual";
import { request } from "../bridge";
import { languageName } from "../entities/Translations";
import { gameLanguage, gameState, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { fail } from "../shell/documents";
import { askForMod } from "../shell/ModDialogs";
import { askRemoval } from "../shell/questions";
import { untilReloaded } from "../shell/reload";
import { Button, cx, EmptyState, ErrorState, IconButton, SearchField, Skeleton, TextField, toast, Toolbar } from "../ui";
import { addText, useModTexts, wordingOf } from "./Attributes";
import { useAskedText } from "./model";
import { folded } from "../folded";
import "./scripts.css";

export function ScriptTexts() {
  const { rows, error } = useModTexts();
  const generation = useGeneration();
  const [languages, setLanguages] = useState<number[]>([]);
  const [chosen, setChosen] = useState("");
  const [query, setQuery] = useState("");
  const [fresh, setFresh] = useState("");
  const [busy, setBusy] = useState(false);
  const box = useRef<HTMLDivElement>(null);
  useAskedText((key) => (setQuery(""), setChosen(key)));
  useEffect(() => {
    request<number[]>("text.languages").then(setLanguages, () => {});
  }, [generation]);
  const shown = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    return (rows ?? []).filter((r) => words.every((w) => folded(`${r.key} ${Object.values(r.wording).join(" ")}`).includes(w)));
  }, [rows, query]);
  const virtual = useVirtualizer({ count: shown.length, getScrollElement: () => box.current, estimateSize: () => 44, overscan: 8 });
  const row = rows?.find((r) => r.key === chosen);
  const run = async (work: () => Promise<unknown>, done = t("Saved to your mod")) => {
    if (!gameState().project && !(await askForMod())) return;
    setBusy(true);
    await untilReloaded("scripttexts", work).then(() => toast(done, { severity: "success" }), fail);
    setBusy(false);
  };
  if (error) return <ErrorState title={t("The list could not be read")} error={error} />;
  if (!rows) return <Skeleton />;
  const order = [gameLanguage(), ...languages.filter((l) => l !== gameLanguage())];
  return (
    <div className="entity-page">
      <Toolbar label={t("Texts of your mod for scripts")} className="entity-toolbar">
        <div className="script-text-new">
          <TextField value={fresh} onChange={setFresh} placeholder={t("New text")} ariaLabel={t("New text")} />
          <Button icon={Glyph.Add} variant="primary" disabled={busy || !fresh.trim()} onClick={() => void run(async () => {
            const key = await addText(fresh);
            setFresh("");
            setChosen(key);
          })}>{t("Add")}</Button>
        </div>
      </Toolbar>
      <div className="script-split">
        <div className="script-side">
          <div className="nav-search script-search"><SearchField value={query} onChange={setQuery} placeholder={t("Search")} list={box} /></div>
          {!shown.length ? <EmptyState title={rows.length ? t("Nothing found") : t("Your mod has no texts of its own yet")} text={rows.length ? undefined : t("Write one above: a script names it by its number, and every player reads it in their language.")} /> : (
            <div ref={box} className="nav-list" role="listbox" aria-label={t("Texts of your mod for scripts")} tabIndex={0}>
              <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
                {virtual.getVirtualItems().map((v) => {
                  const r = shown[v.index];
                  return (
                    <div key={r.key} role="option" aria-selected={r.key === chosen} data-text={r.key} className={cx("script-choice", r.key === chosen && "script-choice-active")}
                      style={{ transform: `translateY(${v.start}px)`, height: v.size }} onClick={() => setChosen(r.key)}>
                      <span>{wordingOf(r)}</span>
                      <span className="script-choice-help">{r.key} {r.used ? t("used %1 times in your mod", r.used) : t("not used in your mod")}</span>
                    </div>
                  );
                })}
              </div>
            </div>
          )}
        </div>
        <div className="script-lines script-wording">
          {!row ? <p className="form-note">{t("Choose a text to word it in other languages.")}</p> : (
            <>
              <div className="script-cue-head">
                <h2 className="entity-id">{row.key}</h2>
                <IconButton icon={Glyph.Copy} label={t("Copy the number for a script")} onClick={() => void navigator.clipboard?.writeText(row.key)} />
                <IconButton icon={Glyph.Delete} label={row.used ? t("Your mod still uses it") : t("Remove from mod")} disabled={busy || row.used > 0} onClick={() => void askRemoval(wordingOf(row)).then((yes) => void (yes && run(() => request("script.removeText", { key: row.key }), t("%1 was removed from your mod", wordingOf(row)))))} />
              </div>
              {order.map((l) => (
                <div key={l} className="form-row">
                  <span className="form-label">{languageName(l)}</span>
                  <div className="form-control">
                    <TextField key={row.key + l} multiline rows={2} value={row.wording[l] ?? ""} disabled={busy} placeholder={l === 44 ? undefined : wordingOf(row)} ariaLabel={languageName(l)}
                      onCommit={(text) => (text.trim() ? void run(() => request("script.setText", { key: row.key, text, lang: l })) : false)} />
                  </div>
                </div>
              ))}
              <p className="form-note">{t("A language without its own wording shows the English one.")}</p>
            </>
          )}
        </div>
      </div>
    </div>
  );
}
