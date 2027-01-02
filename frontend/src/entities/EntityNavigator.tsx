// An area's side bar: its kinds of things, and the chosen kind's list by group. A click looks (preview tab), a double
// click or an edit keeps the tab.
import { useVirtualizer } from "@tanstack/react-virtual";
import { Fragment, useEffect, useMemo, useRef, useState } from "react";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { useViewState } from "../services/viewState";
import { notLoaded, showExtension, whyNotLoaded } from "../shell/notLoaded";
import { useGame } from "../game";
import { openDocument, pinDocument, useWorkbench } from "../shell/workbench";
import { Button, cx, EmptyState, ErrorState, GameText, IconButton, SearchField, Skeleton, useRowHeight } from "../ui";
import { ContextMenu } from "../ui/ContextMenu";
import { groupHeading } from "../ui/groupHeading";
import "../ships/ships.css";
import { MyShips } from "../ships/MyShips";
import { ImportPlan } from "../stations/ImportPlan";
import { GateModelList } from "../ships/GateModels";
import { PadList } from "../ships/LandingPads";
import { SkyList } from "../sky/Skies";
import { columnsOf } from "./columns";
import { entityDoc, isDirty, kMap, kResearchTree, parseEntityDoc, tableDoc, useDraftVersion } from "./drafts";
import { NewEntityDialog, newLabel, restore } from "./EntityDocument";
import { NewFactionDialog } from "./NewFaction";
import { NewJobDialog } from "./FactionJobs";
import { NewEventDialog } from "./NewEvent";
import { NewWorldDialog } from "./NewWorld";
import { EntityPicker } from "./EntityPicker";
import { makeOnMap } from "../map/mapFocus";
import { EntityIcon } from "./EntityIcon";
import { modName, modOf, inSteps, kindGlyph, useEntities, useKinds, useRemoved, type Kind, type Summary } from "./model";
import { entriesOf, type MenuEntry } from "./menu";
import { OwnScreens, ScreenPages } from "../interface/InterfaceNavigator";
import { useGalaxyMembers } from "../map/galaxyChoice";
import { folded } from "../folded";

type Line = { group: string; title?: string; of?: string; deep?: boolean; count: number; open: boolean } | { row: Summary; kind: string; gone?: boolean; below?: boolean; count?: number; open?: boolean };
const kLandingPads = "landingpad";
const kOwnScreens = "ownscreens";
const kSkies = "sky";
const kGateModels = "gatemodel";
const kOfKind = "\0kind:";  // the heading of one of several lists
const kBelow = "\0below:";  // what is folded: the entries of the one of this id
const kGone = "\0removed";  // the group of what the mod took out, always the last

