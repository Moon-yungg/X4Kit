// Every bridge, room and cockpit of the game, to look around in: a list and the model seen from inside
import { lazy, Suspense, useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { request } from "../bridge";
import { folded } from "../folded";
import { gameLanguage, useGeneration } from "../game";
import { SearchField, Skeleton, ErrorState, EmptyState, cx } from "../ui";
import { VirtualList } from "../VirtualList";

const ModelView = lazy(() => import("../ModelView"));

interface Place { ware: string; macro: string; name: string; class: string; size: string }
type Row = { head: string; count: number } | Place;
const L = (text: string) => text;
const groups = [L("Bridges of large ships"), L("Rooms"), L("Cockpits of small ships")];
const groupOf = (p: Place) => (p.class === "cockpit" ? 0 : p.class === "room" ? 1 : 2);

export function Interiors() {
  const generation = useGeneration();
  const [places, setPlaces] = useState<Place[] | null>(null);
  const [error, setError] = useState("");
  const [query, setQuery] = useState("");
  const [chosen, setChosen] = useState("");
  const list = useRef<HTMLDivElement>(null);
  useEffect(() => {
    let live = true;
    setError("");
    request<Place[]>("ship.templates", { kind: "cockpit", lang: gameLanguage() }).then((all) => {
      if (!live) return;
      setPlaces(all);
      setChosen((now) => now || all[0]?.macro || "");
    }, (e: Error) => live && setError(e.message));
    return () => { live = false; };
  }, [generation]);
  const rows = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = (places ?? []).filter((p) => words.every((w) => folded(`${p.name} ${p.macro}`).includes(w)));
    return groups.flatMap((head, g): Row[] => {
      const of = hits.filter((p) => groupOf(p) === g);
      return of.length ? [{ head, count: of.length }, ...of] : [];
    });
  }, [places, query]);
  if (error) return <ErrorState title={t("The list could not be read")} error={error} />;
  if (!places) return <Skeleton />;
  return (
    <div className="interiors">
      <div className="interiors-list" ref={list}>
        <SearchField value={query} onChange={setQuery} placeholder={t("Search cockpits and rooms")} list={list} />
        {rows.length ? <VirtualList label={t("Cockpits and rooms")} items={rows} rowHeight={40} render={(r) => "head" in r
          ? <div className="interiors-head">{t(r.head)}<span className="nav-count">{r.count}</span></div>
          : (
            <button type="button" className={cx("interiors-row", r.macro === chosen && "interiors-row-active")} aria-pressed={r.macro === chosen} data-interior={r.macro} onClick={() => setChosen(r.macro)}>
              <span>{r.name || r.macro}</span>
              <span className="nav-id">{r.macro.replace(/_macro$/, "")}</span>
            </button>
          )} /> : <EmptyState title={t("Nothing found")} />}
      </div>
      <div className="interiors-view">{chosen && <Suspense fallback={<Skeleton />}><ModelView name={chosen} generation={generation} inside panel={false} /></Suspense>}</div>
    </div>
  );
}
