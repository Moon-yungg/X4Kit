// An area's side bar: its kinds of things, and the chosen kind's list by group. A click looks (preview tab), a double
// click or an edit keeps the tab.
import { useVirtualizer } from "@tanstack/react-virtual";
import { Fragment, useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { notLoaded, showExtension, whyNotLoaded } from "../shell/notLoaded";
import { useGame } from "../game";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, GameText, IconButton, SearchField, Skeleton, useRowHeight } from "../ui";
import { groupHeading } from "../ui/groupHeading";
import "../ships/ships.css";
import { MyShips } from "../ships/MyShips";
import { ImportPlan } from "../stations/ImportPlan";
import { GateModelList } from "../ships/GateModels";
import { PadList } from "../ships/LandingPads";
import { SkyList } from "../sky/Skies";
import { columnsOf } from "./columns";
import { entityDoc, isDirty, kMap, kResearchTree, tableDoc, useDraftVersion } from "./drafts";
import { NewEntityDialog, newLabel, restore } from "./EntityDocument";
import { NewFactionDialog } from "./NewFaction";
import { NewJobDialog } from "./FactionJobs";
import { EntityIcon } from "./EntityIcon";
import { modName, modOf, inSteps, kindGlyph, useEntities, useKinds, useRemoved, type Summary } from "./model";
import { useGalaxyMembers } from "../map/galaxyChoice";
import { folded } from "../folded";

type Line = { group: string; count: number; open: boolean } | { row: Summary; gone?: boolean };
const kLandingPads = "landingpad";
const kSkies = "sky";
const kGateModels = "gatemodel";
const kGone = "\0removed";  // the group of what the mod took out, always the last

