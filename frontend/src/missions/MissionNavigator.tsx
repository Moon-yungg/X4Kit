// The missions area's side bar: every script that offers or starts a mission, by group; the search also finds a
// story by the names of the missions in it
import { useVirtualizer } from "@tanstack/react-virtual";
import { useMemo, useRef, useState } from "react";
import { entityDoc, isDirty, missionDoc, useDraftVersion } from "../entities/drafts";
import { useEntities } from "../entities/model";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { cx, EmptyState, ErrorState, SearchField, Skeleton, useRowHeight } from "../ui";
import { groupHeading } from "../ui/groupHeading";
import { NewMissionDialog } from "./blocks";
import { useLevels } from "./parts";
import { groupOrder, kRewards, useMissions, type MissionSummary } from "./model";
import { folded } from "../folded";
import "./missions.css";

type Line = { pay: true } | { often: true } | { group: string; count: number; open: boolean } | { row: MissionSummary };

const kOffers = entityDoc("missionquota", "missionquota");

export function MissionNavigator() {
  const { rows, error } = useMissions();
  const [query, setQuery] = useState("");
  const [onlyMine, setOnlyMine] = useState(false);
  const [making, setMaking] = useState(false);
  const levels = useLevels();
  const { rows: offers } = useEntities("missionquota");  // (one page for all)
  const [closed, setClosed] = useState<ReadonlySet<string>>(new Set());
  const { active } = useWorkbench();
  useDraftVersion();
  const height = useRowHeight();
  const box = useRef<HTMLDivElement>(null);

  const lines = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = (rows ?? []).filter((r) => {
      const text = folded([r.name, r.id, r.script, ...r.missions].join(" "));
      return (!onlyMine || r.modified || r.own) && words.every((w) => text.includes(w));
    });
    hits.sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }));
    // the page of what missions pay stands before them
    const pay: Line[] = !onlyMine && words.every((w) => folded(`${t("What missions pay")} ${t("Reward")}`).includes(w)) ? [{ pay: true }] : [];
    const often: Line[] = (!onlyMine || offers?.[0]?.modified) && words.every((w) => folded(t("How many missions are offered")).includes(w)) ? [{ often: true }] : [];
    return [...pay, ...often, ...groupOrder.flatMap((g): Line[] => {
      const list = hits.filter((r) => r.group === g);
      if (!list.length) return [];
      const open = words.length > 0 || !closed.has(g);
      return [{ group: g, count: list.length, open }, ...(open ? list.map((row): Line => ({ row })) : [])];
    })];
  }, [rows, offers, query, onlyMine, closed]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  const docOf = (l: Line) => ("row" in l ? missionDoc(l.row.id) : "pay" in l ? missionDoc(kRewards) : "often" in l ? kOffers : "");
  const at = lines.findIndex((l) => docOf(l) !== "" && docOf(l) === active);
  const show = (i: number, preview: boolean) => {
    const l = lines[i];
    if (!l) return;
    const doc = docOf(l);
    if (!("group" in l)) {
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
      <div className="nav-search mission-search">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Missions"))} list={box} />
        <button type="button" className="nav-mine" title={t("New mission")} aria-label={t("New mission")} data-new-mission onClick={() => setMaking(true)}>
          <span className="ui-glyph">{glyph(Glyph.Add)}</span>
        </button>
        <button type="button" className={cx("nav-mine", onlyMine && "nav-mine-on")} aria-pressed={onlyMine} title={t("Only what your mod changes")} onClick={() => setOnlyMine(!onlyMine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
      </div>
      {error ? <ErrorState title={t("The list could not be read")} error={error} />
        : !rows ? <Skeleton />
        : lines.length === 0 ? <EmptyState title={onlyMine ? t("Your mod changes nothing here yet") : t("Nothing found")} />
        : (
          <div ref={box} className="nav-list" role="listbox" aria-label={t("Missions")} tabIndex={0}
            onKeyDown={(e) => {
              const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
              if (e.key === "Enter" && at >= 0) show(at, false);
              if (!step) return;
              e.preventDefault();
              let i = at + step;
              while (lines[i] && "group" in lines[i]) i += step;
              if (lines[i]) {
                show(i, true);
                virtual.scrollToIndex(i);
              }
            }}>
            <div style={{ height: virtual.getTotalSize(), position: "relative" }}>
              {virtual.getVirtualItems().map((v) => {
                const l = lines[v.index];
                const style = { transform: `translateY(${v.start}px)`, height: v.size };
                if ("pay" in l)
                  return (
                    <div key="pay" role="option" aria-selected={v.index === at} data-mission={kRewards} style={style} className={cx("nav-row mission-pay-row", v.index === at && "nav-row-active")}
                      onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Money)}</span>
                      <span className="nav-name">{t("What missions pay")}{isDirty(missionDoc(kRewards)) && " *"}</span>
                    </div>
                  );
                if ("often" in l)
                  return (
                    <div key="often" role="option" aria-selected={v.index === at} data-mission="offers" style={style} className={cx("nav-row mission-pay-row", v.index === at && "nav-row-active", offers?.[0]?.modified && "nav-row-changed")}
                      onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Quest)}</span>
                      <span className="nav-name">{t("How many missions are offered")}{isDirty(kOffers) && " *"}</span>
                    </div>
                  );
                if ("group" in l)
                  return (
                    <div key={"g:" + l.group} className="nav-group" style={style} {...groupHeading(l.open, () => show(v.index, true))}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(l.open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                      {t(l.group)}
                      <span className="nav-count">{l.count}</span>
                    </div>
                  );
                const { row } = l;
                return (
                  <div key={row.id} role="option" aria-selected={v.index === at} data-mission={row.id} style={style}
                    title={[...row.missions.slice(0, 12), row.script, row.id].join("\n")}
                    className={cx("nav-row", v.index === at && "nav-row-active", row.modified && "nav-row-changed", row.own && "nav-row-added")}
                    onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                    <span className="nav-name">{row.name}{isDirty(missionDoc(row.id)) && " *"}</span>
                    {row.missions.length > 1 && <span className="nav-id mission-count" title={t("%1 missions or variants", row.missions.length)}>{row.missions.length}</span>}
                    {(row.modified || row.own) && <span className="nav-mark" title={row.own ? t("New in your mod") : t("Changed by your mod")} />}
                  </div>
                );
              })}
            </div>
          </div>
        )}
      {making && <NewMissionDialog levels={levels} onClose={() => setMaking(false)} />}
    </div>
  );
}
