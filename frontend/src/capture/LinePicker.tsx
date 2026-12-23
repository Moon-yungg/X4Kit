// Choosing a spoken line: by its words, by whose voice, in a spoken language. 36 000 lines a language: the host searches,
// the list shows only the rows in sight
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useRef, useState } from "react";
import { request } from "../bridge";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { Button, Checkbox, cx, Dialog, SearchField, Select, Skeleton, useRowHeight } from "../ui";

interface Row { key: string; page: number; id: number; text: string; mine?: boolean }
interface Found { total: number; rows: Row[]; voices: { page: number; title: string; lines: number }[] }

const languageNames: Record<number, string> = { 44: "English", 49: "German", 33: "French", 39: "Italian", 7: "Russian", 34: "Spanish", 55: "Portuguese", 48: "Polish", 81: "Japanese", 82: "Korean", 86: "Chinese (simplified)", 88: "Chinese (traditional)", 42: "Czech", 90: "Turkish", 359: "Bulgarian", 380: "Ukrainian" };
export const languageName = (lang: number) => (languageNames[lang] ? t(languageNames[lang]) : t("Language %1", lang));
// "Argon NPC Male 6 / Dal Busta / Diplomatic Mentor": the game's own words for whose voice it is (English only)
export const voiceName = (title: string) => title.replace(/\s*\/\s*/g, ", ");

export function LinePicker({ lang, onLang, onPick, onCancel }: { lang: number; onLang: (lang: number) => void; onPick: (key: string) => void; onCancel: () => void }) {
  const [query, setQuery] = useState("");
  const [page, setPage] = useState(0);
  const [mine, setMine] = useState(false);
  const [found, setFound] = useState<Found | null>(null);
  const [languages, setLanguages] = useState<number[]>([]);
  const [at, setAt] = useState(0);
  const box = useRef<HTMLDivElement>(null);
  const height = useRowHeight() * 2 + 6;
  const wish = useRef({ lang, onLang });
  useEffect(() => void request<number[]>("voice.languages").then((spoken) => {
    setLanguages(spoken);
    if (spoken.length && !spoken.includes(wish.current.lang)) wish.current.onLang(spoken.includes(44) ? 44 : spoken[0]);  // (Italian, Polish ... have texts but no voices)
  }, () => {}), []);
  useEffect(() => {
    let live = true;
    request<Found>("voice.search", { query, lang, page, mine }).then((f) => live && (setFound(f), setAt(0)), () => live && setFound({ total: 0, rows: [], voices: [] }));
    return () => {
      live = false;
    };
  }, [query, lang, page, mine]);
  const rows = found?.rows ?? [];
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 8 });
  const titles = new Map(found?.voices.map((v) => [v.page, v.title]));
  return (
    <Dialog title={t("Choose a spoken line")} size="wide" onClose={onCancel} className="capture-lines"
      footer={<><Button onClick={onCancel}>{t("Cancel")}</Button><Button variant="primary" disabled={!rows[at]} onClick={() => onPick(rows[at].key)}>{t("Choose")}</Button></>}>
      <div className="capture-lines-filters">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search the words, whose voice or the number")} autoFocus list={box} className="capture-grow" />
        <Select value={String(lang)} onChange={(e) => onLang(Number(e.target.value))} aria-label={t("Spoken language")}>
          {(languages.length ? languages : [lang]).map((l) => <option key={l} value={l}>{languageName(l)}</option>)}
        </Select>
        <Select value={String(page)} onChange={(e) => setPage(Number(e.target.value))} aria-label={t("Voice")} className="capture-voice-select">
          <option value="0">{t("Every voice")}</option>
          {found?.voices.map((v) => <option key={v.page} value={v.page}>{voiceName(v.title) || String(v.page)}</option>)}
        </Select>
        <Checkbox checked={mine} onChange={setMine} label={t("Only those in my mod")} />
      </div>
      <p className="form-note">{!found ? "" : found.total > rows.length ? t("%1 lines, the first %2 shown: search to narrow them down.", found.total, rows.length) : found.total === 1 ? t("1 line") : t("%1 lines", found.total)}</p>
      {!found ? <Skeleton /> : (
        <div ref={box} className="capture-line-list" role="listbox" aria-label={t("Spoken lines")} tabIndex={0}
          onKeyDown={(e) => {
            const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
            if (e.key === "Enter" && rows[at]) onPick(rows[at].key);
            if (!step) return;
            e.preventDefault();
            const next = Math.max(0, Math.min(rows.length - 1, at + step));
            setAt(next);
            virtual.scrollToIndex(next);
          }}>
          <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
            {virtual.getVirtualItems().map((v) => {
              const r = rows[v.index];
              return (
                <div key={r.key} role="option" aria-selected={v.index === at} data-line={r.key} className={cx("capture-line", v.index === at && "capture-line-active")}
                  style={{ transform: `translateY(${v.start}px)`, height: v.size }} onClick={() => setAt(v.index)} onDoubleClick={() => onPick(r.key)}>
                  <span className="capture-line-text">{r.text || t("(no text)")}</span>
                  <span className="capture-line-who">
                    {r.mine && <span className="ui-glyph" title={t("In your mod")}>{glyph(Glyph.Edit)}</span>}
                    {voiceName(titles.get(r.page) ?? "")} <span className="nav-id">{r.page} {r.id}</span>
                  </span>
                </div>
              );
            })}
          </div>
        </div>
      )}
    </Dialog>
  );
}
