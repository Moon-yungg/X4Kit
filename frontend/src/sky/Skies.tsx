// The skies of the game's clusters and those of one's own: the list in the side bar, and the choice of one (docs/SKIES.md)
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { EntityIcon } from "../entities/EntityIcon";
import { useEntities } from "../entities/model";
import { folded } from "../folded";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, Picker, plainText, SearchField, Skeleton } from "../ui";
import { VirtualList } from "../VirtualList";
import type { SkyRow } from "./model";
import { NewSkyDialog } from "./SkyDialogs";

export const skyDoc = (id: string) => `sky:${id}`;

let kept: { generation: number; answer: Promise<SkyRow[]> } | null = null;
const readSkies = (generation: number) => {
  if (kept?.generation !== generation) {
    const answer = request<SkyRow[]>("sky.list", { lang: gameLanguage() }).then((all) => all.map((s) => ({ ...s, title: plainText(s.title), of: s.of.map((c) => ({ ...c, name: plainText(c.name) })), clusters: s.clusters.map((c) => ({ ...c, name: plainText(c.name) })) })));
    kept = { generation, answer };
    answer.catch(() => (kept = null));
  }
  return kept!.answer;
};
export function useSkies(): { skies: SkyRow[] | null; error: string } {
  const generation = useGeneration();
  const [skies, setSkies] = useState<SkyRow[] | null>(null);
  const [error, setError] = useState("");
  useEffect(() => {
    let live = true;
    readSkies(generation).then((all) => live && (setError(""), setSkies(all)), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [generation]);
  return { skies, error };
}
// a sky of the game goes by the clusters that have it there, whichever show it in the mod
export const namesake = (s: SkyRow) => (s.of.length ? s.of : s.clusters);
export const skyName = (s: SkyRow) => (s.own ? s.title || s.id : namesake(s)[0]?.name ?? s.id);
const byName = (all: SkyRow[]) => all.sort((a, b) => skyName(a).localeCompare(skyName(b), undefined, { numeric: true }));

// the encyclopedia's picture of a cluster stands for its sky; an own one's is that of the cluster it began with
export function SkyIcon({ sky, size }: { sky: SkyRow; size: number }) {
  const { rows } = useEntities("cluster");
  const of = (sky.own ? sky.like : namesake(sky)[0]?.id ?? "").toLowerCase();
  return <EntityIcon kind="cluster" icon={rows?.find((r) => r.id.toLowerCase() === of)?.icon} size={size} />;
}

export function SkyList() {
  const { skies, error } = useSkies();
  const { active } = useWorkbench();
  const [query, setQuery] = useState("");
  const [making, setMaking] = useState(false);
  const list = useRef<HTMLDivElement>(null);
  const rows = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = (skies ?? []).filter((s) => words.every((w) => folded(`${s.title} ${s.id} ${[...s.of, ...s.clusters].map((c) => c.name).join(" ")}`).includes(w)));
    return [[t("Own"), byName(hits.filter((s) => s.own))] as const, [t("From the game and mods"), byName(hits.filter((s) => !s.own))] as const]
      .flatMap(([head, of]): ({ head: string; count: number } | SkyRow)[] => (of.length ? [{ head, count: of.length }, ...of] : []));
  }, [skies, query]);
  return (
    <div className="pad-list" ref={list} data-sky-list>
      <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-sky onClick={() => setMaking(true)}>{t("New sky")}</Button></div>
      <div className="nav-search"><SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Skies"))} list={list} /></div>
      {error ? <ErrorState title={t("The list could not be read")} error={error} /> : !skies ? <Skeleton /> : !rows.length ? <EmptyState title={t("Nothing found")} />
        : <VirtualList label={t("Skies")} items={rows} rowHeight={36} render={(r) => ("head" in r
          ? <div className="interiors-head">{r.head}<span className="nav-count">{r.count}</span></div>
          : (
            <button type="button" className={cx("interiors-row pad-row", active === skyDoc(r.id) && "interiors-row-active", r.changed && "nav-row-changed")} data-sky-row={r.id} title={r.clusters.map((c) => c.name).join(", ") || r.id} onClick={() => openDocument(skyDoc(r.id), { preview: true })}>
              <SkyIcon sky={r} size={28} />
              <span className="pad-name">{skyName(r)}</span>
              {(r.own ? r.clusters.length > 0 : r.clusters.length > 1) && <span className="pad-size" title={r.clusters.map((c) => c.name).join(", ")}>{r.clusters.length} <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Planet)}</span></span>}
            </button>
          ))} />}
      {making && <NewSkyDialog onClose={() => setMaking(false)} />}
    </div>
  );
}

// One of all skies. What is handed on is what the host takes as `like`: a cluster of the game, or an own sky
export function SkyChooser({ title, current, exclude, onPick, onCancel }: { title?: string; current?: string; exclude?: (s: SkyRow) => boolean; onPick: (like: string, name: string) => void; onCancel: () => void }) {
  const { skies, error } = useSkies();
  const keyOf = (s: SkyRow) => (s.own ? s.id : namesake(s)[0]?.id ?? s.id);
  const at = skies?.find((s) => [s.id, ...namesake(s).map((c) => c.id)].some((id) => id.toLowerCase() === current?.toLowerCase()));
  // (all clusters by their names, also those that share a sky)
  const entries = skies && [
    ...byName(skies.filter((s) => s.own && !exclude?.(s))).map((s) => ({ key: s.id, label: skyName(s), hint: t("Own"), icon: <SkyIcon sky={s} size={18} />, sky: s })),
    ...skies.filter((s) => !s.own && !exclude?.(s)).flatMap((s) => namesake(s).map((c) => ({ key: c.id, label: c.name, hint: c.id, icon: <SkyIcon sky={{ ...s, of: [c] }} size={18} />, sky: { ...s, of: [c] } }))).sort((a, b) => a.label.localeCompare(b.label, undefined, { numeric: true })),
  ];
  return (
    <Picker title={t("Choose: %1", title ?? t("Sky"))} placeholder={t("Search by name")} entries={entries} error={error || undefined} current={current && !at?.own ? current : at && keyOf(at)}
      preview={(e) => <SkyIcon sky={e.sky} size={220} />} onPick={(key) => onPick(key, entries?.find((e) => e.key === key)?.label ?? key)} onCancel={onCancel} />
  );
}
