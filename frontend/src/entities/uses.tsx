// What names an entity: the last card on its page, and the lists in the questions before something is removed
import { useVirtualizer } from "@tanstack/react-virtual";
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { gameLanguage, useGeneration } from "../game";
import { t } from "../i18n";
import { Glyph, glyph } from "../icons";
import { showInScript, type Use as ScriptUseAt } from "../scripts/model";
import { openDocument } from "../shell/workbench";
import { Button, EntityLink, plainText, Section, Select, Skeleton, useRowHeight } from "../ui";
import { entityDoc } from "./drafts";
import { EntityIcon } from "./EntityIcon";
import { showNumber } from "./fields";
import { kindById, useKinds } from "./model";
import "./uses.css";

interface Use { kind: string; id: string; name: string; path: string; page: boolean; breaks: boolean; minor: boolean }
interface ScriptUse { id: string; name: string; nameKey?: boolean; breaks: boolean }
export interface EntityUses { pending?: boolean; macroStays: boolean; uses: Use[]; scripts: ScriptUse[] }

// `pending`: the scripts are still being read by another request, so this asks again
function useAsked<T extends { pending?: boolean }>(method: string, kind: string, id: string): { uses: T | null; error: string } {
  const generation = useGeneration();
  const [state, setState] = useState<{ of: string; uses: T | null; error: string }>({ of: "", uses: null, error: "" });
  const of = `${kind}:${id}`;
  useEffect(() => {
    let live = true, timer = 0;
    const ask = () => void request<T>(method, { kind, id, lang: gameLanguage() }).then((uses) => {
      if (!live) return;
      setState({ of, uses, error: "" });
      if (uses.pending) timer = window.setTimeout(ask, 400);
    }, (e: Error) => live && setState({ of, uses: null, error: e.message }));
    ask();
    return () => {
      live = false;
      clearTimeout(timer);
    };
  }, [method, of, generation]);
  return state.of === of ? state : { uses: null, error: "" };
}
export const useEntityUses = (kind: string, id: string) => useAsked<EntityUses>("entity.uses", kind, id);
interface ScriptUses { pending?: boolean; scripts: ScriptUseAt[]; class: string; byClass: ScriptUseAt[] }
function useScriptUses(kind: string, id: string): ScriptUses | null {
  const { uses, error } = useAsked<ScriptUses>("script.uses", kind, id);
  return uses && !uses.pending ? uses : error ? { scripts: [], class: "", byClass: [] } : null;
}

export interface UseItem { key: string; name: string; title: string; open?: () => void }
export interface UseGroup { label: string; items: UseItem[]; count?: number; pending?: boolean; folded?: boolean }  // count: when it is not that of the items (folded, 0: the label has it)

export const scriptItem = (s: { id: string; name: string; nameKey?: boolean }): UseItem => ({ key: s.id, name: s.nameKey ? t(s.name) : s.name, title: s.id, open: () => showInScript(s.id, {}) });
export const entityItem = (kind: string, u: { id: string; name: string }): UseItem => ({ key: `${kind}:${u.id}`, name: plainText(u.name), title: u.id, open: kind ? () => openDocument(entityDoc(kind, u.id)) : undefined });

// By kind, in the order they come: what has a page of its own, and the scripts
export function groupUses(all: EntityUses, breaks: boolean): UseGroup[] {
  const groups = new Map<string, UseGroup>();
  for (const u of all.uses) {
    if (u.breaks !== breaks || !u.page) continue;
    const label = t(kindById(u.kind)?.plural ?? u.kind);
    const group = groups.get(label) ?? { label, items: [] };
    groups.set(label, group);
    group.items.push(entityItem(u.kind, u));
  }
  const scripts = all.scripts.filter((s) => s.breaks === breaks);
  if (scripts.length || (all.pending && breaks)) groups.set("scripts", { label: t("Missions and scripts"), items: scripts.map(scriptItem), pending: all.pending });
  return [...groups.values()];
}
// what stands in the game's files only: one line at the end, folded; each entry opens its file
export const fileUses = (all: EntityUses): UseGroup[] => {
  const items = all.uses.filter((u) => !u.page)
    .map((u) => ({ key: `${u.path}:${u.kind}:${u.id}`, name: plainText(u.name), title: `${u.path}: ${u.id}`, open: () => openDocument("file:" + u.path) }));
  return items.length ? [{ label: t("Other game data"), items, folded: true }] : [];
};
// how many lose something: not the small things nobody misses, such as advertising signs (EntityUse::minor)
export const countBreaks = (all: EntityUses) => all.uses.filter((u) => u.breaks).length + all.scripts.filter((s) => s.breaks).length;
export const countUses = (groups: UseGroup[]) => groups.reduce((n, g) => n + (g.count ?? g.items.length), 0);

