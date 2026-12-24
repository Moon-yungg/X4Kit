// The game's language texts: search by text or {page,id}, in any language the game has (host text.search)
import { useEffect, useState } from "react";
import { request } from "./bridge";
import { gameLanguage, t } from "./i18n";
import { useAskedText } from "./scripts/model";
import { GameText } from "./ui";
import { VirtualList } from "./VirtualList";

interface Hit {
  page: number;
  id: number;
  text: string;
}

// X4's language ids are telephone country codes (docs/formats/extensions.md)
const languageKeys: Record<number, string> = {
  7: "lang.ru", 33: "lang.fr", 34: "lang.es", 39: "lang.it", 42: "lang.cs", 44: "lang.en", 48: "lang.pl", 49: "lang.de",
  55: "lang.pt", 81: "lang.ja", 82: "lang.ko", 86: "lang.zhHans", 88: "lang.zhHant", 90: "lang.tr", 359: "lang.bg", 380: "lang.uk",
};

export function TextView({ generation }: { generation: number }) {
  const [languages, setLanguages] = useState<number[]>([]);
  const [lang, setLang] = useState(gameLanguage);
  const [query, setQuery] = useState("");
  const [result, setResult] = useState<{ total: number; results: Hit[] } | null>(null);
  useAskedText(setQuery);  // a text named in a script
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState("");

  useEffect(() => {
    request<number[]>("text.languages").then(setLanguages, () => {});
  }, [generation]);

  // debounced: the host searches all ~71 000 resolved texts of the language
  useEffect(() => {
    setBusy(false);
    if (!query.trim()) {
      setResult(null);
      setError("");
      return;
    }
    let live = true;  // (an answer to an older question is dropped)
    const timer = setTimeout(() => {
      setBusy(true);
      setError("");
      request<{ total: number; results: Hit[] }>("text.search", { query: query.trim(), lang })
        .then((r) => live && setResult(r), (e: Error) => live && (setResult(null), setError(e.message)))
        .finally(() => live && setBusy(false));
    }, 250);
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [query, lang, generation]);

  return (
    <section className="text-view">
      <div className="row search-row">
        <input
          className="search"
          value={query}
          onChange={(e) => setQuery(e.target.value)}
          placeholder={t("texts.placeholder")}
          aria-label={t("texts.search")}
        />
        <select value={lang} onChange={(e) => setLang(Number(e.target.value))} aria-label={t("texts.language")}>
          {languages.map((l) => (
            <option key={l} value={l}>
              {languageKeys[l] ? t(languageKeys[l]) : String(l)}
            </option>
          ))}
        </select>
      </div>
      {error && <p className="error">{error}</p>}
      {busy && <p className="note">{t("texts.searching")}</p>}
      {!busy && result && (
        <p className="note">
          {result.total > result.results.length
            ? t("texts.countLimited", { shown: result.results.length, total: result.total })
            : t("texts.count", { total: result.total })}
        </p>
      )}
      {!query.trim() && <p className="note">{t("texts.hint")}</p>}
      {result && (
        <VirtualList
          items={result.results}
          rowHeight={26}
          label={t("texts.search")}
          render={(h) => (
            <div className="text-row">
              <button
                className="text-ref"
                title={t("texts.copy")}
                onClick={() => navigator.clipboard?.writeText(`{${h.page},${h.id}}`)}
              >
                {`{${h.page},${h.id}}`}
              </button>
              <span className="text-value"><GameText text={h.text.replace(/\n/g, " \u21B5 ")} /></span>
            </div>
          )}
        />
      )}
    </section>
  );
}