export function EntityNavigator({ area }: { area: string }) {
  const kinds = useKinds().filter((k) => k.area === area);
  const [chosen, setChosen] = useViewState<Record<string, string>>("navigatorKind", {});
  const landing = area === "ships" && chosen[area] === kLandingPads;  // (no entity kind: a pad is made of files, not of fields)
  const skies = area === "universe" && chosen[area] === kSkies;  // (likewise)
  const gates = area === "universe" && chosen[area] === kGateModels;
  const apart = landing || skies || gates;
  const kind = kinds.find((k) => k.id === chosen[area]) ?? kinds[0];
  const { rows: all, error } = useEntities(kind?.id);
  // sectors and clusters: those of the galaxy chosen on the map (a mod may bring a galaxy of its own)
  const members = useGalaxyMembers(kind?.id === "sector" || kind?.id === "cluster");
  const rows = useMemo(() => {
    if (!all || !members || (kind?.id !== "sector" && kind?.id !== "cluster")) return all;
    const of = kind.id === "sector" ? members.sectors : members.clusters;
    return of.size ? all.filter((r) => of.has(r.id.toLowerCase())) : all;
  }, [all, members, kind?.id]);
  const removed = useRemoved(kind?.id);
  const [query, setQuery] = useState("");
  const [onlyMine, setOnlyMine] = useState(false);
  const [closed, setClosed] = useState<ReadonlySet<string>>(new Set());
  const { active } = useWorkbench();
  useDraftVersion();
  const height = useRowHeight();
  const box = useRef<HTMLDivElement>(null);

  const twice = useMemo(() => {
    const seen = new Set<string>(), again = new Set<string>();
    for (const r of rows ?? []) (seen.has(r.name) ? again : seen).add(r.name);
    return again;
  }, [rows]);
  const lines = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const hits = (rows ?? []).filter((r) => (!onlyMine || r.modified || r.added) && words.every((w) => folded(`${r.name} ${r.id} ${modOf(r)}`).includes(w)));
    if (!kind || !inSteps(kind.id)) hits.sort((a, b) => a.name.localeCompare(b.name));
    const groups = new Map<string, Summary[]>();
    for (const r of hits) {
      const g = r.groupName ? t(r.groupName) : "";
      groups.set(g, [...(groups.get(g) ?? []), r]);
    }
    const there = new Set(rows?.map((r) => r.id));  // (the two lists come one after the other)
    const lost = removed.filter((r) => !there.has(r.id) && words.every((w) => folded(`${r.name} ${r.id}`).includes(w))).sort((a, b) => a.name.localeCompare(b.name));
    const lostOpen = words.length > 0 || !closed.has(kGone);
    const last: Line[] = lost.length ? [{ group: kGone, count: lost.length, open: lostOpen }, ...(lostOpen ? lost.map((row): Line => ({ row, gone: true })) : [])] : [];
    if (groups.size <= 1) return [...hits.map((row): Line => ({ row })), ...last];
    // sizes keep the game's order; names sort; what has no group stands last
    const order = [...groups.keys()].sort((a, b) => (a === "" ? 1 : b === "" ? -1 : sizeRank(a) - sizeRank(b) || a.localeCompare(b)));
    return [...order.flatMap((g): Line[] => {
      const list = groups.get(g)!;
      const open = words.length > 0 || !closed.has(g);
      return [{ group: g, count: list.length, open }, ...(open ? list.map((row): Line => ({ row })) : [])];
    }), ...last];
  }, [rows, removed, query, onlyMine, closed, kind]);

  const { installed } = useGame();
  const [making, setMaking] = useState(false), [importing, setImporting] = useState(false);
  const away = useMemo(() => (rows ? notLoaded(installed, query, !lines.length).slice(0, 3) : []), [installed, query, rows, lines]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  const at = lines.findIndex((l) => "row" in l && kind && entityDoc(kind.id, l.row.id) === active);
  const show = (i: number, preview: boolean) => {
    const l = lines[i];
    if (!l || !kind) return;
    if ("row" in l) {
      const doc = entityDoc(kind.id, l.row.id);
      openDocument(doc, { preview });
      if (!preview) pinDocument(doc);
    } else {
      const next = new Set(closed);
      if (!next.delete(l.group)) next.add(l.group);
      setClosed(next);
    }
  };
  if (!kind) return <Skeleton />;
  return (
    <div className="navigator">
      {area === "ships" && (  // (own models as ships: ships/ShipImport.tsx)
        <div className="ship-new"><Button icon={Glyph.Import} variant="primary" onClick={() => openDocument("newship:new")}>{t("Import a ship")}</Button>
          <Button icon={Glyph.Import} onClick={() => openDocument("newweapon:new")}>{t("Import a weapon")}</Button>
          <Button icon={Glyph.Import} onClick={() => openDocument("newcockpit:new")}>{t("Import a cockpit, bridge or room")}</Button>
          <Button icon={Glyph.Eye} onClick={() => openDocument("interiors")}>{t("Look at cockpits and rooms")}</Button></div>
      )}
      {area === "stations" && (
        <div className="ship-new"><Button icon={Glyph.Import} variant="primary" onClick={() => openDocument("newmodule:new")}>{t("Import a station module")}</Button></div>
      )}
      {area === "ships" && <MyShips />}
      {area === "ships" && <MyShips kind="weapon" />}
      {area === "ships" && <MyShips kind="cockpit" />}
      {area === "stations" && <MyShips kind="module" />}
      {area === "universe" && (  // (a page, not a list: what is below stays)
        <div className="nav-map"><button type="button" className="nav-kind" data-open-map aria-current={active === kMap ? "page" : undefined} onClick={() => openDocument(kMap)}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Map)}</span>
          {t("Galaxy map")}
        </button></div>
      )}
      <div className="nav-kinds" role="tablist" aria-orientation="vertical">
        {kinds.map((k) => (<Fragment key={k.id}>
          <button type="button" role="tab" aria-selected={k === kind && !apart} className={cx("nav-kind", k === kind && !apart && "nav-kind-active")}
            onClick={() => {
              setChosen({ ...chosen, [area]: k.id });
              setQuery("");
            }}>
            <span className="ui-glyph" aria-hidden="true">{glyph(kindGlyph(k))}</span>
            {t(k.plural)}
            {k === kind && !apart && rows && <span className="nav-count">{rows.length.toLocaleString(document.documentElement.lang || undefined)}</span>}
          </button>
          {k.id === "cluster" && (
            <button type="button" role="tab" aria-selected={skies} data-kind={kSkies} className={cx("nav-kind", skies && "nav-kind-active")} onClick={() => setChosen({ ...chosen, [area]: kSkies })}>
              <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Planet)}</span>
              {t("Skies")}
            </button>
          )}
          {k.id === "cluster" && (
            <button type="button" role="tab" aria-selected={gates} data-kind={kGateModels} className={cx("nav-kind", gates && "nav-kind-active")} onClick={() => setChosen({ ...chosen, [area]: kGateModels })}>
              <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Routes)}</span>
              {t("Gates and highways")}
            </button>
          )}
        </Fragment>))}
        {area === "ships" && (
          <button type="button" role="tab" aria-selected={landing} data-kind={kLandingPads} className={cx("nav-kind", landing && "nav-kind-active")} onClick={() => setChosen({ ...chosen, [area]: kLandingPads })}>
            <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Download)}</span>
            {t("Landing pads")}
          </button>
        )}
      </div>
      {landing ? <PadList /> : skies ? <SkyList /> : gates ? <GateModelList /> : <>
      {kind.id === "research" && <div className="ship-new"><Button icon={Glyph.Routes} onClick={() => openDocument(kResearchTree)}>{t("Research tree")}</Button></div>}
      {kind.canCreate && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-entity onClick={() => setMaking(true)}>{newLabel(kind.id)}</Button></div>}
      {kind.id === "stationplan" && <div className="ship-new"><Button icon={Glyph.Import} data-import-plan onClick={() => setImporting(true)}>{t("Import from the game")}</Button></div>}
      {importing && <ImportPlan onClose={() => setImporting(false)} />}
      {kind.id === "faction" && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-faction onClick={() => setMaking(true)}>{t("New faction")}</Button></div>}
      {kind.id === "job" && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-job onClick={() => setMaking(true)}>{t("New job")}</Button></div>}
      {making && (kind.id === "job" ? <NewJobDialog onClose={() => setMaking(false)} /> : kind.id === "faction" ? <NewFactionDialog onClose={() => setMaking(false)} /> : <NewEntityDialog kind={kind.id} onClose={() => setMaking(false)} />)}
      <div className="nav-search">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t(kind.plural))} list={box} />
        <button type="button" className={cx("nav-mine", onlyMine && "nav-mine-on")} aria-pressed={onlyMine} title={t("Only what your mod changes")} onClick={() => setOnlyMine(!onlyMine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
        {columnsOf(kind).length > 0 && (
          <button type="button" className="nav-mine" data-command="compare" title={t("Compare in a table")} aria-label={t("Compare in a table")} onClick={() => openDocument(tableDoc(kind.id))}>
            <span className="ui-glyph">{glyph(Glyph.Table)}</span>
          </button>
        )}
      </div>
      {away.map((e) => (
        <button key={e.folder} type="button" className="nav-away" data-not-loaded={e.id} onClick={() => showExtension(e.id)}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Warning)}</span>
          <span>{t("%1 is not loaded: %2", e.name || e.id, whyNotLoaded(e))}</span>
        </button>
      ))}
      {error ? <ErrorState title={t("The list could not be read")} error={error} />
        : !rows ? <Skeleton />
        : lines.length === 0 ? <EmptyState title={onlyMine ? t("Your mod changes nothing here yet") : t("Nothing found")} />
        : (
          <div ref={box} className="nav-list" role="listbox" aria-label={t(kind.plural)} tabIndex={0}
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
                    <div key={"g:" + l.group} className="nav-group" style={style} {...groupHeading(l.open, () => show(v.index, true))}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(l.open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                      {l.group === kGone ? t("Removed by your mod") : l.group || t("Other")}
                      <span className="nav-count">{l.count}</span>
                    </div>
                  );
                const doc = entityDoc(kind.id, l.row.id);
                return (
                  <div key={(l.gone ? "x:" : "") + l.row.id} role="option" aria-selected={v.index === at} data-entity={l.row.id} title={[l.row.id, modName(l.row)].filter(Boolean).join(" \u00B7 ")} style={style}
                    className={cx("nav-row", v.index === at && "nav-row-active", l.row.modified && "nav-row-changed", l.row.added && "nav-row-added", l.gone && "nav-row-gone")}
                    onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                    <EntityIcon kind={kind.id} icon={l.row.icon} />
                    <span className="nav-name">{l.row.marked ? <GameText text={l.row.marked} /> : l.row.name}{isDirty(doc) && " *"}{twice.has(l.row.name) && l.row.name !== l.row.id && <span className="nav-id">{l.row.id}</span>}</span>
                    {(l.row.modified || l.row.added) && <span className="nav-mark" title={l.row.added ? t("New in your mod") : t("Changed by your mod")} />}
                    {l.gone && <IconButton icon={Glyph.Undo} label={t("Restore %1", l.row.name)} onClick={(e) => {
                      e.stopPropagation();
                      void restore(kind.id, l.row.id, l.row.name);
                    }} />}
                  </div>
                );
              })}
            </div>
          </div>
        )}
      </>}
    </div>
  );
}

const sizeRank = (g: string) => {
  const m = /\((XS|S|M|L|XL)\)$/.exec(g);
  return m ? ["XS", "S", "M", "L", "XL"].indexOf(m[1]) : 9;
};
