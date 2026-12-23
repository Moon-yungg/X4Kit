// The research as a tree: what must be researched before what, what a research costs and which blueprints it opens. A
// line drawn from one card to another is a requirement of the second; edits are the drafts of the research's own form
import { shortcutText } from "../shell/commands";
import { useEffect, useMemo, useRef, useState, type PointerEvent as ReactPointerEvent } from "react";
import { request } from "../bridge";
import { discard, draftOf, entityDoc, forgetSaved, isDirty, justSaved, kResearchTree, redo, setTableField, tableSteps, undo, useDraftVersion } from "../entities/drafts";
import { EntityIcon } from "../entities/EntityIcon";
import { EntityPicker } from "../entities/EntityPicker";
import { showNumber } from "../entities/fields";
import { plainSummary, type Summary, type Value } from "../entities/model";
import { gameLanguage, useGame, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph } from "../icons";
import { saveDocument } from "../shell/documents";
import { openDocument } from "../shell/workbench";
import { Button, cx, EmptyState, EntityLink, ErrorState, GameText, IconButton, SearchField, Skeleton, Switch, toast, Toolbar, ToolbarSpacer } from "../ui";
import { CARD_H, CARD_W, layOut, reach } from "./tree";
import { folded } from "../folded";
import "../map/map.css";
import "./research.css";

interface Row {
  summary: Summary;
  time: number;
  place: number | null;
  mission: boolean;
  hidden: boolean;
  needs: Value;
  cost: { id: string; name: string; amount: number }[];
  unlocks: { kind: string; id: string; name: string }[];
}
type Research = Omit<Row, "needs"> & { id: string; name: string; needs: string[]; saved: Value };

const needIds = (v: Value | undefined) => (v?.rows ?? []).map((r) => r.ware?.text ?? "").filter(Boolean);
function duration(seconds: number): string {
  const h = Math.floor(seconds / 3600), m = Math.floor((seconds % 3600) / 60), s = Math.round(seconds % 60);
  return [h && t("%1 h", h), m && t("%1 min", m), (s || (!h && !m)) && t("%1 s", s)].filter(Boolean).join(" ");
}

function useResearch(): { rows: Row[] | null; error: string } {
  const generation = useGeneration();
  const ready = useGame().state === "ready";
  const [state, setState] = useState<{ rows: Row[] | null; error: string }>({ rows: null, error: "" });
  useEffect(() => {
    if (!ready) return;
    let live = true;
    request<Row[]>("entity.research", { lang: gameLanguage() }).then((rows) => {
      if (!live) return;
      rows.forEach((r) => forgetSaved(entityDoc("research", r.summary.id)));
      setState({ rows: rows.map((r) => ({ ...r, summary: plainSummary(r.summary) })), error: "" });
    }, (e: Error) => live && setState((s) => ({ ...s, error: e.message })));
    return () => {
      live = false;
    };
  }, [generation, ready]);
  return state;
}

const kEdge = 32;  // px: this near the edge a pulled line moves the tree