const kShown = 5;
function Group({ group, onOpen }: { group: UseGroup; onOpen?: () => void }) {
  const [all, setAll] = useState(false);
  if (group.folded) return (
    <details className="use-fold" onToggle={(e) => setAll(e.currentTarget.open)}>
      <summary><span className="ui-glyph" aria-hidden="true">{glyph(Glyph.ChevronRight)}</span><span>{group.label}</span>{group.count !== 0 && <span className="use-count">{showNumber(group.items.length)}</span>}</summary>
      {all && <div className="use-items">{group.items.map((x) => <EntityLink key={x.key} title={x.title} disabled={!x.open} onClick={() => (onOpen?.(), x.open?.())}>{x.name}</EntityLink>)}</div>}
    </details>
  );
  const items = all ? group.items : group.items.slice(0, kShown), more = group.items.length - items.length;
  return (
    <div className="use-group">
      <div className="use-head"><span>{group.label}</span><span className="use-count">{group.pending ? "\u2026" : showNumber(group.count ?? group.items.length)}</span></div>
      <div className="use-items">
        {items.map((x) => <EntityLink key={x.key} title={x.title} disabled={!x.open} onClick={() => (onOpen?.(), x.open?.())}>{x.name}</EntityLink>)}
        {more > 0 && <Button variant="quiet" onClick={() => setAll(true)}>{t("and %1 more", showNumber(more))}</Button>}
      </div>
    </div>
  );
}
// `onOpen`: before an entry's page opens (a dialog closes)
export const UseGroups = ({ groups, onOpen }: { groups: UseGroup[]; onOpen?: () => void }) => <div className="use-groups">{groups.map((g) => <Group key={g.label} group={g} onOpen={onOpen} />)}</div>;

// one line of the card: an entity, or a script with the steps that name it
interface UseRow { key: string; kind: string; label: string; id: string; name: string; open: () => void; script?: ScriptUseAt }
const kScript = "script";

function rowsOf(uses: EntityUses, scripts: ScriptUseAt[]): UseRow[] {
  const rows: UseRow[] = uses.uses.filter((u) => u.page).map((u) => ({
    key: `${u.kind}:${u.id}`, kind: u.kind, label: t(kindById(u.kind)?.label ?? u.kind), id: u.id, name: plainText(u.name), open: () => openDocument(entityDoc(u.kind, u.id)),
  }));
  for (const u of scripts)
    rows.push({ key: `script:${u.script.id}`, kind: kScript, label: t("Script"), id: u.script.id, name: u.script.nameKey ? t(u.script.name) : u.script.name, script: u,
      open: () => showInScript(u.script.id, { cue: u.cues[0]?.[0], keys: u.keys }) });
  // (named by its model only: `script.uses` asks for the ware)
  const there = new Set(scripts.map((u) => u.script.id));
  for (const s of uses.scripts) if (!there.has(s.id)) rows.push({ ...scriptItem(s), kind: kScript, label: t("Script"), id: s.id, open: scriptItem(s).open! });
  return rows;
}

const kCues = 3;
const Cues = ({ use }: { use: ScriptUseAt }) => (
  <span className="use-cues">
    {use.cues.filter(([cue]) => cue).slice(0, kCues).map(([cue, n]) => (
      <EntityLink key={cue} title={t("Open the step %1", cue)} onClick={() => showInScript(use.script.id, { cue, keys: use.keys })}>{cue}{n > 1 && ` (${n})`}</EntityLink>
    ))}
    {use.cues.length > kCues && <span>{t("and %1 more", showNumber(use.cues.length - kCues))}</span>}
  </span>
);

function UseTable({ rows }: { rows: UseRow[] }) {
  const box = useRef<HTMLDivElement>(null);
  const height = useRowHeight() + 4;
  const twice = useMemo(() => {  // several of one name ("Energy Trader"): their ids tell them apart
    const seen = new Set<string>(), again = new Set<string>();
    for (const r of rows) (seen.has(r.kind + r.name) ? again : seen).add(r.kind + r.name);
    return again;
  }, [rows]);
  const virtual = useVirtualizer({ count: rows.length, getScrollElement: () => box.current, estimateSize: () => height, overscan: 12 });
  useEffect(() => virtual.measure(), [height]);  // eslint-disable-line react-hooks/exhaustive-deps
  return (
    <div ref={box} className="use-table" role="table" aria-rowcount={rows.length} tabIndex={0}>
      <div className="use-rows" style={{ height: virtual.getTotalSize() }}>
        {virtual.getVirtualItems().map((v) => {
          const r = rows[v.index];
          return (
            <div key={r.key} role="row" aria-rowindex={v.index + 1} data-use={r.key} className="use-row" style={{ height: v.size, transform: `translateY(${v.start}px)` }}>
              <span role="cell" className="use-name">
                {r.kind === kScript ? <span className="ui-glyph" aria-hidden="true">{glyph(Glyph.Code)}</span> : <EntityIcon kind={r.kind} id={r.id} />}
                <EntityLink title={r.id} onClick={r.open}>{r.name}</EntityLink>
                {twice.has(r.kind + r.name) && r.id !== r.name && <span className="use-cues">{r.id}</span>}
                {r.script && <Cues use={r.script} />}
              </span>
              <span role="cell" className="use-kind">{r.label}</span>
            </div>
          );
        })}
      </div>
    </div>
  );
}