export function EntityNavigator({ area }: { area: string }) {
  const known = useKinds(), every = known.filter((k) => k.area === area), entries = useMemo(() => entriesOf(area, known), [area, known]);
  const [chosen, setChosen] = useViewState<Record<string, string>>("navigatorKind", {});
  const landing = area === "ships" && chosen[area] === kLandingPads;  // (no entity kind: a pad is made of files, not of fields)
  const skies = area === "universe" && chosen[area] === kSkies;  // (likewise)
  const gates = area === "universe" && chosen[area] === kGateModels;
  const screens = area === "interface" && (chosen[area] ?? kOwnScreens) === kOwnScreens;  // (panels and menus of the mod)
  const apart = landing || skies || gates || screens;
  const picked = entries.find((e) => e.id === chosen[area]) ?? entries[0];
  const several = (picked?.kinds.length ?? 0) > 1;
  const kind = picked?.glyph;  // (of several lists: the one the entry is named after)
  const { rows: all, error: listError } = useEntities(several ? undefined : kind?.id);
  const slots = [0, 1, 2].map((i) => (several ? picked.kinds[i] : undefined));  // (kSlots: hooks cannot be counted out)
  const lists = [useEntities(slots[0]?.id), useEntities(slots[1]?.id), useEntities(slots[2]?.id)];
  const gone = [useRemoved(slots[0]?.id), useRemoved(slots[1]?.id), useRemoved(slots[2]?.id)];
  const error = listError || (several ? lists.map((l) => l.error).find(Boolean) ?? "" : "");
  // what belongs to one of them each stands below it (the answers of a diplomatic event)
  const part = every.find((k) => k.under === kind?.id);
  const { rows: allParts, error: partsError } = useEntities(part?.id);
  // (a list with another one below its entries is called after both)
  const label = (e: MenuEntry) => (e.id === "cluster" ? t("Clusters and sectors") : e.id === "roomgroup" ? t("Rooms") : e.id === "propgroup" ? t("Furnishings") : t(e.label));
  // clusters and sectors: those of the galaxy chosen on the map (a mod may bring a galaxy of its own)
  const members = useGalaxyMembers(kind?.id === "cluster");
  const modules = useEntities(kind?.id === "targetpoint" ? "module" : undefined).rows;
  const [list0, list1, list2] = lists.map((l) => l.rows);
  const rows = useMemo(() => {
    if (several) {
      const parts = [list0, list1, list2].slice(0, picked.kinds.length);
      return parts.every((p) => p) ? parts.flatMap((p) => p!) : null;
    }
    if (kind?.id === "targetpoint") return modules && (all?.filter((r) => !modules.some((m) => m.macro?.toLowerCase() === r.macro?.toLowerCase())) ?? null);  // (the others: on their module's page)
    if (!all || kind?.id !== "cluster" || !members?.clusters.size) return all;
    return all.filter((r) => members.clusters.has(r.id.toLowerCase()));
  }, [all, members, modules, kind?.id, several, picked, list0, list1, list2]);
  const parts = useMemo(() => {
    if (!allParts || part?.id !== "sector" || !members?.sectors.size) return allParts;
    return allParts.filter((r) => members.sectors.has(r.id.toLowerCase())).map((r) => ({ ...r, group: members.of[r.id.toLowerCase()] }));
  }, [allParts, members, part?.id]);
  const removed = useRemoved(several ? undefined : kind?.id), removedParts = useRemoved(part?.id);
  const [query, setQuery] = useState("");
  const [onlyMine, setOnlyMine] = useState(false);
  const [closed, setClosed] = useState<ReadonlySet<string>>(new Set());  // groups; of those with entries below: folded the other way than usual
  const { active } = useWorkbench();
  useDraftVersion();
  const height = useRowHeight();
  const box = useRef<HTMLDivElement>(null);

  const twice = useMemo(() => {
    const again = new Set<Summary>();
    for (const list of several ? [list0, list1, list2] : [rows]) {  // (the same name in another list is no doubt: its heading tells)
      const first = new Map<string, Summary>();
      for (const r of list ?? []) {
        const other = first.get(r.name);
        if (other) again.add(other).add(r);
        else first.set(r.name, r);
      }
    }
    return again;
  }, [rows, several, list0, list1, list2]);
  const lines = useMemo(() => {
    const words = folded(query).split(/\s+/).filter(Boolean);
    const mine = (r: Summary) => !onlyMine || r.modified || r.added;
    const has = (r: Summary, more = "") => words.every((w) => folded(`${r.name} ${r.id} ${modOf(r)} ${more}`).includes(w));
    // (one that is found shows all of its own; one of its own that is found shows it, too)
    const found = new Map<string, Summary[]>();
    const names = new Map((part ? rows ?? [] : []).map((r) => [r.id.toLowerCase(), r])), alone: Summary[] = [];
    for (const p of parts ?? []) {
      const of = names.get(p.group?.toLowerCase() ?? "");
      if (!of && mine(p) && has(p)) alone.push(p);  // (its owner is not told: it stands for itself)
      if (of && mine(p) && has(p, `${of.name} ${of.id} ${modOf(of)}`)) found.set(of.id, [...(found.get(of.id) ?? []), p]);
    }
    const hits = (rows ?? []).filter((r) => (mine(r) && has(r)) || found.has(r.id));
    const entry = (row: Summary): Line[] => {
      const own = found.get(row.id);
      if (!kind || !part || !own) return [{ row, kind: kind?.id ?? "" }];
      const open = words.length > 0 || isOpen(closed, row.id, own.length);
      return [{ row, kind: kind.id, count: own.length, open }, ...(open ? own.map((p): Line => ({ row: p, kind: part.id, below: true })) : [])];
    };
    const lostOf = (from: Summary[], there: Summary[] | null, of: string) => {
      const ids = new Set(there?.map((r) => r.id));  // (the two lists come one after the other)
      return from.filter((r) => !ids.has(r.id) && words.every((w) => folded(`${r.name} ${r.id}`).includes(w))).sort((a, b) => a.name.localeCompare(b.name)).map((row): Line => ({ row, kind: of, gone: true }));
    };
    const onlyLost = (lost: Line[]): Line[] => {
      const open = words.length > 0 || !closed.has(kGone);
      return lost.length ? [{ group: kGone, count: lost.length, open }, ...(open ? lost : [])] : [];
    };
    if (several) {
      const all = [list0, list1, list2], long = picked.kinds.filter((_, i) => (all[i]?.length ?? 0) > 1);
      const ofOne = (k: Kind, i: number): Line[] => {
        const found = (all[i] ?? []).filter((r) => mine(r) && has(r, t(k.plural)));
        if (!inSteps(k.id)) found.sort((a, b) => a.name.localeCompare(b.name));
        if (!found.length) return [];
        const entry = (row: Summary): Line => ({ row, kind: k.id });
        if (!long.includes(k)) return found.map(entry);
        const groups = inGroups(found), heading = long.length > 1 || groups.length < 2;
        const open = !heading || words.length > 0 || closed.has(kOfKind + k.id) === picked.folded.includes(k.id);
        const inside = groups.length < 2 ? found.map(entry) : groups.flatMap(([g, list]): Line[] => {
          const key = k.id + ":" + g, open = words.length > 0 || !closed.has(key);
          return [{ group: key, title: g || t("Other"), deep: heading, count: list.length, open }, ...(open ? list.map(entry) : [])];
        });
        return [...(heading ? [{ group: kOfKind + k.id, title: t(k.plural), of: k.id, count: found.length, open }] : []), ...(open ? inside : [])];
      };
      const lost = onlyLost(picked.kinds.flatMap((k, i) => lostOf(gone[i], all[i], k.id)));
      return [...picked.kinds.flatMap(ofOne), ...lost];
    }
    if (!kind || !inSteps(kind.id)) hits.sort((a, b) => a.name.localeCompare(b.name));
    const groups = inGroups(hits);
    const last = onlyLost([...lostOf(removed, rows, kind?.id ?? ""), ...(part ? lostOf(removedParts, parts, part.id) : [])]);
    if (groups.length <= 1) return [...hits.flatMap(entry), ...alone.map((row): Line => ({ row, kind: part!.id })), ...last];
    return [...groups.flatMap(([g, list]): Line[] => {
      const open = words.length > 0 || !closed.has(g);
      return [{ group: g, count: list.length, open }, ...(open ? list.flatMap(entry) : [])];
    }), ...last];
  }, [rows, removed, parts, removedParts, part, query, onlyMine, closed, kind, several, picked, list0, list1, list2, ...gone]);

  // what is opened from elsewhere (the map, a link) shows where it stands
  useEffect(() => {
    const doc = parseEntityDoc(active);
    const at = part && doc?.kind === part.id ? parts?.find((p) => p.id === doc.id) : undefined;
    const of = at && rows?.find((r) => r.id.toLowerCase() === at.group?.toLowerCase());
    if (!of) return;
    const n = parts!.filter((p) => p.group === at.group).length;
    setClosed((now) => (isOpen(now, of.id, n) ? now : toggled(now, kBelow + of.id)));
  }, [active, parts, rows, part]);

  const { installed } = useGame();
  const here = parseEntityDoc(active);  // (a new sector is offered beside what is open)
  const clusterHere = here?.kind === "cluster" ? here.id : here?.kind === "sector" ? rows?.find((r) => r.id.toLowerCase() === members?.of[here.id.toLowerCase()])?.id : undefined;
  const [importAt, setImportAt] = useState<{ x: number; y: number } | null>(null);
  const [making, setMaking] = useState(false), [importing, setImporting] = useState(false);
  const away = useMemo(() => (rows ? notLoaded(installed, query, !lines.length).slice(0, 3) : []), [installed, query, rows, lines]);

  const virtual = useVirtualizer({ count: lines.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  const at = lines.findIndex((l) => "row" in l && entityDoc(l.kind, l.row.id) === active);
  const headings = lines.some((l) => "of" in l && l.of);  // (then each has the button of its table)
  const fold = (key: string) => setClosed(toggled(closed, key));
  const show = (i: number, preview: boolean) => {
    const l = lines[i];
    if (!l || !kind) return;
    if ("row" in l) {
      const doc = entityDoc(l.kind, l.row.id);
      openDocument(doc, { preview });
      if (!preview) pinDocument(doc);
    } else fold(l.group);
  };
  if (!kind || !picked) return <Skeleton />;
  return (
    <div className="navigator">
      {area === "ships" && (  // (own models as ships: ships/ShipImport.tsx)
        <div className="ship-new"><Button icon={Glyph.Import} variant="primary" data-import-model aria-haspopup="menu" onClick={(e) => {
          const r = e.currentTarget.getBoundingClientRect();
          setImportAt({ x: r.left, y: r.bottom + 2 });
        }}>{t("Import a model")}</Button>
          {importAt && <ContextMenu at={importAt} label={t("Import a model")} onClose={() => setImportAt(null)} items={[
            { id: "ship", label: t("Import a ship"), run: () => openDocument("newship:new") },
            { id: "weapon", label: t("Import a weapon"), run: () => openDocument("newweapon:new") },
            { id: "cockpit", label: t("Import a cockpit, bridge or room"), run: () => openDocument("newcockpit:new") },
          ]} />}
          <Button icon={Glyph.Eye} onClick={() => openDocument("interiors")}>{t("Look at cockpits and rooms")}</Button></div>
      )}
      {area === "stations" && (
        <div className="ship-new"><Button icon={Glyph.Import} variant="primary" onClick={() => openDocument("newmodule:new")}>{t("Import a station module")}</Button></div>
      )}
      {area === "ships" && <MyShips />}
      {area === "ships" && <MyShips kind="weapon" />}
      {area === "ships" && <MyShips kind="cockpit" />}
      {area === "stations" && <MyShips kind="module" />}
      {area === "interface" && <ScreenPages />}
      {area === "universe" && (  // (a page, not a list: what is below stays)
        <div className="nav-map"><button type="button" className="nav-kind" data-open-map aria-current={active === kMap ? "page" : undefined} onClick={() => openDocument(kMap)}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Map)}</span>
          {t("Galaxy map")}
        </button></div>
      )}
      <div className="nav-kinds" role="tablist" aria-orientation="vertical">
        {area === "interface" && (
          <button type="button" role="tab" aria-selected={screens} data-kind={kOwnScreens} className={cx("nav-kind", screens && "nav-kind-active")} onClick={() => setChosen({ ...chosen, [area]: kOwnScreens })}>
            <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Window)}</span>
            {t("Panels and menus of your mod")}
          </button>
        )}
        {entries.map((k) => (<Fragment key={k.id}>
          <button type="button" role="tab" aria-selected={k === picked && !apart} data-kind={k.id} className={cx("nav-kind", k === picked && !apart && "nav-kind-active")}
            onClick={() => {
              setChosen({ ...chosen, [area]: k.id });
              setQuery("");
            }}>
            <span className="ui-glyph" aria-hidden="true">{glyph(kindGlyph(k.glyph))}</span>
            {label(k)}
            {k === picked && !apart && rows && <span className="nav-count">{(rows.length + (kind.id === "cluster" ? parts?.length ?? 0 : 0)).toLocaleString(document.documentElement.lang || undefined)}</span>}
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
      {landing ? <PadList /> : skies ? <SkyList /> : gates ? <GateModelList /> : screens ? <OwnScreens /> : <>
      {kind.id === "research" && <div className="ship-new"><Button icon={Glyph.Routes} onClick={() => openDocument(kResearchTree)}>{t("Research tree")}</Button></div>}
      {kind.canCreate && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-entity onClick={() => setMaking(true)}>{newLabel(kind.id)}</Button></div>}
      {kind.id === "cluster" && <div className="ship-new">
        <Button icon={Glyph.Add} variant="primary" data-new-cluster onClick={() => makeOnMap("cluster")}>{t("New cluster")}</Button>
        <Button icon={Glyph.Add} data-new-sector onClick={() => setMaking(true)}>{t("New sector")}</Button></div>}
      {kind.id === "stationplan" && <div className="ship-new"><Button icon={Glyph.Import} data-import-plan onClick={() => setImporting(true)}>{t("Import from the game")}</Button></div>}
      {importing && <ImportPlan onClose={() => setImporting(false)} />}
      {kind.id === "faction" && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-faction onClick={() => setMaking(true)}>{t("New faction")}</Button></div>}
      {kind.id === "job" && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-job onClick={() => setMaking(true)}>{t("New job")}</Button></div>}
      {kind.id === "terraforming" && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-world onClick={() => setMaking(true)}>{t("New world")}</Button></div>}
      {kind.id === "diplomacyevent" && <div className="ship-new"><Button icon={Glyph.Add} variant="primary" data-new-event onClick={() => setMaking(true)}>{t("New event")}</Button></div>}
      {making && (kind.id === "diplomacyevent" ? <NewEventDialog onClose={() => setMaking(false)} /> : kind.id === "cluster" ? <EntityPicker kind="cluster" title={t("Cluster")} current={clusterHere} filter={(r) => !members?.clusters.size || members.clusters.has(r.id.toLowerCase())}
        onCancel={() => setMaking(false)} onPick={(id) => (setMaking(false), makeOnMap("sector", id))} /> : kind.id === "terraforming" ? <NewWorldDialog onClose={() => setMaking(false)} /> : kind.id === "job" ? <NewJobDialog onClose={() => setMaking(false)} /> : kind.id === "faction" ? <NewFactionDialog onClose={() => setMaking(false)} /> : <NewEntityDialog kind={kind.id} onClose={() => setMaking(false)} />)}
      <div className="nav-search">
        <SearchField value={query} onChange={setQuery} placeholder={t("Search %1", label(picked))} list={box} />
        <button type="button" className={cx("nav-mine", onlyMine && "nav-mine-on")} aria-pressed={onlyMine} title={t("Only what your mod changes")} onClick={() => setOnlyMine(!onlyMine)}>
          <span className="ui-glyph">{glyph(Glyph.Edit)}</span>
        </button>
        {!headings && columnsOf(kind).length > 0 && (
          <button type="button" className="nav-mine" data-command="compare" title={t("Compare in a table")} aria-label={t("Compare in a table")} onClick={() => openDocument(tableDoc(kind.id))}>
            <span className="ui-glyph">{glyph(Glyph.Table)}</span>
          </button>
        )}
        {part && columnsOf(part).length > 0 && (
          <button type="button" className="nav-mine" data-command="compare-parts" title={t("Compare: %1", t(part.plural))} aria-label={t("Compare: %1", t(part.plural))} onClick={() => openDocument(tableDoc(part.id))}>
            <span className="ui-glyph">{glyph(Glyph.List)}</span>
          </button>
        )}
      </div>
      {away.map((e) => (
        <button key={e.folder} type="button" className="nav-away" data-not-loaded={e.id} onClick={() => showExtension(e.id)}>
          <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Warning)}</span>
          <span>{t("%1 is not loaded: %2", e.name || e.id, whyNotLoaded(e))}</span>
        </button>
      ))}
      {error || partsError ? <ErrorState title={t("The list could not be read")} error={error || partsError} />
        : !rows || (part && !parts) ? <Skeleton />
        : lines.length === 0 ? <EmptyState title={onlyMine ? t("Your mod changes nothing here yet") : t("Nothing found")} />
        : (
          <div ref={box} className="nav-list" role={part ? "tree" : "listbox"} aria-label={label(picked)} tabIndex={0}
            onKeyDown={(e) => {
              const step = e.key === "ArrowDown" ? 1 : e.key === "ArrowUp" ? -1 : 0;
              if (e.key === "Enter" && at >= 0) show(at, false);
              const l = lines[at];
              if (l && "row" in l && !query.trim() && ((e.key === "ArrowLeft" && (l.below || l.open)) || (e.key === "ArrowRight" && l.open === false))) {
                e.preventDefault();
                if (!l.below) return fold(kBelow + l.row.id);
                let up = at;
                while ((lines[up] as { below?: boolean }).below) up--;
                return show(up, true);
              }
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
                    <div key={"g:" + l.group} className={cx("nav-group", l.deep && "nav-group-deep")} data-heading={l.of} style={style} {...groupHeading(l.open, () => show(v.index, true))}>
                      <span className="ui-glyph" aria-hidden="true">{glyph(l.open ? Glyph.ChevronDown : Glyph.ChevronRight)}</span>
                      {l.title ?? (l.group === kGone ? t("Removed by your mod") : l.group || t("Other"))}
                      <span className="nav-count">{l.count}</span>
                      {l.of && columnsOf(picked.kinds.find((k) => k.id === l.of)!).length > 0 && (
                        <button type="button" className="nav-mine" data-command="compare" title={t("Compare in a table")} aria-label={t("Compare: %1", l.title!)} onKeyDown={(e) => e.stopPropagation()}
                          onClick={(e) => (e.stopPropagation(), openDocument(tableDoc(l.of!)))}><span className="ui-glyph">{glyph(Glyph.Table)}</span></button>
                      )}
                    </div>
                  );
                const doc = entityDoc(l.kind, l.row.id);
                return (
                  <div key={(l.gone ? "x:" : "") + l.kind + ":" + l.row.id} role={part ? "treeitem" : "option"} aria-level={part ? (l.below ? 2 : 1) : undefined} aria-expanded={l.open} aria-selected={v.index === at} data-entity={l.row.id} title={[l.row.id, modName(l.row)].filter(Boolean).join(" \u00B7 ")} style={style}
                    className={cx("nav-row", v.index === at && "nav-row-active", l.row.modified && "nav-row-changed", l.row.added && "nav-row-added", l.gone && "nav-row-gone", l.below && "nav-row-below", l.count !== undefined && "nav-row-above")}
                    onClick={() => show(v.index, true)} onDoubleClick={() => show(v.index, false)}>
                    {l.count !== undefined && <button type="button" className="ui-glyph nav-fold" tabIndex={-1} aria-label={l.open ? t("Collapse") : t("Expand")} onDoubleClick={(e) => e.stopPropagation()}
                      onClick={(e) => (e.stopPropagation(), fold(kBelow + l.row.id))}>{glyph(l.open ? Glyph.ChevronDown : Glyph.ChevronRight)}</button>}
                    <EntityIcon kind={l.kind} icon={l.row.icon} />
                    <span className="nav-name">{l.row.marked ? <GameText text={l.row.marked} /> : l.row.name}{isDirty(doc) && " *"}{!l.below && twice.has(l.row) && l.row.name !== l.row.id && <span className="nav-id">{l.row.id}</span>}</span>
                    {(l.row.modified || l.row.added) && <span className="nav-mark" title={l.row.added ? t("New in your mod") : t("Changed by your mod")} />}
                    {l.gone && <IconButton icon={Glyph.Undo} label={t("Restore %1", l.row.name)} onClick={(e) => {
                      e.stopPropagation();
                      void restore(l.kind, l.row.id, l.row.name);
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

// one entry below is folded away at first: most clusters are one sector, and every name would stand there twice
const isOpen = (closed: ReadonlySet<string>, id: string, below: number) => below > 1 !== closed.has(kBelow + id);
const toggled = (set: ReadonlySet<string>, key: string) => {
  const next = new Set(set);
  if (!next.delete(key)) next.add(key);
  return next;
};

// sizes keep the game's order; names sort; what has no group stands last
const inGroups = (rows: Summary[]): [string, Summary[]][] => {
  const groups = new Map<string, Summary[]>();
  for (const r of rows) {
    const g = r.groupName ? t(r.groupName) : "";
    groups.set(g, [...(groups.get(g) ?? []), r]);
  }
  return [...groups].sort(([a], [b]) => (a === "" ? 1 : b === "" ? -1 : sizeRank(a) - sizeRank(b) || a.localeCompare(b)));
};
const sizeRank = (g: string) => {
  const m = /\((XS|S|M|L|XL)\)$/.exec(g);
  return m ? ["XS", "S", "M", "L", "XL"].indexOf(m[1]) : 9;
};