export function ResearchTree() {
  const { rows, error } = useResearch();
  const drafts = useDraftVersion();
  const [all, setAll] = useState(true);
  const [query, setQuery] = useState("");
  const [selected, setSelected] = useState("");
  const [picking, setPicking] = useState(false);
  const [pull, setPull] = useState<{ from: string; x: number; y: number; to: string } | null>(null);
  const board = useRef<HTMLDivElement>(null);

  // as the drafts have it
  const list = useMemo(() => (rows ?? []).map((r): Research => {
    const doc = entityDoc("research", r.summary.id), changes = draftOf(doc).changes, saved = justSaved(doc);
    return { ...r, id: r.summary.id, name: changes.name?.text ?? saved?.name?.text ?? r.summary.name, saved: saved?.needs ?? r.needs, needs: needIds(changes.needs ?? saved?.needs ?? r.needs) };
  }), [rows, drafts]);
  const byId = useMemo(() => new Map(list.map((r) => [r.id, r])), [list]);
  const shown = useMemo(() => list.filter((r) => all || (!r.mission && !r.hidden)), [list, all]);
  const layout = useMemo(() => layOut(shown), [shown]);
  const leads = useMemo(() => {
    const out = new Map<string, string[]>();
    for (const r of list) for (const n of r.needs) out.set(n, [...(out.get(n) ?? []), r.id]);
    return out;
  }, [list]);
  const needsOf = (id: string) => byId.get(id)?.needs ?? [];
  const leadsOf = (id: string) => leads.get(id) ?? [];
  const current = byId.get(selected);
  const before = useMemo(() => (current ? reach(current.id, needsOf) : new Set<string>()), [current, byId]);
  const after = useMemo(() => (current ? reach(current.id, leadsOf) : new Set<string>()), [current, leads]);

  const setNeeds = (r: Research, ids: string[]) => {
    const old = new Map((r.saved.rows ?? []).map((row) => [row.ware?.text ?? "", row]));
    const next = ids.map((id) => old.get(id) ?? { ware: { text: id, display: byId.get(id)?.name ?? id } });
    setTableField(kResearchTree, entityDoc("research", r.id), [{ key: "needs", value: { text: "", rows: next }, saved: r.saved }]);
  };
  const connect = (from: string, to: string) => {
    const r = byId.get(to);
    if (!r || from === to || r.needs.includes(from)) return;
    if (reach(from, needsOf).has(to)) toast(t("%1 is needed for %2 already: the two would wait for each other.", r.name, byId.get(from)?.name ?? from), { severity: "warning" });
    else {
      setNeeds(r, [...r.needs, from]);
      setSelected(to);
    }
  };

  // pulling a line out of a card's right edge
  const point = (e: ReactPointerEvent) => {
    const r = board.current!.getBoundingClientRect();
    return { x: e.clientX - r.left, y: e.clientY - r.top };
  };
  const under = (e: ReactPointerEvent) => document.elementFromPoint(e.clientX, e.clientY)?.closest("[data-research]")?.getAttribute("data-research") ?? "";
  const handle = (id: string) => ({
    onPointerDown: (e: ReactPointerEvent) => {
      if (e.button !== 0) return;
      e.currentTarget.setPointerCapture(e.pointerId);
      setPull({ from: id, to: "", ...point(e) });
    },
    onPointerMove: (e: ReactPointerEvent) => {
      if (!pull) return;
      // at the edge the tree moves on, so that a line reaches what is out of sight
      const box = board.current!.parentElement!, r = box.getBoundingClientRect();
      const pushed = (at: number, low: number, high: number) => (at > high - kEdge ? 1 : at < low + kEdge ? -1 : 0) * kEdge / 2;
      box.scrollBy(pushed(e.clientX, r.left, r.right), pushed(e.clientY, r.top, r.bottom));
      setPull({ from: id, to: under(e), ...point(e) });
    },
    onPointerUp: (e: ReactPointerEvent) => {
      if (pull) connect(id, under(e));
      setPull(null);
    },
    onPointerCancel: () => setPull(null),
  });

  if (error && !rows) return <ErrorState title={t("The research could not be read")} error={error} />;
  if (!rows) return <Skeleton />;
  const words = folded(query).split(/\s+/).filter(Boolean);
  const hit = (r: Research) => words.every((w) => folded(`${r.name} ${r.id}`).includes(w));
  const dim = (r: Research) => (words.length ? !hit(r) : !!current && r.id !== current.id && !before.has(r.id) && !after.has(r.id));
  const dirty = isDirty(kResearchTree), steps = tableSteps(kResearchTree);
  const near = (from: string, to: string) => !!current && ((to === current.id || before.has(to)) && before.has(from) || (from === current.id || after.has(from)) && after.has(to));
  const card = (r: Research, at?: { x: number; y: number }) => (
    <div key={r.id} data-research={r.id} style={at && { position: "absolute", transform: `translate(${at.x}px, ${at.y}px)` }}
      className={cx("research-card", r.id === selected && "research-card-selected", before.has(r.id) && "research-card-before", after.has(r.id) && "research-card-after",
        (r.mission || r.hidden) && "research-card-outside", dim(r) && "research-card-dim", pull?.to === r.id && pull.from !== r.id && "research-card-target")}>
      <button type="button" className="research-card-main" title={r.id} aria-pressed={r.id === selected} onClick={() => setSelected(r.id === selected ? "" : r.id)} onDoubleClick={() => openDocument(entityDoc("research", r.id))}>
        <EntityIcon kind="research" icon={r.summary.icon} size={18} />
        <span className="research-card-text">
          <span className="research-card-name"><GameText text={r.name} />{isDirty(entityDoc("research", r.id)) && " *"}</span>
          <span className="research-card-sub">{r.mission ? t("By a mission") : r.hidden ? t("Not in the menu") : duration(r.time)}</span>
        </span>
        {(r.summary.modified || r.summary.added) && <span className="nav-mark" title={r.summary.added ? t("New in your mod") : t("Changed by your mod")} />}
      </button>
      <span className="research-handle" title={t("Drag to a research that needs this one")} aria-hidden="true" {...handle(r.id)} />
    </div>
  );
  const from = pull && layout.cards.get(pull.from);
  return (
    <div className="map-page">
      <Toolbar label={t("Research tree")} className="entity-toolbar">
        <Button icon={Glyph.Save} variant={dirty ? "primary" : "default"} disabled={!dirty} title={shortcutText("Ctrl+S")} onClick={() => void saveDocument(kResearchTree)}>{t("Save")}</Button>
        <IconButton icon={Glyph.Undo} label={t("Undo")} disabled={!steps.undo} onClick={() => undo(kResearchTree)} />
        <IconButton icon={Glyph.Redo} label={t("Redo")} disabled={!steps.redo} onClick={() => redo(kResearchTree)} />
        <Button icon={Glyph.Discard} variant="quiet" disabled={!dirty} onClick={() => discard(kResearchTree)}>{t("Discard")}</Button>
        <ToolbarSpacer />
        <Switch checked={all} onChange={setAll} label={t("Hidden and from missions")} />
        <div className="map-search"><SearchField value={query} onChange={setQuery} placeholder={t("Search %1", t("Research"))} /></div>
      </Toolbar>
      <div className="map-body">
        <div className="research-box" onClick={(e) => !(e.target as Element).closest("[data-research]") && setSelected("")}>
          {!shown.length && <EmptyState title={t("Nothing found")} />}
          <div ref={board} className="research-board" style={{ width: layout.width, height: layout.height }}>
            <svg width={layout.width} height={layout.height} aria-hidden="true">
              <defs>
                {["", "-near", "-loop"].map((k) => (
                  <marker key={k} id={"research-arrow" + k} viewBox="0 0 8 8" refX="7" refY="4" markerWidth="8" markerHeight="8" markerUnits="userSpaceOnUse" orient="auto">
                    <path d="M0 0 8 4 0 8Z" className={"research-arrow" + k} />
                  </marker>
                ))}
              </defs>
              {[...layout.edges].sort((a, b) => Number(near(a.from, a.to)) - Number(near(b.from, b.to))).map((e) => {
                const k = e.loop ? "-loop" : near(e.from, e.to) ? "-near" : "";
                return <path key={e.from + ">" + e.to} d={e.path} markerEnd={`url(#research-arrow${k})`} className={cx("research-line", k && "research-line" + k, !k && (current || words.length > 0) && "research-line-dim")} />;
              })}
              {pull && from && <path className="research-line research-line-near" d={`M${from.x + CARD_W} ${from.y + CARD_H / 2} L${pull.x} ${pull.y}`} />}
            </svg>
            {shown.map((r) => {
              const at = layout.cards.get(r.id);
              return at && card(r, at);
            })}
          </div>
          {layout.alone.length > 0 && (
            <>
              <div className="section-title research-alone-title">{t("Without connections")}</div>
              <div className="research-alone">{layout.alone.map((id) => card(byId.get(id)!))}</div>
            </>
          )}
        </div>
        <aside className="map-side">
          {current
            ? <Side r={current} before={before} name={(id) => byId.get(id)?.name ?? id} time={(id) => byId.get(id)?.time ?? 0} leads={leadsOf(current.id)} show={setSelected}
                onAdd={() => setPicking(true)} onRemove={(id) => setNeeds(current, current.needs.filter((n) => n !== id))} />
            : <>
                <div className="section-title">{t("What needs what")}</div>
                <p className="map-note">{t("Research stands right of what must be researched first. Click one to see its whole way; a double click opens its form.")}</p>
                <p className="map-note">{t("To make one a requirement of another, drag from its right edge to the other.")}</p>
              </>}
        </aside>
      </div>
      {picking && current && (
        <EntityPicker kind="research" exclude={[current.id, ...current.needs, ...after]} onCancel={() => setPicking(false)}
          onPick={(id) => {
            setPicking(false);
            connect(id, current.id);
          }} />
      )}
    </div>
  );
}