// The last card on the page of an entity: everything that names it in one list, the scripts among it
export function UsedBy({ kind, id }: { kind: string; id: string }) {
  useKinds();
  const { uses } = useEntityUses(kind, id);
  const scripts = useScriptUses(kind, id);
  const [only, setOnly] = useState("");
  const rows = useMemo(() => (uses && scripts ? rowsOf(uses, scripts.scripts) : []), [uses, scripts]);
  const kinds = useMemo(() => {
    const found = new Map<string, { label: string; n: number }>();
    for (const r of rows) found.set(r.kind, { label: r.kind === kScript ? t("Scripts") : t(kindById(r.kind)?.plural ?? r.kind), n: (found.get(r.kind)?.n ?? 0) + 1 });
    return [...found];
  }, [rows]);
  if (!uses || !scripts) return null;
  const files = fileUses(uses);
  if (!rows.length && !files.length && !scripts.byClass.length) return null;
  const chosen = kinds.some(([k]) => k === only) ? only : "";  // (after a save that kind may be gone)
  const shown = chosen ? rows.filter((r) => r.kind === chosen) : rows;
  return (
    <Section title={t("Used by")} className="entity-section entity-section-wide used-by"
      actions={kinds.length > 1 && (
        <Select className="ui-input use-only" value={chosen} aria-label={t("Kind")} onChange={(e) => setOnly(e.target.value)}>
          <option value="">{`${t("All")} (${showNumber(rows.length)})`}</option>
          {kinds.map(([k, x]) => <option key={k} value={k}>{`${x.label} (${showNumber(x.n)})`}</option>)}
        </Select>
      )}>
      {rows.length > 0 && <UseTable key={chosen} rows={shown} />}
      {files.length > 0 && <UseGroups groups={files} />}
      {scripts.byClass.length > 0 && <UseGroups groups={[{ label: t("%1 scripts are about its whole class (%2)", showNumber(scripts.byClass.length), scripts.class), items: scripts.byClass.map((u) => scriptItem(u.script)), count: 0, folded: true }]} />}
      {(rows.some((r) => r.script) || scripts.byClass.length > 0) && <p className="form-note">{t("What a script only finds while the game runs, e.g. \"any ship nearby\", cannot be told here.")}</p>}
    </Section>
  );
}

// in the question before it is removed: what loses something by that, and what goes on. `onBreaks`: how much is lost, once known
export function UsesBefore({ kind, id, ofGame, onOpen, onKnown }: { kind: string; id: string; ofGame?: boolean; onOpen: () => void; onKnown: (breaks: number) => void }) {
  useKinds();
  const { uses, error } = useEntityUses(kind, id);
  const lost = uses ? groupUses(uses, true) : [], going = uses ? groupUses(uses, false) : [];
  const known = error ? 0 : uses && !uses.pending ? countBreaks(uses) : -1;
  useEffect(() => {
    if (known >= 0) onKnown(known);
  }, [known]);
  if (error) return <p className="form-note">{t("X4Kit could not find out what still needs it: %1", t(error))}</p>;
  if (!uses) return <Skeleton />;
  return (
    <>
      {ofGame && !uses.macroStays && <p>{t("With your mod switched on, the game no longer has it.")}</p>}
      {lost.length > 0 ? <><div className="use-title">{t("This still names it")}</div><UseGroups groups={lost} onOpen={onOpen} /></> : !uses.pending && !known && <p>{t("Nothing important needs it.")}</p>}
      {uses.macroStays && <p className="form-note">{t("Its model and its values stay in the game: it can no longer be bought, built or traded, but what names the model can still bring it into the game.")}</p>}
      {going.length > 0 && <><div className="use-title">{t("This can still bring it into the game")}</div><UseGroups groups={going} onOpen={onOpen} /></>}
      <UseGroups groups={fileUses(uses)} onOpen={onOpen} />
    </>
  );
}
