// The scripts area's side bar: every script of the game and the mods, one's own first, then by what they are about
import { useVirtualizer } from "@tanstack/react-virtual";
import { useMemo, useRef, useState } from "react";
import { isDirty, scriptDoc, useDraftVersion } from "../entities/drafts";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { cx, EmptyState, ErrorState, SearchField, Skeleton, useRowHeight } from "../ui";
import { groupHeading } from "../ui/groupHeading";
import { kAiTopic, topicRank, useScripts, type ScriptSummary } from "./model";
import { NewScriptDialog } from "./NewScript";
import { folded } from "../folded";
import "./scripts.css";

type Line = { group: string; title: string; count: number; open: boolean } | { row: ScriptSummary };

export function ScriptNavigator() {
  const { rows, error } = useScripts();
  const [query, setQuery] = useState("");
  const [onlyMine, setOnlyMine] = useState(false);
  const [making, setMaking] = useState(false);
  const [closed, setClosed] = useState<ReadonlySet<string>>(new Set([kAiTopic]));
  const { active } = useWorkbench();
  useDraftVersion();
  const height = useRowHeight();
  const box = useRef<HTMLDivElement>(null);

  const lines = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const groups = new Map<string, ScriptSummary[]>();
    for (const r of rows ?? []) {
      const text = folded([r.name, r.id, ...(r.missions ?? [])].join(" "));
      if ((onlyMine && !r.modified && !r.own) || !words.every((w) => text.includes(w))) continue;
      groups.set(r.group, [...(groups.get(r.group) ?? []), r]);
    }
    return [...groups.values()]
      .sort((a, b) => topicRank(a[0]) - topicRank(b[0]) || a[0].group.localeCompare(b[0].group))
      .flatMap((list): Line[] => {
        const { group, groupName } = list[0];
        const open = words.length > 0 || !closed.has(group);
        list.sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }));
        return [{ group, title: groupName ? group : t(group), count: list.length, open }, ...(open ? list.map((row): Line => ({ row })) : [])];
      });
  }, [rows, query, onlyMine, closed]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  const at = lines.findIndex((l) => "row" in l && scriptDoc(l.row.id) === active);
  const show = (i: number, preview: boolean) => {
    const l = lines[i];
    if (!l) return;
    if ("row" in l) {
      const doc = scriptDoc(l.row.id);
      openDocument(doc, { preview });
      if (!preview) pinDocument(doc);
    } else {
      const next = new Set(closed);
      if (!next.delete(l.group)) next.add(l.group);
      setClosed(next);
    }
  };
  return (
    <div className="navigator">
      <div className="nav-search script-search">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Scripts"))} list={box} />
        <button type="button" className="nav-mine" title={t("New script")} aria-label={t("New script")} data-new-script onClick={() => setMaking(true)}>
          <span className="ui-glyph">{glyph(Glyph.Add)}</span>
        </button>
        <button type="button" className="nav-mine" title={t("Texts of your mod for scripts")} aria-label={t("Texts of your mod for scripts")} data-script-texts onClick={() => openDocument("scripttexts")}>
          <span className="ui-glyph">{glyph(Glyph.Translate)}</span>
        </button>
        <button type="button" className={cx("nav-mine", onlyMine && "nav-mine-on")} aria-pressed={onlyMine} title={t("Only what your mod changes")} onClick={() => setOnlyMine(!onlyMine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
      </div>
      {error ? <ErrorState title={t("The list could not be read")} error={error} />
        : !rows ? <Skeleton />
        : lines.length === 0 ? <EmptyState title={onlyMine ? t("Your mod changes nothing here yet") : t("Nothing found")} />
        : (
          <div ref={box} className="nav-list" role="listbox" aria-label={t("Scripts")} tabIndex={0}
            onKeyDown={(e) => {
              const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
              if (e.key === "Enter" && at >= 0) show(at, false);
              if (!step) return;
              e.preventDefault();
              let i = at + step;
              while (lines[i] && !("row" in lines[i])) i += step;
              if (lines[i]) {
                show(i, true);
                virtual.scrollToIndex(i);
              }
            }}>
            <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
              {virtual.getVirtualItems().map((v) => {
                const l = lines[v.index];
                const style = { transform: `translateY(${v.start}px)`, height: v.size };
                if (!("row" in l))
                  return (
                    <div key={"g:" + l.group} className="nav-group" data-script-group={l.group} style={style} {...groupHeading(l.open, () => show(v.index, true))}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(l.open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                      <span className="nav-name">{l.title}</span>
                      <span className="nav-count">{l.count}</span>
                    </div>
                  );
                const { row } = l;
                return (
                  <div key={row.id} role="option" aria-selected={v.index === at} data-script={row.id} style={style}
                    title={[...(row.missions ?? []).slice(0, 12), row.id].join("\n")}
                    className={cx("nav-row", v.index === at && "nav-row-active", row.modified && "nav-row-changed", row.own && "nav-row-added")}
                    onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                    <span className="nav-name">{row.name}{isDirty(scriptDoc(row.id)) && " *"}</span>
                    {(row.modified || row.own) && <span className="nav-mark" title={row.own ? t("New in your mod") : t("Changed by your mod")} />}
                  </div>
                );
              })}
            </div>
          </div>
        )}
      {making && <NewScriptDialog onClose={() => setMaking(false)} />}
    </div>
  );
}