function Side({ r, before, name, time, leads, show, onAdd, onRemove }: {
  r: Research;
  before: Set<string>;
  name: (id: string) => string;
  time: (id: string) => number;
  leads: string[];
  show: (id: string) => void;
  onAdd: () => void;
  onRemove: (id: string) => void;
}) {
  const [more, setMore] = useState("");
  const total = [...before].reduce((n, id) => n + time(id), r.time);
  const unlocks = more === r.id ? r.unlocks : r.unlocks.slice(0, 8);
  return (
    <>
      <div className="map-side-title"><GameText text={r.name} />{r.summary.added && <span className="badge badge-added">{t("New")}</span>}</div>
      <div className="map-side-buttons">
        <Button variant="primary" icon={Glyph.Edit} onClick={() => openDocument(entityDoc("research", r.id))}>{t("Edit research")}</Button>
      </div>
      {r.mission && <p className="map-note">{t("The player gets this from a mission, not in the menu.")}</p>}
      {r.hidden && <p className="map-note">{t("Not shown in the research menu.")}</p>}
      <div className="map-row"><span className="map-label">{t("Research time")}</span><span className="map-count">{duration(r.time)}</span></div>
      {before.size > 0 && <div className="map-row"><span className="map-label">{t("With everything before it")}</span><span className="map-count">{duration(total)}</span></div>}
      <div className="section-title">{t("What must be researched first")}</div>
      {!r.needs.length && <p className="map-note">{t("Nothing")}</p>}
      {r.needs.map((id) => (
        <div key={id} className="map-row">
          <EntityIcon kind="research" id={id} />
          <EntityLink title={id} onClick={() => show(id)}>{name(id)}</EntityLink>
          <span className="map-count" />
          <IconButton icon={Glyph.Cancel} label={t("%1 is no longer needed", name(id))} onClick={() => onRemove(id)} />
        </div>
      ))}
      <Button variant="quiet" icon={Glyph.Add} className="map-add" onClick={onAdd}>{t("Add a requirement")}</Button>
      <div className="section-title">{t("Needed for")}</div>
      {!leads.length && <p className="map-note">{t("Nothing")}</p>}
      {leads.map((id) => <div key={id} className="map-row"><EntityIcon kind="research" id={id} /><EntityLink title={id} onClick={() => show(id)}>{name(id)}</EntityLink></div>)}
      {r.cost.length > 0 && <div className="section-title">{t("What it costs")}</div>}
      {r.cost.map((c) => (
        <div key={c.id} className="map-row">
          <EntityIcon kind="ware" id={c.id} />
          <EntityLink title={c.id} onClick={() => openDocument(entityDoc("ware", c.id))}>{c.name}</EntityLink>
          <span className="map-count">{showNumber(c.amount)}</span>
        </div>
      ))}
      {r.unlocks.length > 0 && <div className="section-title">{t("Blueprints that need it: %1", r.unlocks.length)}</div>}
      {unlocks.map((u) => (
        <div key={u.kind + u.id} className="map-row">
          <EntityIcon kind={u.kind} id={u.id} />
          <EntityLink title={u.id} onClick={() => openDocument(entityDoc(u.kind, u.id))}>{u.name}</EntityLink>
        </div>
      ))}
      {unlocks.length < r.unlocks.length && <Button variant="quiet" className="map-add" onClick={() => setMore(r.id)}>{t("Show all %1", r.unlocks.length)}</Button>}
    </>
  );
}
