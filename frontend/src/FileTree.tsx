// The game's virtual file tree (host files.list), read folder by folder; only the rows in sight exist (ui/Tree), so a
// folder with thousands of files opens at once. The search runs over every path in the host.
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "./bridge";
import { FileIcon } from "./FileIcon";
import { t } from "./i18n";
import { treeNodes, type FileEntry, type Listing } from "./fileNodes";
import { SearchField, Tree, type TreeNode } from "./ui";

export type { FileEntry } from "./fileNodes";

// what is open stays open while another area shows
const kept = new Map<boolean, ReadonlySet<string>>();

// `mine`: only what the open mod adds or changes
export function FileTree({ selected, generation, mine, onSelect }: {
  selected: string;
  generation: number;
  mine: boolean;
  onSelect: (f: FileEntry) => void;
}) {
  const [query, setQuery] = useState("");
  const [result, setResult] = useState<{ total: number; results: FileEntry[] } | null>(null);
  const [error, setError] = useState("");
  const [listings, setListings] = useState<ReadonlyMap<string, Listing | string>>(new Map());
  const [open, setOpen] = useState<ReadonlySet<string>>(kept.get(mine) ?? new Set());
  const [cursor, setCursor] = useState(selected);
  const tree = useRef<HTMLDivElement>(null);
  useEffect(() => setCursor(selected), [selected]);

  const read = (path: string) =>
    request<Listing>("files.list", { path, mine }).then((l) => l as Listing | string, (e: Error) => e.message)
      .then((l) => setListings((all) => new Map(all).set(path, l)));
  // after a reload the open folders are read again; the old rows stay until the new ones come
  useEffect(() => {
    void read("");
    for (const id of open) void read(id.slice(0, -1));
  }, [generation]);  // eslint-disable-line react-hooks/exhaustive-deps
  const toggle = (id: string, on: boolean) => {
    const next = new Set(open);
    if (on) next.add(id);
    else next.delete(id);
    kept.set(mine, next);
    setOpen(next);
    if (on) void read(id.slice(0, -1));
  };

  // the host searches all ~500 000 virtual paths: the best 10 000 and the total come back
  const words = query.trim();
  useEffect(() => {
    setResult(null);
    setError("");
    if (!words) return;
    let live = true;
    request<{ total: number; results: FileEntry[] }>("files.search", { query: words, mine }).then((r) => live && setResult(r), (e: Error) => live && setError(e.message));
    return () => {
      live = false;
    };
  }, [words, generation, mine]);

  const files = useMemo(() => {
    const all = new Map<string, FileEntry>();
    if (words) for (const f of result?.results ?? []) all.set(f.path, f);
    else for (const l of listings.values()) if (typeof l !== "string") for (const f of l.files) all.set(f.path, f);
    return all;
  }, [words, result, listings]);
  const roots = useMemo(
    () => (words ? (result?.results ?? []).map((f): TreeNode => ({ id: f.path, label: f.path })) : treeNodes(listings, open)),
    [words, result, listings, open],
  );
  // a folder opens with a click or Enter, a file shows; the arrows only move, as a big file takes a moment to merge
  const show = (id: string) => {
    const f = files.get(id);
    if (f) onSelect(f);
    else if (id.endsWith("/") && !id.endsWith("//")) toggle(id, !open.has(id));
  };
  return (
    <nav className="tree" aria-label={t("tree.label")}>
      <div className="tree-search"><SearchField value={query} onChange={setQuery} placeholder={t("tree.searchPlaceholder")} ariaLabel={t("tree.search")} list={tree} /></div>
      {words && (
        <div className="tree-note" role={error ? "alert" : undefined}>
          {error ? t("The search failed: %1", error) : !result ? t("tree.loading") : result.total > result.results.length
            ? t("tree.resultsLimited", { shown: result.results.length, total: result.total })
            : t("tree.results", { total: result.total })}
        </div>
      )}
      <Tree roots={roots} expanded={open} onToggle={toggle} selected={cursor} onSelect={setCursor} onRowClick={show} onActivate={show}
        label={words ? t("tree.search") : t("tree.label")} treeRef={tree} className={words ? undefined : "tree-nested"}
        renderLabel={(n) => (n.dim ? n.label : <span className="tree-file"><FileIcon name={n.label} directory={n.id.endsWith("/")} /><span className="tree-name">{n.label}</span></span>)}
        renderAction={(n) => {
          const patches = files.get(n.id)?.patches;
          return patches?.length ? <span className="tree-patches" title={t("tree.patchedBy", { list: patches.join(", ") })}>{patches.length}</span> : null;
        }} />
    </nav>
  );
}
