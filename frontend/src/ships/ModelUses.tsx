// Beside a gate or highway model: every gate or highway that could have it, ticked where it does. A draft of the page, saved like any other
import { useEffect, useMemo, useRef, useState } from "react";
import { request } from "../bridge";
import { forgetSaved, justSaved, registerSaver, setFields, useDraft } from "../entities/drafts";
import { textValue } from "../entities/model";
import { folded } from "../folded";
import { t } from "../i18n";
import { highwayName, useLooks, type LookPart, type Looks } from "../map/looks";
import { Checkbox, ErrorState, SearchField, Skeleton } from "../ui";
import { VirtualList } from "../VirtualList";

const kPrefix = "gatemodel:";
// (key: "<sign | entry | exit | gate>:<id>"; value: the model, "" as in the game)
registerSaver("gatemodel", (_, changes) => {
  const highways: Record<string, Partial<Record<LookPart, string>>> = {}, gates: Record<string, string> = {};
  for (const [key, value] of Object.entries(changes)) {
    const at = key.indexOf(":"), part = key.slice(0, at), id = key.slice(at + 1);
    if (part === "gate") gates[id] = value.text;
    else highways[id] = { ...highways[id], [part as LookPart]: value.text };
  }
  return request("map.setLooks", { highways, gates });
});

const same = (a: string, b: string) => a.toLowerCase() === b.toLowerCase();
interface Use { key: string; name: string; saved: string; game: string }  // game: what it has when nothing is chosen
interface Head { head: string; uses: Use[] }

function usesOf(looks: Looks, macro: string, accelerator: boolean): Head[] {
  const part = looks.models.find((m) => same(m.macro, macro))?.part;
  const sorted = (uses: Use[]) => uses.sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }));
  if (!part)
    return [{ head: accelerator ? t("Accelerators") : t("Gates"), uses: sorted(looks.gates.filter((g) => g.accelerator === accelerator || same(g.model, macro))
      .map((g) => ({ key: `gate:${g.id}`, name: `${g.name} \u2192 ${g.toName}`, saved: g.model, game: g.chosen ? "" : g.model }))) }];
  const of = (supers: boolean) => sorted(looks.highways.filter((h) => h.super === supers).map((h) => ({
    key: `${part}:${h.id}`, name: h.super ? highwayName(h) : h.of > 1 ? `${h.name} \u00B7 ${highwayName(h)}` : h.name, saved: h.now[part], game: h.was[part],
  })));
  return [{ head: t("Highways"), uses: of(false) }, ...(part === "sign" ? [] : [{ head: t("Superhighways"), uses: of(true) }])];
}

export function ModelUses({ macro, accelerator }: { macro: string; accelerator: boolean }) {
  const doc = kPrefix + macro, draft = useDraft(doc), looks = useLooks("");
  const [query, setQuery] = useState("");
  const [late, setLate] = useState(false);
  const list = useRef<HTMLDivElement>(null);
  useEffect(() => void forgetSaved(doc), [looks, doc]);  // (the game answers with it now)
  useEffect(() => {
    if (looks) return setLate(false);
    const timer = setTimeout(() => setLate(true), 20_000);
    return () => clearTimeout(timer);
  }, [looks]);
  const groups = useMemo(() => (looks ? usesOf(looks, macro, accelerator) : []), [looks, macro, accelerator]);
  const after = justSaved(doc);
  const saved = (u: Use) => after?.[u.key]?.text ?? u.saved;
  const now = (u: Use) => draft.changes[u.key]?.text ?? saved(u);
  const has = (u: Use) => same(now(u) || u.game, macro);
  // (one the game itself gave this model keeps it until another one is chosen for it)
  const fixed = (u: Use) => has(u) && same(u.game, macro);
  const set = (uses: Use[], yes: boolean) => {
    const those = uses.filter((u) => has(u) !== yes && !(fixed(u) && !yes));
    // (taken off one that is not saved yet: what is saved stays)
    const next = (u: Use) => (yes ? macro : same(saved(u), macro) ? "" : saved(u));
    if (those.length) setFields(doc, those.map((u) => ({ key: u.key, value: textValue(next(u)), saved: textValue(saved(u)) })));
  };
  if (!looks) return late ? <ErrorState title={t("The list could not be read")} error="" /> : <Skeleton />;
  const words = folded(query).split(/\s+/).filter(Boolean);
  const rows = groups.flatMap((g): (Head | Use)[] => {
    const uses = g.uses.filter((u) => words.every((w) => folded(u.name).includes(w)));
    return uses.length ? [{ head: g.head, uses }, ...uses] : [];
  });
  return (
    <div className="model-uses" ref={list} data-model-uses>
      <div className="section-title">{t("Where it stands")}</div>
      <SearchField value={query} onChange={setQuery} placeholder={t("Search by sector")} list={list} />
      <VirtualList label={t("Where it stands")} items={rows} rowHeight={32} render={(r) => {
        if (!("head" in r)) return <div className="model-use" data-use={r.key}><Checkbox checked={has(r)} disabled={fixed(r)} title={fixed(r) ? t("The game has this model here. Choose another one on the sector's page.") : undefined} label={r.name} onChange={(yes) => set([r], yes)} /></div>;
        const on = r.uses.filter(has).length;
        return <div className="model-use model-use-head" data-use-all={r.head}><Checkbox checked={on === r.uses.length} disabled={r.uses.every(fixed)} label={t("%1: all", r.head)} onChange={(yes) => set(r.uses, yes)} /><span className="nav-count">{`${on} / ${r.uses.length}`}</span></div>;
      }} />
    </div>
  );
}
